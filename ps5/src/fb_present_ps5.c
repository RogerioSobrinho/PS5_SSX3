/* [ps5 port] The toolkit's framebuffer presenter, for the PS5.
 *
 * On the PS5 there is no window: the SSX 3 renderer presents directly to the
 * TV (src/vk/vkr_ps5.c), so the toolkit's xbox_Framebuffer* entry points here
 * are no-ops or the same honest answers the game's menus expect. The keyboard
 * (xbox_FramebufferKeyPresses/KeyDown) is in the toolkit's keyboard.c and the
 * gamma ramp in fb_gamma.c, both compiled on every platform.
 */
#include <stdint.h>
#include <stddef.h>

/* No desktop window on the console. */
int xbox_FramebufferClientSize(int *w, int *h) { (void)w; (void)h; return 0; }
int xbox_FramebufferDisplaySize(int *w, int *h) { (void)w; (void)h; return 0; }

/* The framebuffer window's settings: nothing to do. */
void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch) { (void)fb_va; (void)pitch; }
void xbox_FramebufferWindowSetAA(uint32_t sy) { (void)sy; }
void xbox_FramebufferWindowPresent(uint32_t fb_va, uint32_t pitch) { (void)fb_va; (void)pitch; }
void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars) { (void)name; (void)max_chars; }
void xbox_FramebufferWindowFrameStats(uint32_t draws) { (void)draws; }
void xbox_FramebufferWindowStart(void) {}

/* Presentation: the renderer presents through vkr_ps5_present instead. */
void xbox_FramebufferPublishImage(const uint32_t *px, uint32_t w, uint32_t h) { (void)px; (void)w; (void)h; }
void xbox_FramebufferPublishImageVbl(const uint32_t *px, uint32_t w, uint32_t h, double vbl) { (void)px; (void)w; (void)h; (void)vbl; }
void xbox_FramebufferPublishShared(int tex, uint32_t w, uint32_t h, double vbl) { (void)tex; (void)w; (void)h; (void)vbl; }
int  xbox_FramebufferSharedMake(uint32_t w, uint32_t h, void *handles[20], uint8_t luid[8]) { (void)w; (void)h; (void)handles; (void)luid; return 0; }
int  xbox_FramebufferSharedClaim(int i) { (void)i; return 0; }
void xbox_FramebufferSharedRelease(int i) { (void)i; }

/* On-screen text (the F1 menu and toasts): the console has no such overlay,
 * so these are quiet; the game's own menus still work through the pad. */
void xbox_FramebufferMenu(const char *text) { (void)text; }
void xbox_FramebufferHint(const char *text, unsigned ms) { (void)text; (void)ms; }
void xbox_FramebufferToast(const char *text, unsigned ms) { (void)text; (void)ms; }
void xbox_FramebufferOsd(const char *text) { (void)text; }

/* Fullscreen / FPS overlay: always "as is" on the TV. */
void xbox_FramebufferSetFullscreen(int on) { (void)on; }
int  xbox_FramebufferIsFullscreen(void) { return 1; }
void xbox_FramebufferSetFpsOverlay(int on) { (void)on; }
int  xbox_FramebufferFpsOverlayOn(void) { return 0; }

void xbox_FramebufferCounters(long *flips, long *shown, long *loops) { *flips = *shown = *loops = 0; }

/* Screenshots: not through a window. */
int  xbox_FramebufferDumpBmp(const char *path) { (void)path; return 0; }
void xbox_FramebufferSnapshot(const char *path) { (void)path; }

/* The macOS main-thread window loop has no PS5 counterpart. */
void xbox_FramebufferMainThreadRun(void) {}
void xbox_FramebufferMainThreadQuit(void) {}
