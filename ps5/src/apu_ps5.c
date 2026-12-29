/* [ps5 port] Native audio output via sceAudioOut.
 *
 * The APU mixer hands over one EP period (256 stereo frames) at a time
 * (xa2_submit_samples; MIXER_FRAME_SAMPLES in apu_core.c). A ring holds them;
 * a dedicated output thread drains the ring into the console's main audio
 * port, 256 frames a grain, and sceAudioOutOutput blocks until the previous
 * grain has started playing, so the loop runs at exactly the output rate.
 * mcpx_apu_pace_step reads xa2_queued_samples (the ring fill) to pace the APU
 * against the device, so the guest neither runs away nor stalls.
 *
 * The mechanics follow the Def Jam: Fight for NY PS5 backend
 * (apu_xaudio2.c under __PROSPERO__), with its fixes for the console: a
 * 64-frame fade around a gap (no clicks), a 3-buffer preroll so the device
 * starts on a full ring, and the output thread moved off the guest CPU at a
 * realtime priority above the title's.
 */
#include "apu_xaudio2.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>

/* sceAudioOut, from the SDK's libSceAudioOut. */
int32_t sceAudioOutInit(void);
int32_t sceAudioOutOpen(int32_t user_id, int32_t type, int32_t index,
                        uint32_t len, uint32_t freq, uint32_t param);
int32_t sceAudioOutOutput(int32_t handle, const void *ptr);
int32_t sceAudioOutClose(int32_t handle);

/* SSX3 PS5 helpers (host_ps5.c / ps5_profile.c in the Def Jam port). Weak so
 * this backend still builds where they are absent (the SSX3 port is leaner:
 * no guest-CPU mask, no sampling profiler). */
extern void ps5_prof_register(const char *name) __attribute__((weak));
extern void ps5_off_guest_cpu(void) __attribute__((weak));

#define XA2_SAMPLE_RATE   48000
#define XA2_CHANNELS      2
#define XA2_BUF_SAMPLES   1024    /* reported buffer size (pacing marks) */
#define XA2_NUM_BUFS      3
#define PS5_GRAIN         256     /* the console port's grain, in frames */
#define RING_FRAMES       8192    /* power of two, far over what is queued */
/* One submission of slack each way over the desktop: the console has no device
 * queue of its own between this ring and the output, and the gaps logged
 * before followed late timers of 5 to 15 ms. */
#define XA2_PREROLL       (3 * XA2_BUF_SAMPLES)
#define XA2_RING_MAX      (5 * XA2_BUF_SAMPLES)
/* A gap used to start and end with a step (two clicks around the hole);
 * 64 frames (1.3 ms) of ramp at each end make them inaudible. */
#define XA2_FADE 64

static volatile int g_dev;      /* the audio port's handle + 1; 0 = none */
static pthread_mutex_t g_ring_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_out_thread;
static volatile int g_out_running;
static int16_t  g_ring[RING_FRAMES][XA2_CHANNELS];
static unsigned g_ring_r, g_ring_w;   /* free-running frame counters */
static volatile int g_initialized;
static int      g_frames_written;     /* periods handed to the ring */
static uint64_t g_samples_queued;     /* samples handed to the ring, ever */
static int      g_dry;                /* the output is in a gap */
static int      g_primed;             /* enough queued to play from */
static int      g_dropped, g_starved; /* refused submissions, gaps */
static int16_t  g_last_out[XA2_CHANNELS];
static int      g_fade_in;

static void fade_out_into(int16_t (*out)[XA2_CHANNELS], unsigned n)
{
    unsigned i, c, k = n < XA2_FADE ? n : XA2_FADE;
    for (i = 0; i < n; i++)
        for (c = 0; c < XA2_CHANNELS; c++)
            out[i][c] = i < k ? (int16_t)((int)g_last_out[c] * (int)(k - 1 - i) / (int)k) : 0;
    for (c = 0; c < XA2_CHANNELS; c++)
        g_last_out[c] = 0;
}

/* Drain one grain (want frames) from the ring into out[]. Called by the output
 * thread under g_ring_lock; sceAudioOutOutput is called outside it. */
static void fill_grain(int16_t (*out)[XA2_CHANNELS], unsigned want)
{
    unsigned have = g_ring_w - g_ring_r, i;

    if (!g_primed) {
        if (have < (unsigned)XA2_PREROLL) {
            fade_out_into(out, want);
            return;
        }
        g_primed = 1;
        g_fade_in = XA2_FADE;
    }
    if (have > want)
        have = want;
    for (i = 0; i < have; i++)
        memcpy(out[i], g_ring[(g_ring_r + i) % RING_FRAMES], sizeof out[i]);
    g_ring_r += have;
    for (i = 0; i < have && g_fade_in > 0; i++, g_fade_in--) {
        unsigned c;
        int gain = XA2_FADE - g_fade_in + 1;
        for (c = 0; c < XA2_CHANNELS; c++)
            out[i][c] = (int16_t)((int)out[i][c] * gain / XA2_FADE);
    }
    if (have > 0)
        memcpy(g_last_out, out[have - 1], sizeof g_last_out);
    if (have < want) {
        fade_out_into(out + have, want - have);
        if (!g_dry && g_frames_written > 0) {
            g_dry = 1;
            g_starved++;
        }
        g_primed = 0;
    } else {
        g_dry = 0;
    }
}

/* Reset everything the ring and the mixer see, for a clean restart after the
 * port was reopened. Called from the output thread; the mixer is inactive
 * (g_initialized == 0) while it happens. */
static void reinit_ring(void)
{
    pthread_mutex_lock(&g_ring_lock);
    g_ring_r = g_ring_w = 0;
    g_frames_written = 0;
    g_samples_queued = 0;
    g_dry = 0;
    g_primed = 0;
    g_starved = 0;
    g_dropped = 0;
    g_fade_in = 0;
    memset(g_last_out, 0, sizeof g_last_out);
    pthread_mutex_unlock(&g_ring_lock);
}

static void *out_thread(void *unused)
{
    static int16_t buf[PS5_GRAIN * XA2_CHANNELS] __attribute__((aligned(256)));
    unsigned failures = 0, retry_ms = 100;
    (void)unused;

    if (ps5_prof_register)
        ps5_prof_register("audio out");
    {
        struct sched_param sp;
        int e;
        memset(&sp, 0, sizeof sp);
        sp.sched_priority = 650;
        e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
        fprintf(stderr, "[XA2] output thread priority 650 (%s)\n", e ? "refused" : "ok");
    }
    while (g_out_running) {
        int r;
        if (ps5_off_guest_cpu)
            ps5_off_guest_cpu();
        pthread_mutex_lock(&g_ring_lock);
        fill_grain((int16_t (*)[XA2_CHANNELS])buf, PS5_GRAIN);
        pthread_mutex_unlock(&g_ring_lock);
        r = sceAudioOutOutput(g_dev - 1, buf);
        if (r < 0) {
            /* It paces this loop; failing at once would drain the ring in a
             * moment and keep a CPU busy for good. */
            if (failures++ < 4)
                fprintf(stderr, "[XA2] sceAudioOutOutput failed (0x%x)\n", (unsigned)r);
            if (failures >= 200) {
                /* A whole second of failures: the device changed. Reopen and
                 * keep retrying with a progressive interval (no CPU spin). */
                int port = g_dev - 1;
                fprintf(stderr, "[XA2] audio output failing; reopening the port\n");
                sceAudioOutClose(port);
                g_dev = 0;
                g_initialized = 0;          /* the mixer paces by the host clock */
                while (g_out_running) {
                    port = sceAudioOutOpen(0xFF, 0, 0, PS5_GRAIN, XA2_SAMPLE_RATE, 1);
                    if (port >= 0)
                        break;
                    usleep(retry_ms * 1000);
                    if (retry_ms < 5000)
                        retry_ms *= 2;      /* 100, 200, 400, ... capped at 5 s */
                }
                if (port >= 0) {
                    g_dev = port + 1;
                    failures = 0;
                    retry_ms = 100;
                    reinit_ring();
                    g_initialized = 1;
                    fprintf(stderr, "[XA2] audio output reopened (port %d)\n", port);
                }
            }
            usleep(5000);
        } else {
            failures = 0;           /* a good grain resets the failure count */
        }
    }
    return NULL;
}

int xa2_init(void)
{
    int port, ir;
    if (g_initialized)
        return 1;
    ir = sceAudioOutInit();   /* idempotent; may report "already initialised" */
    if (ir < 0)
        fprintf(stderr, "[XA2] sceAudioOutInit returned 0x%x\n", (unsigned)ir);
    port = sceAudioOutOpen(0xFF /* system user */, 0 /* main */, 0, PS5_GRAIN,
                           XA2_SAMPLE_RATE, 1 /* s16 stereo */);
    if (port < 0) {
        fprintf(stderr, "[XA2] sceAudioOutOpen failed (0x%x)\n", (unsigned)port);
        return 0;
    }
    g_dev = port + 1;
    g_out_running = 1;
    if (pthread_create(&g_out_thread, NULL, out_thread, NULL) != 0) {
        sceAudioOutClose(port);
        g_dev = 0;
        g_out_running = 0;
        return 0;
    }
    g_initialized = 1;
    g_frames_written = 0;
    fprintf(stderr, "[XA2] PS5 audio output initialized (%d Hz, %d channels, port %d)\n",
            XA2_SAMPLE_RATE, XA2_CHANNELS, port);
    return 1;
}

void xa2_shutdown(void)
{
    if (g_out_running) {
        g_out_running = 0;
        pthread_join(g_out_thread, NULL);
    }
    if (g_dev) {
        sceAudioOutClose(g_dev - 1);
        g_dev = 0;
    }
    if (g_initialized)
        fprintf(stderr, "[XA2] shut down (%d periods written, %u gaps, %d refused)\n",
                g_frames_written, (unsigned)g_starved, g_dropped);
    g_initialized = 0;
}

int xa2_is_active(void)
{
    return g_initialized;
}

int xa2_submit_samples(const int16_t *samples, int num_samples)
{
    unsigned n = (unsigned)(num_samples > XA2_BUF_SAMPLES ? XA2_BUF_SAMPLES : num_samples), i;
    int ok = 1;

    if (!g_initialized || !g_dev)
        return 0;
    {
        static int told, seen;
        if (g_starved != seen && told < 60) {
            fprintf(stderr, "[XA2] the device ran dry (gap %d, %d frames written, %d submissions refused)\n",
                    g_starved, g_frames_written, g_dropped);
            told++;
        }
        seen = g_starved;
    }
    pthread_mutex_lock(&g_ring_lock);
    if (g_ring_w - g_ring_r + n > (unsigned)XA2_RING_MAX) {
        g_dropped++;
        ok = 0;
    } else {
        for (i = 0; i < n; i++)
            memcpy(g_ring[(g_ring_w + i) % RING_FRAMES], samples + i * XA2_CHANNELS,
                   sizeof g_ring[0]);
        g_ring_w += n;
        g_frames_written++;
        g_samples_queued += n;
    }
    pthread_mutex_unlock(&g_ring_lock);
    return ok;
}

int xa2_get_buffer_size(void)
{
    return XA2_BUF_SAMPLES;
}

int xa2_get_buffer_count(void)
{
    return XA2_NUM_BUFS;
}

int xa2_queued_samples(void)
{
    unsigned have;
    if (!g_initialized || !g_dev)
        return 0;
    pthread_mutex_lock(&g_ring_lock);
    have = g_ring_w - g_ring_r;
    pthread_mutex_unlock(&g_ring_lock);
    return (int)have;
}

void xa2_expect_drain(void)
{
    pthread_mutex_lock(&g_ring_lock);
    g_dry = 1;
    pthread_mutex_unlock(&g_ring_lock);
}

unsigned xa2_underruns(void)
{
    return (unsigned)g_starved;
}

/* Samples the device has consumed: everything handed to the ring minus what is
 * still queued. Read against the wall clock this is the host-side starvation
 * measure (apu_core.c). */
uint64_t xa2_samples_played(void)
{
    uint64_t queued;
    if (!g_initialized || !g_dev)
        return 0;
    pthread_mutex_lock(&g_ring_lock);
    queued = (uint64_t)(g_ring_w - g_ring_r);
    pthread_mutex_unlock(&g_ring_lock);
    return g_samples_queued > queued ? g_samples_queued - queued : 0;
}
