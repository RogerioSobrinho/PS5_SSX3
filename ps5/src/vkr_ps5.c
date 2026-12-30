/* [ps5 port] Present the rendered frame directly to the TV.
 *
 * The SSX 3 renderer (vkr.c) is headless: it draws to offscreen targets and
 * hands the finished frame back to the host as a CPU image (B8G8R8A8, the
 * same bytes vkr_frame_pixels_full returns). On the PS5 there is no window,
 * so this file takes that image, uploads it and presents it through a
 * VK_KHR_display surface built on the renderer's own device (the generated
 * Vulkan loader keeps a single instance, so the presenter must share it).
 */
#include "vkr.h"

#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ── state ─────────────────────────────────────────────────────────────── */

static VkInstance       s_inst;
static VkPhysicalDevice s_phys;
static VkDevice         s_dev;
static VkQueue          s_queue;
static uint32_t         s_qfam;

static VkSurfaceKHR     s_surface;
static VkSwapchainKHR   s_swap;
static VkFormat         s_fmt = VK_FORMAT_B8G8R8A8_UNORM;
static VkExtent2D       s_ext;
static uint32_t         s_nimg;
static VkImage          s_img[3];
static VkImageView      s_view[3];
static VkCommandBuffer  s_cmd;
static VkFence          s_fence;
static VkSemaphore      s_acquire;
static VkSemaphore      s_render_done[3];   /* submit -> present, one per swap image */
static VkBuffer         s_stage;
static VkDeviceMemory   s_stage_mem;
static uint8_t         *s_stage_map;
static VkDeviceSize     s_stage_size;
static VkBuffer         s_ov_stage;   /* FPS overlay (small, GPU path) */
static VkDeviceMemory   s_ov_mem;
static uint8_t         *s_ov_map;

#define OVERLAY_W 280
#define OVERLAY_H 40

/* ── helpers ───────────────────────────────────────────────────────────── */

static uint32_t find_mem_type(VkPhysicalDeviceMemoryProperties *mp,
                              uint32_t bits, VkMemoryPropertyFlags props)
{
    uint32_t i;
    for (i = 0; i < mp->memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & props) == props)
            return i;
    return 0xFFFFFFFFu;
}

static void image_barrier(VkCommandBuffer cb, VkImage img,
                          VkImageLayout from, VkImageLayout to,
                          VkAccessFlags src, VkAccessFlags dst)
{
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0,
                         0, NULL, 0, NULL, 1, &b);
}

/* Choose a display mode: 4K@60 if offered, else the best 60 Hz mode, else the
 * first. Mirrors the Def Jam port's choice so the TV gets what it wants. */
static VkDisplayModeKHR pick_mode(VkDisplayKHR display, VkExtent2D *ext,
                                  uint32_t *hz)
{
    VkDisplayModePropertiesKHR modes[32];
    uint32_t n = 32, m, best = 0, want_4k = getenv("RECOMP_OUTPUT_4K") != NULL;

    if (vkGetDisplayModePropertiesKHR(s_phys, display, &n, modes) < 0 || !n)
        return VK_NULL_HANDLE;
    /* 4K60 first, then any 60 Hz, then index 0. */
    for (m = 0; m < n; m++) {
        VkExtent2D e = modes[m].parameters.visibleRegion;
        uint32_t r = (modes[m].parameters.refreshRate + 500) / 1000;
        if (want_4k && e.width == 3840 && e.height == 2160 && r >= 59 && r <= 61) {
            best = m; break;
        }
    }
    for (m = 0; best == 0 && m < n; m++) {
        uint32_t r = (modes[m].parameters.refreshRate + 500) / 1000;
        if (r >= 59 && r <= 61) best = m;
    }
    *ext = modes[best].parameters.visibleRegion;
    if (modes[best].parameters.refreshRate)
        *hz = (modes[best].parameters.refreshRate + 500) / 1000;
    return modes[best].displayMode;
}

/* Build the display surface + swapchain + staging buffer once. */
static int ensure_display(VkrContext *c)
{
    VkDisplayPropertiesKHR displays[4];
    VkDisplayPlanePropertiesKHR planes[8];
    uint32_t nd = 4, np = 8, plane = 0, i, hz = 60;
    VkDisplayModeKHR mode;
    VkDisplaySurfaceCreateInfoKHR sci;
    VkSwapchainCreateInfoKHR si;
    VkPhysicalDeviceMemoryProperties mp;
    uint32_t images = 0, fam = 0;
    VkCommandPoolCreateInfo pci;
    VkCommandBufferAllocateInfo cai;
    VkFenceCreateInfo fi;
    VkResult r;

    if (s_swap != VK_NULL_HANDLE)
        return 1;

    s_inst = vkr_inst(c);
    s_phys = vkr_phys(c);
    s_dev  = vkr_dev(c);
    s_queue = vkr_queue(c);
    s_qfam = vkr_qfam(c);

    if (vkGetPhysicalDeviceDisplayPropertiesKHR(s_phys, &nd, displays) < 0 || !nd) {
        fprintf(stderr, "[PS5] no display\n");
        return 0;
    }
    if (vkGetPhysicalDeviceDisplayPlanePropertiesKHR(s_phys, &np, planes) < 0 || !np) {
        fprintf(stderr, "[PS5] no display plane\n");
        return 0;
    }
    for (i = 0; i < np; i++)
        if (planes[i].currentDisplay == VK_NULL_HANDLE || planes[i].currentDisplay == displays[0].display) {
            plane = i; break;
        }

    mode = pick_mode(displays[0].display, &s_ext, &hz);
    if (mode == VK_NULL_HANDLE) {
        fprintf(stderr, "[PS5] no display mode\n");
        return 0;
    }

    memset(&sci, 0, sizeof sci);
    sci.sType = VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR;
    sci.displayMode = mode;
    sci.planeIndex = plane;
    sci.planeStackIndex = planes[plane].currentStackIndex;
    sci.transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    sci.globalAlpha = 1.0f;
    sci.alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR;
    sci.imageExtent = s_ext;
    if (vkCreateDisplayPlaneSurfaceKHR(s_inst, &sci, NULL, &s_surface) != VK_SUCCESS) {
        fprintf(stderr, "[PS5] vkCreateDisplayPlaneSurfaceKHR failed\n");
        return 0;
    }

    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    si.surface = s_surface;
    si.minImageCount = 2;   /* double-buffer: the single-fence present path assumes 2 */
    si.imageFormat = s_fmt;
    si.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    si.imageExtent = s_ext;
    si.imageArrayLayers = 1;
    si.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    si.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    si.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    si.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    si.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    si.clipped = VK_TRUE;
    si.oldSwapchain = VK_NULL_HANDLE;
    if ((r = vkCreateSwapchainKHR(s_dev, &si, NULL, &s_swap)) != VK_SUCCESS) {
        fprintf(stderr, "[PS5] vkCreateSwapchainKHR failed 0x%x\n", r);
        return 0;
    }

    images = 3;
    if ((r = vkGetSwapchainImagesKHR(s_dev, s_swap, &images, NULL)) != VK_SUCCESS || images < 2) {
        fprintf(stderr, "[PS5] vkGetSwapchainImagesKHR failed\n");
        return 0;
    }
    if (images > 3) images = 3;
    vkGetSwapchainImagesKHR(s_dev, s_swap, &images, s_img);
    s_nimg = images;

    vkGetPhysicalDeviceMemoryProperties(s_phys, &mp);

    /* command pool + buffer + fence */
    {
        VkCommandPool cp;
        pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pci.queueFamilyIndex = s_qfam;
        pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        if (vkCreateCommandPool(s_dev, &pci, NULL, &cp) != VK_SUCCESS) {
            fprintf(stderr, "[PS5] command pool failed\n");
            return 0;
        }
        cai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cai.commandPool = cp;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(s_dev, &cai, &s_cmd) != VK_SUCCESS) {
            fprintf(stderr, "[PS5] command buffer failed\n");
            return 0;
        }
        memset(&fi, 0, sizeof fi);
        fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;   /* first present waits nothing */
        if (vkCreateFence(s_dev, &fi, NULL, &s_fence) != VK_SUCCESS) {
            fprintf(stderr, "[PS5] fence failed\n");
            return 0;
        }
        {
            VkSemaphoreCreateInfo sci2 = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            uint32_t si2;
            if (vkCreateSemaphore(s_dev, &sci2, NULL, &s_acquire) != VK_SUCCESS) {
                fprintf(stderr, "[PS5] acquire semaphore failed\n");
                return 0;
            }
            for (si2 = 0; si2 < s_nimg; si2++)
                if (vkCreateSemaphore(s_dev, &sci2, NULL, &s_render_done[si2]) != VK_SUCCESS) {
                    fprintf(stderr, "[PS5] render-done semaphore failed\n");
                    return 0;
                }
        }
    }

    /* staging buffer: host-visible, one frame's worth of B8G8R8A8. */
    s_stage_size = (VkDeviceSize)s_ext.width * s_ext.height * 4;
    {
        VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        VkMemoryAllocateInfo mi = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        VkMemoryRequirements mr;
        uint32_t mt;
        bi.size = s_stage_size;
        bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (vkCreateBuffer(s_dev, &bi, NULL, &s_stage) != VK_SUCCESS) {
            fprintf(stderr, "[PS5] staging buffer failed\n");
            return 0;
        }
        vkGetBufferMemoryRequirements(s_dev, s_stage, &mr);
        mt = find_mem_type(&mp, mr.memoryTypeBits,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        mi.allocationSize = mr.size;
        mi.memoryTypeIndex = mt;
        if (vkAllocateMemory(s_dev, &mi, NULL, &s_stage_mem) != VK_SUCCESS ||
            vkBindBufferMemory(s_dev, s_stage, s_stage_mem, 0) != VK_SUCCESS ||
            vkMapMemory(s_dev, s_stage_mem, 0, s_stage_size, 0, (void **)&s_stage_map) != VK_SUCCESS) {
            fprintf(stderr, "[PS5] staging memory failed\n");
            return 0;
        }
    }

    /* FPS overlay staging: a small host-visible buffer the GPU path copies to
     * the swapchain's top-right (the text is rendered here, once a second). */
    {
        VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        VkMemoryAllocateInfo mi = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        VkMemoryRequirements mr;
        uint32_t mt;
        bi.size = OVERLAY_W * OVERLAY_H * 4;
        bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (vkCreateBuffer(s_dev, &bi, NULL, &s_ov_stage) != VK_SUCCESS)
            return 0;
        vkGetBufferMemoryRequirements(s_dev, s_ov_stage, &mr);
        mt = find_mem_type(&mp, mr.memoryTypeBits,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        mi.allocationSize = mr.size;
        mi.memoryTypeIndex = mt;
        if (vkAllocateMemory(s_dev, &mi, NULL, &s_ov_mem) != VK_SUCCESS ||
            vkBindBufferMemory(s_dev, s_ov_stage, s_ov_mem, 0) != VK_SUCCESS ||
            vkMapMemory(s_dev, s_ov_mem, 0, OVERLAY_W * OVERLAY_H * 4, 0, (void **)&s_ov_map) != VK_SUCCESS)
            return 0;
    }

    fprintf(stderr, "[PS5] TV output %ux%u at %u Hz, %u swap images\n",
            s_ext.width, s_ext.height, hz, s_nimg);
    return 1;
}

/* Rebuild the swapchain after VK_ERROR_OUT_OF_DATE_KHR / VK_SUBOPTIMAL_KHR.
 * The PS5's fixed display never resizes, but a mode change or a wake from
 * suspend can still invalidate it. */
static int recreate_swapchain(void)
{
    VkSwapchainCreateInfoKHR si;
    VkResult r;
    uint32_t images = 3;

    vkDeviceWaitIdle(s_dev);
    if (s_swap != VK_NULL_HANDLE)
        vkDestroySwapchainKHR(s_dev, s_swap, NULL);
    s_swap = VK_NULL_HANDLE;

    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    si.surface = s_surface;
    si.minImageCount = 2;   /* double-buffer: the single-fence present path assumes 2 */
    si.imageFormat = s_fmt;
    si.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    si.imageExtent = s_ext;
    si.imageArrayLayers = 1;
    si.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    si.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    si.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    si.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    si.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    si.clipped = VK_TRUE;
    si.oldSwapchain = VK_NULL_HANDLE;
    if ((r = vkCreateSwapchainKHR(s_dev, &si, NULL, &s_swap)) != VK_SUCCESS) {
        fprintf(stderr, "[PS5] swapchain recreate failed 0x%x\n", r);
        return 0;
    }
    images = 3;
    if (vkGetSwapchainImagesKHR(s_dev, s_swap, &images, NULL) != VK_SUCCESS || images < 2)
        return 0;
    if (images > 3) images = 3;
    vkGetSwapchainImagesKHR(s_dev, s_swap, &images, s_img);
    s_nimg = images;
    fprintf(stderr, "[PS5] swapchain recreated (%u images)\n", s_nimg);
    return 1;
}

/* ── FPS overlay + presentation cost ───────────────────────────────────── */

extern float ssx3_PerfLastFps(void);

int ps5_setup_extent(VkrContext *c, uint32_t *w, uint32_t *h)
{
    if (!c || !ensure_display(c)) return 0;
    *w = s_ext.width;
    *h = s_ext.height;
    return 1;
}

/* 5x7 font for the overlay. Bit 4 (0x10) is the leftmost column. */
static const char FONT_CHARS[] = "0123456789 FPS.ms";
static const uint8_t FONT_GLYPHS[][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
    {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, /* 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
    {0x1F,0x10,0x10,0x1E,0x01,0x01,0x1E}, /* 5 */
    {0x0E,0x10,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
    {0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E}, /* 9 */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* . */
    {0x00,0x00,0x15,0x1F,0x15,0x15,0x15}, /* m */
    {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E}, /* s */
};

static const uint8_t *glyph_for(char ch)
{
    unsigned i;
    for (i = 0; i < sizeof FONT_CHARS - 1; i++)
        if (FONT_CHARS[i] == ch)
            return FONT_GLYPHS[i];
    return FONT_GLYPHS[10];
}

static int s_show_fps = -1;

/* Coloured glyphs drawn into a B8G8R8A8 image (r, g, b are the pixel colour). */
static void overlay_draw(uint8_t *px, uint32_t w, uint32_t h, int scale,
                         int x0, int y0, const char *s, uint8_t r, uint8_t g, uint8_t b)
{
    const int gw = 5 * scale, gh = 7 * scale;
    const int n = (int)strlen(s);
    int ch, row, col, sy, sx, cx;

    cx = x0;
    for (ch = 0; ch < n; ch++) {
        const uint8_t *glyph = glyph_for(s[ch]);
        for (row = 0; row < 7; row++)
            for (col = 0; col < 5; col++) {
                if (!(glyph[row] & (0x10 >> col)))
                    continue;
                for (sy = 0; sy < scale; sy++) {
                    int py = y0 + row * scale + sy;
                    if (py < 0 || (uint32_t)py >= h) continue;
                    for (sx = 0; sx < scale; sx++) {
                        int pxv = cx + col * scale + sx;
                        uint8_t *p;
                        if (pxv < 0 || (uint32_t)pxv >= w) continue;
                        p = px + ((size_t)py * w + (size_t)pxv) * 4;
                        p[0] = b; p[1] = g; p[2] = r;
                    }
                }
            }
        cx += gw + scale;
    }
}

/* Render the FPS readout into the overlay staging buffer, matching the Def Jam
 * frame counter (pc_ui.cpp): a near-black panel with the frame rate and frame
 * time, coloured green/amber/red by how smooth it is. */
static void overlay_render_stage(void)
{
    float fps = ssx3_PerfLastFps();
    char text[48];
    uint8_t r, g, b;
    uint32_t x, y;

    if (fps >= 58.0f)      { r = 120; g = 230; b = 120; }   /* green */
    else if (fps >= 45.0f) { r = 240; g = 200; b = 80; }    /* amber */
    else                   { r = 240; g = 90;  b = 80; }    /* red */

    snprintf(text, sizeof text, "%.0f FPS  %.1f ms",
             fps, fps > 1.0f ? 1000.0f / fps : 0.0);

    for (y = 0; y < OVERLAY_H; y++)
        for (x = 0; x < OVERLAY_W; x++) {
            uint8_t *p = s_ov_map + ((size_t)y * OVERLAY_W + x) * 4;
            p[0] = 42; p[1] = 42; p[2] = 42; p[3] = 255;   /* near-black */
        }
    overlay_draw(s_ov_map, OVERLAY_W, OVERLAY_H, 3, 10, 8, text, r, g, b);
}

/* Presentation cost + cadence, logged only with RECOMP_PRESENT_TRACE=1 and
 * capped so a long session cannot fill the log (storage safety). */
static double now_sec(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

#define PRESENT_LOG_S    5.0
static int      s_trace = -1;
static unsigned s_over20, s_over33;
static double   s_p_last, s_p_t0, s_p_sum, s_p_worst;
static unsigned s_p_n;
static double   s_mem_sum, s_acquire_sum, s_submit_sum, s_present_sum, s_fence_sum;
#define PCAD_BUCKETS 1024   /* 0.25 ms each, 256 ms range (was 64 ms) */
static unsigned s_p_hist[PCAD_BUCKETS];

static void present_measure(double t)
{
    if (s_p_t0 == 0.0)
        s_p_t0 = t;
    if (s_p_last > 0.0) {
        double dt = t - s_p_last;
        int b;
        s_p_sum += dt;
        if (dt > 0.020) s_over20++;
        if (dt > 1.0 / 30.0) s_over33++;
        if (dt > s_p_worst) s_p_worst = dt;
        b = (int)(dt * 4000.0);
        if (b < 0) b = 0;
        else if (b >= PCAD_BUCKETS) b = PCAD_BUCKETS - 1;
        s_p_hist[b]++;
        s_p_n++;
    }
    s_p_last = t;

    if (s_trace && t - s_p_t0 >= PRESENT_LOG_S && s_p_n) {
        unsigned want = s_p_n - s_p_n / 100, have = 0, b;
        double p99 = s_p_worst;
        for (b = 0; b < PCAD_BUCKETS; b++)
            if ((have += s_p_hist[b]) >= want) {
                p99 = (b + 1) * 0.25;
                break;
            }
        fprintf(stderr,
                "[VKPERF] %.0f FPS cadence (1%% low %.1f, worst %.1f ms) | fence %.2f, memcpy %.2f, acquire %.2f, submit %.2f, present %.2f ms | frames=%u over20=%u over33=%u\n",
                1.0 / (s_p_sum / s_p_n), 1000.0 / p99, s_p_worst * 1000.0,
                s_fence_sum / s_p_n * 1000.0, s_mem_sum / s_p_n * 1000.0,
                s_acquire_sum / s_p_n * 1000.0, s_submit_sum / s_p_n * 1000.0,
                s_present_sum / s_p_n * 1000.0, s_p_n, s_over20, s_over33);
        s_over20 = s_over33 = 0;
        s_p_t0 = t;
        s_p_sum = s_p_worst = 0.0;
        s_p_n = 0;
        memset(s_p_hist, 0, sizeof s_p_hist);
        s_mem_sum = s_acquire_sum = s_submit_sum = s_present_sum = s_fence_sum = 0.0;
    }
}

/* Present one frame (px: w*h B8G8R8A8). Returns 0 on failure. */
int vkr_ps5_present(VkrContext *c, const uint8_t *px, uint32_t w, uint32_t h)
{
    uint32_t idx;
    VkSubmitInfo sub = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    VkPresentInfoKHR pre;
    VkBufferImageCopy region;
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkResult r;
    double t0, t1;

    if (!ensure_display(c) || !px)
        return 0;

    if (s_show_fps < 0) {
        const char *e = getenv("RECOMP_FPS_OVERLAY");
        s_show_fps = e && *e && *e != '0';
    }
    if (s_trace < 0) {
        const char *e = getenv("RECOMP_PRESENT_TRACE");
        s_trace = e && *e && *e != '0';
    }

    /* The command buffer is single: wait for the previous submit before it is
     * reset. The fence starts signaled, so the first frame does not wait. */
    /* The command buffer is single: wait for the previous submit. The fence
     * stays signaled here so a failed acquire cannot leave it reset and hang
     * the next frame's wait. */
    t0 = now_sec();
    vkWaitForFences(s_dev, 1, &s_fence, VK_TRUE, ~0ull);
    t1 = now_sec();
    s_fence_sum += t1 - t0;

    t0 = now_sec();
    r = vkAcquireNextImageKHR(s_dev, s_swap, ~0ull, s_acquire, VK_NULL_HANDLE, &idx);
    t1 = now_sec();
    s_acquire_sum += t1 - t0;
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        fprintf(stderr, "[PS5] acquire failed 0x%x\n", r);
        if (r == VK_ERROR_OUT_OF_DATE_KHR)
            recreate_swapchain();
        return 0;
    }
    /* Reset only now that the acquire succeeded; the submit below re-signals. */
    vkResetFences(s_dev, 1, &s_fence);

    if ((size_t)w * h > s_stage_size) {
        fprintf(stderr, "[PS5] frame %ux%u larger than the staging buffer\n", w, h);
        return 0;
    }
    t0 = now_sec();
    memcpy(s_stage_map, px, (size_t)w * h * 4);
    t1 = now_sec();
    s_mem_sum += t1 - t0;

    if (s_show_fps) {
        float fps = ssx3_PerfLastFps();
        char text[32];
        uint8_t r, g, b;
        int scale = (int)(h / 540);
        int margin, tw;
        if (scale < 1) scale = 1;
        if (fps >= 58.0f)      { r = 120; g = 230; b = 120; }
        else if (fps >= 45.0f) { r = 240; g = 200; b = 80; }
        else                   { r = 240; g = 90;  b = 80; }
        snprintf(text, sizeof text, "%.0f FPS  %.1f ms", fps, fps > 1.0f ? 1000.0f / fps : 0.0);
        tw = (int)strlen(text) * (5 * scale + scale);
        margin = scale * 4;
        overlay_draw(s_stage_map, w, h, scale, (int)w - tw - margin, margin, text, r, g, b);
    }

    vkResetCommandBuffer(s_cmd, 0);
    {
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(s_cmd, &bi);
    }
    image_barrier(s_cmd, s_img[idx], VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    memset(&region, 0, sizeof region);
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width  = w;
    region.imageExtent.height = h;
    region.imageExtent.depth  = 1;
    vkCmdCopyBufferToImage(s_cmd, s_stage, s_img[idx],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    image_barrier(s_cmd, s_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
    vkEndCommandBuffer(s_cmd);

    sub.commandBufferCount = 1;
    sub.pCommandBuffers = &s_cmd;
    sub.waitSemaphoreCount = 1;
    sub.pWaitSemaphores = &s_acquire;
    sub.pWaitDstStageMask = &stage;
    sub.signalSemaphoreCount = 1;
    sub.pSignalSemaphores = &s_render_done[idx];
    t0 = now_sec();
    r = vkQueueSubmit(s_queue, 1, &sub, s_fence);
    t1 = now_sec();
    s_submit_sum += t1 - t0;
    if (r != VK_SUCCESS) {
        fprintf(stderr, "[PS5] submit failed 0x%x\n", r);
        if (r == VK_ERROR_OUT_OF_DATE_KHR)
            recreate_swapchain();
        /* Recover: the fence was reset but never signaled, and s_acquire was
         * signaled by the acquire but never consumed. Recreate both. */
        vkDestroyFence(s_dev, s_fence, NULL);
        {
            VkFenceCreateInfo fi2 = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fi2.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            if (vkCreateFence(s_dev, &fi2, NULL, &s_fence) != VK_SUCCESS)
                s_fence = VK_NULL_HANDLE;
        }
        vkDestroySemaphore(s_dev, s_acquire, NULL);
        {
            VkSemaphoreCreateInfo sc2 = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            if (vkCreateSemaphore(s_dev, &sc2, NULL, &s_acquire) != VK_SUCCESS)
                s_acquire = VK_NULL_HANDLE;
        }
        return 0;
    }

    memset(&pre, 0, sizeof pre);
    pre.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pre.swapchainCount = 1;
    pre.pSwapchains = &s_swap;
    pre.pImageIndices = &idx;
    pre.waitSemaphoreCount = 1;
    pre.pWaitSemaphores = &s_render_done[idx];
    t0 = now_sec();
    r = vkQueuePresentKHR(s_queue, &pre);
    t1 = now_sec();
    s_present_sum += t1 - t0;
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
        recreate_swapchain();

    present_measure(now_sec());
    return 1;
}

/* Present a finished frame's image (TRANSFER_SRC_OPTIMAL) by blitting it to
 * the swapchain: no full-resolution CPU readback, no upload. */
int vkr_ps5_present_image(VkrContext *c, VkImage img, uint32_t w, uint32_t h)
{
    uint32_t idx;
    VkSubmitInfo sub = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    VkPresentInfoKHR pre;
    VkImageBlit blit;
    VkBufferImageCopy ovc;
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkResult r;
    double t0, t1;

    if (!ensure_display(c) || img == VK_NULL_HANDLE)
        return 0;

    if (s_show_fps < 0) {
        const char *e = getenv("RECOMP_FPS_OVERLAY");
        s_show_fps = e && *e && *e != '0';
    }
    if (s_trace < 0) {
        const char *e = getenv("RECOMP_PRESENT_TRACE");
        s_trace = e && *e && *e != '0';
    }

    /* The command buffer is single: wait for the previous submit. */
    /* The command buffer is single: wait for the previous submit. The fence
     * stays signaled here so a failed acquire cannot leave it reset and hang
     * the next frame's wait. */
    t0 = now_sec();
    vkWaitForFences(s_dev, 1, &s_fence, VK_TRUE, ~0ull);
    t1 = now_sec();
    s_fence_sum += t1 - t0;

    t0 = now_sec();
    r = vkAcquireNextImageKHR(s_dev, s_swap, ~0ull, s_acquire, VK_NULL_HANDLE, &idx);
    t1 = now_sec();
    s_acquire_sum += t1 - t0;
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        fprintf(stderr, "[PS5] acquire failed 0x%x\n", r);
        if (r == VK_ERROR_OUT_OF_DATE_KHR)
            recreate_swapchain();
        return 0;
    }
    /* Reset only now that the acquire succeeded; the submit below re-signals. */
    vkResetFences(s_dev, 1, &s_fence);

    /* Re-render the overlay only when the FPS changes (~once a second). */
    if (s_show_fps) {
        static float s_last_fps;
        float fps = ssx3_PerfLastFps();
        if (fps != s_last_fps) {
            s_last_fps = fps;
            overlay_render_stage();
        }
    }

    vkResetCommandBuffer(s_cmd, 0);
    {
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(s_cmd, &bi);
    }
    image_barrier(s_cmd, s_img[idx], VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    memset(&blit, 0, sizeof blit);
    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = 1;
    blit.srcOffsets[1].x = (int32_t)w;
    blit.srcOffsets[1].y = (int32_t)h;
    blit.srcOffsets[1].z = 1;
    blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.dstSubresource.layerCount = 1;
    blit.dstOffsets[1].x = (int32_t)s_ext.width;
    blit.dstOffsets[1].y = (int32_t)s_ext.height;
    blit.dstOffsets[1].z = 1;
    if (w == s_ext.width && h == s_ext.height && s_fmt == VK_FORMAT_B8G8R8A8_UNORM) {
        /* The flip slot is BGRA8 UNORM. No resampling on a 1:1 display. */
        VkImageCopy copy = {0};
        copy.srcSubresource = blit.srcSubresource;
        copy.dstSubresource = blit.dstSubresource;
        copy.extent = (VkExtent3D){w,h,1};
        vkCmdCopyImage(s_cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       s_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    } else {
        vkCmdBlitImage(s_cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       s_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       VK_FILTER_LINEAR);
    }
    if (s_show_fps) {
        /* The overlay write must wait for the blit's write to the same image. */
        image_barrier(s_cmd, s_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        memset(&ovc, 0, sizeof ovc);
        ovc.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ovc.imageSubresource.layerCount = 1;
        ovc.imageOffset.x = (int32_t)s_ext.width - OVERLAY_W - 24;
        ovc.imageOffset.y = 24;
        ovc.imageExtent.width = OVERLAY_W;
        ovc.imageExtent.height = OVERLAY_H;
        ovc.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(s_cmd, s_ov_stage, s_img[idx],
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ovc);
    }
    image_barrier(s_cmd, s_img[idx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
    vkEndCommandBuffer(s_cmd);

    sub.commandBufferCount = 1;
    sub.pCommandBuffers = &s_cmd;
    sub.waitSemaphoreCount = 1;
    sub.pWaitSemaphores = &s_acquire;
    sub.pWaitDstStageMask = &stage;
    sub.signalSemaphoreCount = 1;
    sub.pSignalSemaphores = &s_render_done[idx];
    t0 = now_sec();
    r = vkQueueSubmit(s_queue, 1, &sub, s_fence);
    t1 = now_sec();
    s_submit_sum += t1 - t0;
    if (r != VK_SUCCESS) {
        fprintf(stderr, "[PS5] submit failed 0x%x\n", r);
        if (r == VK_ERROR_OUT_OF_DATE_KHR)
            recreate_swapchain();
        /* Recover: the fence was reset but never signaled, and s_acquire was
         * signaled by the acquire but never consumed. Recreate both. */
        vkDestroyFence(s_dev, s_fence, NULL);
        {
            VkFenceCreateInfo fi2 = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fi2.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            if (vkCreateFence(s_dev, &fi2, NULL, &s_fence) != VK_SUCCESS)
                s_fence = VK_NULL_HANDLE;
        }
        vkDestroySemaphore(s_dev, s_acquire, NULL);
        {
            VkSemaphoreCreateInfo sc2 = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            if (vkCreateSemaphore(s_dev, &sc2, NULL, &s_acquire) != VK_SUCCESS)
                s_acquire = VK_NULL_HANDLE;
        }
        return 0;
    }

    memset(&pre, 0, sizeof pre);
    pre.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pre.swapchainCount = 1;
    pre.pSwapchains = &s_swap;
    pre.pImageIndices = &idx;
    pre.waitSemaphoreCount = 1;
    pre.pWaitSemaphores = &s_render_done[idx];
    t0 = now_sec();
    r = vkQueuePresentKHR(s_queue, &pre);
    t1 = now_sec();
    s_present_sum += t1 - t0;
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
        recreate_swapchain();

    present_measure(now_sec());
    return 1;
}
