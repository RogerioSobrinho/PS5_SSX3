/* [ps5 port] DualSense -> the toolkit's XPP input interface.
 *
 * Reads up to four DualSense controllers with scePad and fills the
 * XBOX_INPUT_STATE the game's XPP layer expects, with the same coverage the
 * Def Jam port has: every face button, the d-pad, both sticks (with the
 * full range), the analog triggers, and two-motor rumble. Button bits follow
 * XInput (A=0x1000, B=0x2000, X=0x4000, Y=0x8000, shoulders 0x0100/0x0200).
 */
#include "xinput_xbox.h"   /* XBOX_INPUT_STATE, XBOX_GAMEPAD_*, WORD/BYTE/... */

#include <stdint.h>
#include <stdatomic.h>
#include <string.h>
#include <stdio.h>

/* ── PS5 system calls (resolved against the SDK stubs at link) ────────── */
int  sceUserServiceInitialize(void *params);
int  sceUserServiceGetForegroundUser(int32_t *user);
int  sceUserServiceGetLoginUserIdList(void *list);
int  scePadInit(void);
int  scePadOpen(int32_t user, int32_t type, int32_t index, const void *param);
int  scePadGetHandle(int32_t user, int32_t type, int32_t index);
int  scePadReadState(int32_t handle, void *data);
int  scePadSetVibration(int32_t handle, const void *param);
int  scePadSetVibrationMode(int32_t handle, int32_t mode);
int  scePadSetLightBar(int32_t handle, const void *param);

typedef struct { int32_t user_id[4]; } LoginUserIdList;
typedef struct { uint8_t large_motor, small_motor; } VibrationParam;
/* ScePadLightBarParam: r, g, b, then a reserved byte (4 bytes, no padding). */
typedef struct { uint8_t r, g, b, reserved; } LightBarParam;

/* The start of ScePadData (layout verified on hardware by ps5-plume-triangle
 * and the Def Jam port); the rest we don't need but the buffer is sized to
 * the whole record so scePadReadState never writes past it. */
typedef struct {
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry;
    uint8_t  l2, r2;
    uint8_t  rest[256];
} PadData;

enum {
    PAD_L3 = 0x2, PAD_R3 = 0x4, PAD_OPTIONS = 0x8,
    PAD_UP = 0x10, PAD_RIGHT = 0x20, PAD_DOWN = 0x40, PAD_LEFT = 0x80,
    PAD_L1 = 0x400, PAD_R1 = 0x800,
    PAD_TRIANGLE = 0x1000, PAD_CIRCLE = 0x2000, PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000,
    PAD_TOUCHPAD = 0x100000,
    PAD_SYSTEM_USER = 0xFF,
};

/* XInput bits (the header only names the d-pad/start/back/thumb ones). */
#define XBOX_GAMEPAD_A              0x1000
#define XBOX_GAMEPAD_B              0x2000
#define XBOX_GAMEPAD_X              0x4000
#define XBOX_GAMEPAD_Y              0x8000
#define XBOX_GAMEPAD_LEFT_SHOULDER  0x0100
#define XBOX_GAMEPAD_RIGHT_SHOULDER 0x0200

/* One controller slot (Xbox port 0-3). */
typedef struct { int32_t user; atomic_int handle; atomic_uint failures; } Pad;

static Pad s_pads[XBOX_MAX_CONTROLLERS];
static atomic_int s_blocked;
static atomic_uint game_reads, game_changes;
extern uint32_t xbox_TickCountMs(void);
extern void ssx3_DsRebind(int32_t);

/* Host polling continues even when the guest stops requesting input. */
static int read_pad(unsigned port, PadData *d)
{
    Pad *pad = &s_pads[port];
    int h = pad->handle;
    if (h < 0) return 0;
    int rc = scePadReadState(h, d);
    if (!rc) {
        unsigned n = atomic_exchange(&pad->failures, 0);
        if (n) fprintf(stderr, "[PAD] P%u recovered after %u errors\n", port+1, n);
        return 1;
    }
    unsigned n = atomic_fetch_add(&pad->failures, 1) + 1;
    if (n == 1)
        fprintf(stderr, "[PAD] P%u read failed rc=0x%x\n", port+1, (unsigned)rc);
    if (n == 4 || n % 80 == 0) {
        int next = scePadGetHandle(pad->user, 0, 0);
        if (next < 0) next = scePadOpen(pad->user, 0, 0, NULL);
        fprintf(stderr, "[PAD] P%u retry errors=%u handle=%d -> %d\n", port+1,n,h,next);
        if (next >= 0 && next != h && atomic_compare_exchange_strong(&pad->handle,&h,next)) {
            scePadSetVibrationMode(next, 2);
            if (!port) ssx3_DsRebind(next);
        }
    }
    return 0;
}
static int  s_initialized;

/* 0..255 with 128 at rest -> a symmetric -32767..32767 axis. Symmetric so the
 * -axis() below never overflows a short: the old negative side used *256,
 * which put full up at -32768; -(-32768) is +32768, which does not fit a
 * short and wrapped back to -32768 (full down) -- pushing the stick forward
 * read as brake and the Y axis felt lopsided. */
static short axis(uint8_t v)
{
    int a = (int)v - 128;
    return (short)(a < 0 ? a * 32767 / 128 : a * 32767 / 127);
}

/* Open one DualSense for the foreground user (player 1), then any other
 * signed-in users. Sets the two-motor rumble mode the DualSense needs
 * (in haptics mode scePadSetVibration's motors do nothing). */
static void open_pads(void)
{
    LoginUserIdList users;
    int32_t fg = -1, sorted[4] = { -1, -1, -1, -1 };
    int n = 0, i, u;

    for (i = 0; i < 4; i++) {
        s_pads[i].handle = -1;
        users.user_id[i] = -1;
    }
    {
        int r = sceUserServiceGetLoginUserIdList(&users);
        fprintf(stderr, "[PS5] login user list -> 0x%x: %d %d %d %d\n", (unsigned)r,
                users.user_id[0], users.user_id[1], users.user_id[2], users.user_id[3]);
    }
    {
        int r = sceUserServiceGetForegroundUser(&fg);
        fprintf(stderr, "[PS5] foreground user -> 0x%x (%d)\n", (unsigned)r, fg);
        if (r == 0 && fg >= 0 && fg != PAD_SYSTEM_USER)
            sorted[n++] = fg;               /* the player who started is player 1 */
    }
    for (i = 0; i < 4 && n < 4; i++)
        if (users.user_id[i] >= 0 && users.user_id[i] != fg
                && users.user_id[i] != PAD_SYSTEM_USER)
            sorted[n++] = users.user_id[i];

    for (u = 0; u < n; u++) {
        int32_t h = scePadOpen(sorted[u], 0, 0, NULL);
        if (h < 0)
            h = scePadGetHandle(sorted[u], 0, 0);
        if (h < 0) {
            fprintf(stderr, "[PS5] pad for user 0x%x: open failed (0x%x)\n",
                    (unsigned)sorted[u], (unsigned)h);
            continue;
        }
        fprintf(stderr, "[PS5] pad for user 0x%x: handle %d\n", (unsigned)sorted[u], h);
        scePadSetVibrationMode(h, 2);   /* two-motor rumble */
        {
            LightBarParam lb = { 0x20, 0xB0, 0xFF, 0 };   /* SSX3's icy blue */
            scePadSetLightBar(h, &lb);
        }
        s_pads[u].user = sorted[u];
        s_pads[u].handle = h;
    }
    fprintf(stderr, "[PS5] %d pad(s) opened\n", n);
}

extern void ssx3_DsInit(int32_t,int32_t);
extern int ssx3_DsGameRumble(uint8_t,uint8_t);

void xbox_InputInit(void)
{
    int r;
    if (s_initialized)
        return;
    s_initialized = 1;
    r = sceUserServiceInitialize(NULL);
    fprintf(stderr, "[PS5] sceUserServiceInitialize -> 0x%x\n", (unsigned)r);
    r = scePadInit();
    fprintf(stderr, "[PS5] scePadInit -> 0x%x\n", (unsigned)r);
    if (r >= 0) {
        open_pads();
        ssx3_DsInit(s_pads[0].handle,s_pads[0].user);
    }
}

uint32_t ps5_setup_buttons(void)
{
    PadData data;
    for (int i = 0; i < XBOX_MAX_CONTROLLERS; ++i)
        if (s_pads[i].handle >= 0 && !scePadReadState(s_pads[i].handle, &data) && data.buttons)
            return data.buttons;
    return 0;
}

/* Fill the XBOX_INPUT_STATE from one DualSense's ScePadData. */
static void map_pad(const PadData *d, XBOX_INPUT_STATE *pState)
{
    uint32_t b = d->buttons;
    WORD w = 0;

    if (b & PAD_UP)        w |= XBOX_GAMEPAD_DPAD_UP;
    if (b & PAD_DOWN)      w |= XBOX_GAMEPAD_DPAD_DOWN;
    if (b & PAD_LEFT)      w |= XBOX_GAMEPAD_DPAD_LEFT;
    if (b & PAD_RIGHT)     w |= XBOX_GAMEPAD_DPAD_RIGHT;
    if (b & PAD_OPTIONS)   w |= XBOX_GAMEPAD_START;
    if (b & PAD_TOUCHPAD)  w |= XBOX_GAMEPAD_BACK;
    if (b & PAD_L3)        w |= XBOX_GAMEPAD_LEFT_THUMB;
    if (b & PAD_R3)        w |= XBOX_GAMEPAD_RIGHT_THUMB;
    /* PS2-style layout (matches SSX 3 on PlayStation 2): Cross = jump,
     * Square = boost + tweak, Circle = handplant, Triangle = cancel/tweak,
     * and the grabs/pushes on the shoulder/trigger buttons. */
    if (b & PAD_CROSS)     w |= XBOX_GAMEPAD_A;
    if (b & PAD_SQUARE)    w |= XBOX_GAMEPAD_B | XBOX_GAMEPAD_X;
    if (b & PAD_CIRCLE)    w |= XBOX_GAMEPAD_LEFT_SHOULDER | XBOX_GAMEPAD_RIGHT_SHOULDER;
    if (b & PAD_TRIANGLE)  w |= XBOX_GAMEPAD_Y;

    memset(pState, 0, sizeof *pState);
    pState->Gamepad.wButtons = w;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_A]        = (b & PAD_CROSS)    ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_B]        = (b & PAD_SQUARE)   ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_X]        = (b & PAD_SQUARE)   ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_Y]        = (b & PAD_TRIANGLE) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_BLACK]    = (b & PAD_CIRCLE) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_WHITE]    = (b & PAD_CIRCLE) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_LTRIGGER] = (b & PAD_L1) ? 255 : d->l2;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] = (b & PAD_R1) ? 255 : d->r2;
    pState->Gamepad.sThumbLX = axis(d->lx);
    pState->Gamepad.sThumbLY = (short)-axis(d->ly);   /* up is negative, like XInput */
    pState->Gamepad.sThumbRX = axis(d->rx);
    pState->Gamepad.sThumbRY = (short)-axis(d->ry);
}

DWORD xbox_InputGetState(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    PadData d;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pState)
        return ERROR_DEVICE_NOT_CONNECTED;

    if (s_blocked) {                       /* a host menu has the input */
        memset(pState, 0, sizeof *pState);
        return ERROR_SUCCESS;
    }
    if (s_pads[dwPort].handle < 0)
        return ERROR_DEVICE_NOT_CONNECTED;

    memset(&d, 0, sizeof d);
    int ok = read_pad(dwPort, &d);
    if (!dwPort) {
        extern void ssx3_DsConnected(int);
        ssx3_DsConnected(ok);
    }
    if (!ok) {
        memset(pState, 0, sizeof *pState);
        /* Keep an already-open guest port pollable during a read failure. */
        return ERROR_SUCCESS;
    }
    if (!dwPort) {
        static atomic_uint prev;
        ++game_reads;
        if (atomic_exchange(&prev, d.buttons) != d.buttons) ++game_changes;
    }

    {
        /* Startup diagnostic only; no recurring button logs in a race. */
        static unsigned n_reads, n_buttons;
        n_reads++;
        if (n_reads <= 3 || (d.buttons && n_buttons<3)) {
            if (d.buttons) n_buttons++;
            fprintf(stderr, "[PS5] pad %u: buttons=0x%08X lx=%u ly=%u (read #%u)\n",
                    (unsigned)dwPort, (unsigned)d.buttons, (unsigned)d.lx, (unsigned)d.ly,
                    n_reads);
        }
    }

    map_pad(&d, pState);
    return ERROR_SUCCESS;
}

DWORD xbox_InputSetState(DWORD dwPort, const XBOX_VIBRATION *pVibration)
{
    VibrationParam v;

    if (dwPort >= XBOX_MAX_CONTROLLERS || s_pads[dwPort].handle < 0)
        return ERROR_DEVICE_NOT_CONNECTED;
    if (pVibration) {
        v.large_motor = (uint8_t)(pVibration->wLeftMotorSpeed >> 8);
        v.small_motor = (uint8_t)(pVibration->wRightMotorSpeed >> 8);
        if (dwPort != 0 || !ssx3_DsGameRumble(v.large_motor, v.small_motor))
            scePadSetVibration(s_pads[dwPort].handle, &v);
    }
    return ERROR_SUCCESS;
}

BOOL xbox_InputIsConnected(DWORD dwPort)
{
    return (dwPort < XBOX_MAX_CONTROLLERS && s_pads[dwPort].handle >= 0);
}

DWORD xbox_InputGetCapabilities(DWORD dwPort, DWORD dwFlags, XBOX_INPUT_CAPABILITIES *pCaps)
{
    (void)dwFlags;
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pCaps || s_pads[dwPort].handle < 0)
        return ERROR_DEVICE_NOT_CONNECTED;
    memset(pCaps, 0, sizeof *pCaps);
    pCaps->Type = 1;    /* XINPUT_DEVTYPE_GAMEPAD */
    return ERROR_SUCCESS;
}

void xbox_InputSetBlocked(int on)
{
    if (atomic_exchange(&s_blocked, on) != on)
        fprintf(stderr, "[PAD] guest blocked=%d\n", on);
}

/* Every host pad's buttons in XInput bits, for a host-side menu. */
unsigned xbox_InputHostButtons(void)
{
    PadData d;
    unsigned w = 0, p;

    /* Only the guest is blocked. The settings menu must see its exit keys. */
    static uint32_t last, prev, changes;
    for (p = 0; p < XBOX_MAX_CONTROLLERS; p++) {
        uint32_t b;
        if (!read_pad(p, &d))
            continue;
        b = d.buttons;
        if (!p && prev != b) { prev = b; ++changes; }
        if (b & PAD_UP)       w |= XBOX_GAMEPAD_DPAD_UP;
        if (b & PAD_DOWN)     w |= XBOX_GAMEPAD_DPAD_DOWN;
        if (b & PAD_LEFT)     w |= XBOX_GAMEPAD_DPAD_LEFT;
        if (b & PAD_RIGHT)    w |= XBOX_GAMEPAD_DPAD_RIGHT;
        if (b & PAD_OPTIONS)  w |= XBOX_GAMEPAD_START;
        if (b & PAD_TOUCHPAD) w |= XBOX_GAMEPAD_BACK;
        if (b & PAD_CROSS)    w |= XBOX_GAMEPAD_A;
        if (b & PAD_SQUARE)   w |= XBOX_GAMEPAD_B | XBOX_GAMEPAD_X;
        if (b & PAD_CIRCLE)   w |= XBOX_GAMEPAD_LEFT_SHOULDER | XBOX_GAMEPAD_RIGHT_SHOULDER;
        if (b & PAD_TRIANGLE) w |= XBOX_GAMEPAD_Y;
    }
    uint32_t now = xbox_TickCountMs();
    if (now-last >= 5000) {
        last = now;
        fprintf(stderr, "[PAD] t=%u P1 guest_reads=%u button_changes=%u host_changes=%u blocked=%d errors=%u\n",
                now, atomic_exchange(&game_reads,0), atomic_exchange(&game_changes,0),
                changes, atomic_load(&s_blocked), atomic_load(&s_pads[0].failures));
        changes = 0;
    }
    return w;
}

/* The POSIX SDL presenter owns event pumping; on the PS5 there is none. */
void xbox_InputSetMainPump(int on) { (void)on; }
int  xbox_InputAnyOpen(void)
{
    unsigned p;
    for (p = 0; p < XBOX_MAX_CONTROLLERS; p++)
        if (s_pads[p].handle >= 0)
            return 1;
    return 0;
}
