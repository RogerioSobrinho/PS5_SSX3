/* [ps5 port] Paths, logs and display setup for the SSX 3 PS5 build.
 *
 * The game's own main.c already reads RECOMP_GAME_DIR / RECOMP_SAVE_DIR /
 * RECOMP_SYSTEM_DIR and calls xbox_InputInit (provided by input_ps5.c here);
 * this file points them at the console's layout and sends stdout/stderr to
 * files in the app folder (there is no terminal, and /app0 is the app's own
 * bind of its writable install folder, so "<root>/logs" is writable).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <pthread.h>

/* How the app sees its own folder, and where it is installed. */
#define SSX3_PS5_ROOT     "/app0"
#define SSX3_PS5_ROOT_ALT "/data/homebrew/PPSA92048"

static char s_root[256];

/* The app CRT calls this hook after main returns. The shell owns title
 * shutdown. Keep the process alive while it handles the request. */
extern int sceSystemServiceLoadExec(const char *, const char *const *);
void catchReturnFromMain(int status)
{
    fprintf(stderr, "[PS5] main returned %d; requesting title close\n", status);
    (fflush)(stdout);
    (fflush)(stderr);
    int rc = sceSystemServiceLoadExec("exit", NULL);
    if (rc < 0) {
        fprintf(stderr, "[PS5] Shell close failed: 0x%x; close the title from Home\n", (unsigned)rc);
        (fflush)(stderr);
    }
    for (;;) sleep(1);
}

const char *ps5_root(void)
{
    static const char *const cand[] = { SSX3_PS5_ROOT, SSX3_PS5_ROOT_ALT };
    struct stat st;
    char probe[320];
    unsigned i;

    if (s_root[0])
        return s_root;
    snprintf(s_root, sizeof s_root, "%s", SSX3_PS5_ROOT_ALT);
    for (i = 0; i < sizeof cand / sizeof cand[0]; i++) {
        snprintf(probe, sizeof probe, "%s/eboot.bin", cand[i]);
        if (stat(probe, &st) == 0) {
            snprintf(s_root, sizeof s_root, "%s", cand[i]);
            break;
        }
    }
    return s_root;
}

/* The TV's size, as the game wants it for RECOMP_RES / widescreen "auto".
 * 4K when asked (the presenter also picks 4K), else 1080p. */
void ps5_display_size(int *w, int *h)
{
    *w = getenv("RECOMP_OUTPUT_4K") ? 3840 : 1920;
    *h = getenv("RECOMP_OUTPUT_4K") ? 2160 : 1080;
}

/* stdout/stderr -> files in /data/SSX3/logs (a fixed, writable path that does
 * not depend on where the fPKG was installed: the app's saves already live in
 * /data/SSX3/save). Fully buffered, and a side thread flushes once a second:
 * a flush (or worse, an unbuffered write) on a game thread is a multi-ms hitch
 * on the console's slow app filesystem -- the title stalls to a black screen
 * under it. The runtime's own fflush is a no-op (ps5_quiet_fflush.h), so the
 * real one is reached as (fflush)(stream). */
static void *log_flush_thread(void *arg)
{
    (void)arg;
    for (;;) {
        usleep(1000000);
        (fflush)(stdout);
        (fflush)(stderr);
    }
    return NULL;
}

/* Watchdog for the 43% load stall: fires when the game is on the loading
 * screen (not in-game), a load has started, and the streamer's requests have
 * not advanced for 15 s -- even though the guest keeps running (rendering and
 * kernel calls continue). Dumps the streamer state ([STREAMDUMP]: request
 * list, slots, resources) so a stall is visible in the log. A false positive
 * only adds a few lines. */
static void *load_watchdog_thread(void *arg)
{
    extern int ssx3_InGameNow(void);
    extern long ssx3_StreamProgress(void);
    extern void ssx3_StreamDump(void);
    long last, now;
    unsigned quiet = 0;
    (void)arg;
    sleep(20);                          /* boot + the first load pass */
    last = ssx3_StreamProgress();
    for (;;) {
        sleep(5);
        now = ssx3_StreamProgress();
        if (!ssx3_InGameNow() && last > 0 && now == last) {
            if (++quiet >= 3) {         /* 15 s with no stream progress */
                quiet = 0;
                fprintf(stderr, "[WATCHDOG] load stalled 15 s (stream progress %ld):\n", now);
                ssx3_StreamDump();
            }
        } else {
            quiet = 0;
        }
        last = now;
    }
    return NULL;
}

/* Forward: the renderer context (src/vk/vkr.h), used only as an opaque pointer. */
typedef struct VkrContext VkrContext;
extern VkrContext *vkr_backend_context(void);
extern void vkr_pipeline_cache_save(VkrContext *c);
extern void vkr_mem_info(const VkrContext *c, uint32_t *textures, uint32_t *image_mb);
extern int ssx3_InGameNow(void);

/* Save the pipeline cache when the game returns to the menu, and every minute
 * as a fallback, so the compiled pipelines survive a crash. Runs on its own
 * thread: the write to the console's filesystem must not hitch the game. Also
 * logs the graphics memory every minute (crash diagnostics). */
static void *pipeline_cache_thread(void *arg)
{
    int was_in_game = 0;
    unsigned ticks = 0;
    (void)arg;
    sleep(30);                          /* let the first load finish */
    for (;;) {
        VkrContext *vk;
        sleep(5);
        vk = vkr_backend_context();
        if (!vk)
            continue;
        {
            int in_game = ssx3_InGameNow();
            ticks++;
            if (ticks >= 12) {          /* every 60 s: telemetry + a cache save */
                uint32_t ntex = 0, mb = 0;
                struct rusage ru;
                ticks = 0;
                vkr_mem_info(vk, &ntex, &mb);
                getrusage(RUSAGE_SELF, &ru);
                fprintf(stderr, "[VKR] memory: %u textures, %u MB images, peak RSS %ld KB\n",
                        ntex, mb, (long)ru.ru_maxrss);
                vkr_pipeline_cache_save(vk);
            } else if (was_in_game && !in_game) {
                fprintf(stderr, "[VKR] menu return: saving the pipeline cache\n");
                vkr_pipeline_cache_save(vk);
            }
            was_in_game = in_game;
        }
    }
    return NULL;
}

/* Diagnostic only. The game clock stays unchanged. */
static void tsc_diag(void)
{
    extern uint64_t sceKernelReadTsc(void);
    extern uint64_t sceKernelGetTscFrequency(void);
    uint64_t reported = sceKernelGetTscFrequency();
    uint64_t t0, t1, ns, measured = 0;
    struct timespec a, b;

    clock_gettime(CLOCK_MONOTONIC, &a);
    t0 = sceKernelReadTsc();
    usleep(20000);
    t1 = sceKernelReadTsc();
    clock_gettime(CLOCK_MONOTONIC, &b);
    ns = (uint64_t)(b.tv_sec - a.tv_sec) * 1000000000ULL
         + (uint64_t)b.tv_nsec - (uint64_t)a.tv_nsec;
    if (ns)
        measured = (t1 - t0) * 1000000000ULL / ns;
    fprintf(stderr, "[PS5] TSC: reported %llu Hz, measured %llu Hz\n",
            (unsigned long long)reported, (unsigned long long)measured);
}

static void redirect_logs(void)
{
    char path[512];
    pthread_t th;

    mkdir("/data/SSX3", 0777);
    snprintf(path, sizeof path, "/data/SSX3/logs");
    mkdir(path, 0777);
    {
        /* keep the previous run's logs (a crash then a relaunch keeps its log) */
        const char *names[] = { "ssx3.log", "ssx3.log.err" };
        size_t i;
        for (i = 0; i < sizeof names / sizeof names[0]; i++) {
            char cur[512], prev[520];
            snprintf(cur, sizeof cur, "/data/SSX3/logs/%s", names[i]);
            snprintf(prev, sizeof prev, "%s.prev", cur);
            (void)rename(cur, prev);
        }
    }
    snprintf(path, sizeof path, "/data/SSX3/logs/ssx3.log");
    if (freopen(path, "w", stdout))
        setvbuf(stdout, NULL, _IOFBF, 1 << 16);
    snprintf(path, sizeof path, "/data/SSX3/logs/ssx3.log.err");
    if (freopen(path, "w", stderr))
        setvbuf(stderr, NULL, _IOFBF, 1 << 16);
    if (pthread_create(&th, NULL, log_flush_thread, NULL) == 0)
        pthread_detach(th);
}

/* Both workers inspect guest addresses. Setup can stay open indefinitely
 * before the guest memory map exists. */
void ps5_start_game_monitors(void)
{
    pthread_t th;
    if (pthread_create(&th, NULL, load_watchdog_thread, NULL) == 0)
        pthread_detach(th);
    if (pthread_create(&th, NULL, pipeline_cache_thread, NULL) == 0)
        pthread_detach(th);
}

/* Called once from main() before the game boots. */
void ps5_setup(void)
{
    const char *root = ps5_root();
    char buf[512];

    redirect_logs();
    tsc_diag();
    fprintf(stderr, "[PS5] SSX 3 (PS5) starting (log: /data/SSX3/logs/ssx3.log.err, root %s)\n", root);

    /* RADV's shader cache: the driver defaults to /app0/radv-shader-cache
     * (read-only) and silently disables itself. Point it at a writable folder
     * so compiled shaders/pipelines survive between runs (fewer compile
     * stutters). Must be set before the Vulkan device is created. */
    mkdir("/data/SSX3/radv-shader-cache", 0777);
    setenv("MESA_SHADER_CACHE_DIR", "/data/SSX3/radv-shader-cache", 1);

    snprintf(buf, sizeof buf, "%s/GameData", root);
    setenv("RECOMP_GAME_DIR", buf, 1);
    snprintf(buf, sizeof buf, "%s/hd-textures", root);
    setenv("RECOMP_HDTEX", buf, 1);   /* PS5 button prompt pack */
    setenv("RECOMP_SAVE_DIR", "/data/SSX3/save-local", 0);
    setenv("RECOMP_SYSTEM_DIR", "/data/SSX3/system-local", 0);
    setenv("RECOMP_OUTPUT_4K", "1", 1);
    setenv("RECOMP_KEYBOARD", "0", 1);       /* no keyboard on the console */
    /* Keep a bounded cadence summary for acceptance runs. Detailed traces
     * and the on-screen counter are opt-in and independent. */
    int fps=0, diagnostics=0, cadence=1, msaa=2, profile=1;
    int precision=1, fastpoll=1, quantum=2, deep=0;
    int drawdist=0, shadow=8;   /* drawdist 0 = the proven 1.5x default */
    FILE *options=fopen("/data/SSX3/ps5.ini","r");
    if (options) {
        char line[96], key[32];
        int v;
        while (fgets(line,sizeof line,options)) {
            if (sscanf(line,"%31[a-z]=%4d",key,&v)!=2) continue;
            if (!strcmp(key,"msaa") && (v==0 || v==2 || v==4)) msaa=v;
            if (!strcmp(key,"quantum") && (v==2 || v==4)) quantum=v;
            if (!strcmp(key,"drawdist") && (v==1 || v==2)) drawdist=v;
            if (!strcmp(key,"shadow") && (v==1 || v==4 || v==8)) shadow=v;
            if (v!=0 && v!=1) continue;
            if (!strcmp(key,"fps")) fps=v;
            if (!strcmp(key,"diagnostics")) diagnostics=v;
            if (!strcmp(key,"cadence")) cadence=v;
            if (!strcmp(key,"profile")) profile=v;
            if (!strcmp(key,"precision")) precision=v;
            if (!strcmp(key,"fastpoll")) fastpoll=v;
            if (!strcmp(key,"deep")) deep=v;
        }
        fclose(options);
    }
    setenv("RECOMP_MSAA",msaa==4?"4":msaa==2?"2":"0",1);
    setenv("RECOMP_DRAW_DIST",drawdist==2?"2":drawdist==1?"1":"1.5",1);
    setenv("RECOMP_SHADOW_RES",shadow==8?"8":shadow==4?"4":"1",1);
    setenv("RECOMP_FRAME_PRECISION",precision?"1":"0",1);
    setenv("RECOMP_GUEST_FAST_POLL",fastpoll?"1":"0",1);
    setenv("RECOMP_GUEST_QUANTUM",quantum==2?"2":"4",1);
    setenv("RECOMP_FPS_OVERLAY",fps?"1":"0",1);
    setenv("RECOMP_PRESENT_TRACE",cadence?"1":"0",1);
    setenv("RECOMP_LOG_LEVEL",diagnostics?"debug":"info",1);
    if (profile || diagnostics) {
        setenv("RECOMP_VKR_GPUPROF","14",1);
        setenv("RECOMP_VKR_GPUPROF_FRAME","1",1);
        setenv("RECOMP_FRAMETIMER_STATS","1",1);
    }
    if (deep) {
        /* Where the render thread's time goes (decode+upload vs draw vs flip)
         * and who holds the guest CPU long enough to stall a frame. */
        setenv("RECOMP_VKR_STATS","1",1);
        setenv("RECOMP_GUEST_CPU_TRACE","2",1);
        setenv("RECOMP_FRAME_STATS","1",1);
    }
    if (diagnostics) setenv("RECOMP_DS_TRACE","1",1);
    fprintf(stderr,"[PS5] perf-rc10 drawdist=%d shadow=%d precision=%d fastpoll=%d quantum=%d deep=%d msaa=%d fps=%d diagnostics=%d cadence=%d profile=%d\n",
            drawdist,shadow,precision,fastpoll,quantum,deep,
            msaa,fps,diagnostics,cadence,profile || diagnostics);
    {
        /* The MMIO trap reads instructions from code.bin (code is execute-only
         * on the PS5). */
        extern int mmio_trap_load_code(const char *path);
        char code[512];
        snprintf(code, sizeof code, "%s/code.bin", root);
        if (mmio_trap_load_code(code) != 0)
            fprintf(stderr, "[PS5] code.bin missing (MMIO trap will not decode)\n");
    }
    fprintf(stderr, "[PS5] app game dir %s (root %s)\n", getenv("RECOMP_GAME_DIR"), root);
}
