/* P1 worker only. PS5 port 10, mode 1, S16 stereo:
 * github.com/LedyBacer/ProsperoLight/blob/main/docs/DUALSENSE_WAVEFORM.md
 * Never initialize, close or write the APU's own main port. */
#include <time.h>
extern int xa2_is_active(void);
extern int32_t sceAudioOutOpen(int32_t,int32_t,int32_t,uint32_t,uint32_t,uint32_t);
extern int32_t sceAudioOutClose(int32_t);
extern int32_t sceAudioOutOutput(int32_t,const void *);
enum { GRAIN=256, RATE=48000, TABLE=1024 };
static int pcm=1, selftest=0, pad_user, port=-1;
static int16_t samples[GRAIN][2] __attribute__((aligned(256)));
static float wave[TABLE];
typedef struct {
    unsigned left,total,phase,step,accent,accent_step;
    float l,r,edge;
} Voice;
typedef struct {
    Voice voice;
    unsigned rail,curve,cooldown,ambient,priority;
    int boosting;
} Synth;
static Synth synth;
static void tone(Voice *v,unsigned ms,unsigned hz,unsigned overtone,float edge,float l,float r)
{
    *v=(Voice){ms*48,ms*48,0,hz,0,overtone,l,r,edge};
}
static unsigned render(Voice *v)
{
    unsigned peak=0;
    memset(samples,0,sizeof samples);
    for (unsigned i=0;i<GRAIN && v->left;i++,v->left--) {
        float attack=fminf(1,(v->total-v->left)/144.f);
        float amp=attack*((float)v->left/v->total)*gain*.01f;
        float a=wave[v->phase*TABLE/RATE], b=wave[v->accent*TABLE/RATE];
        float x=amp*(a*(1-v->edge)+b*v->edge);
        v->phase=(v->phase+v->step)%RATE;
        v->accent=(v->accent+v->accent_step)%RATE;
        for (unsigned c=0;c<2;c++) {
            int val=(int)(32767*fmaxf(-.65f,fminf(.65f,x*(c?v->r:v->l))));
            samples[i][c]=(int16_t)val;
            if ((unsigned)abs(val)>peak) peak=(unsigned)abs(val);
        }
    }
    return peak;
}
/* One voice, preempted by impacts; silence on the first airborne grain.
 * Periods are in 256-frame grains, independent of render cadence. */
static unsigned gameplay(Feedback f)
{
    Voice *v=&synth.voice;
    if (!enabled || !gain || f.mode==AIR || f.mode==IDLE) {
        synth=(Synth){0};
        return render(v);
    }
    float k=impacts*.01f, t=terrain*.01f;
    if (synth.cooldown) synth.cooldown--;
    if (synth.curve) synth.curve--;
    if (synth.ambient) synth.ambient--;
    if (synth.priority) synth.priority--;
    if (f.mode!=RAIL) synth.rail=0;
    if (f.crash>0) tone(v,108,62,143,.27f,.63f*k,.60f*k);
    else if (f.landing>0) {
        float a=(.13f+.50f*f.landing)*k;
        tone(v,42+(unsigned)(52*f.landing),76,157,.24f,a,a);
    } else if (f.bump && collisions && k && !synth.priority) {
        float a=.54f*k*collisions*.01f*f.bump;
        tone(v,f.knockdown?93:36+(unsigned)(44*f.bump),
             f.knockdown?72:f.world?68:89,f.world?135:193,.35f,
             a*(1+.36f*f.side),a*(1-.36f*f.side));
    } else if (f.rail_exit>0 && !synth.priority) tone(v,32,164,235,.33f,.17f*k,.17f*k);
    else if (f.mode==RAIL) {
        if (synth.rail++%48==0 && !v->left) {
            float a=(.22f+.11f*f.speed)*t;
            tone(v,54,161,223,.39f,a,a);
        }
    } else if (!v->left && f.boost>.05f && !synth.boosting && !synth.cooldown) {
        float a=t*.28f*f.boost;
        tone(v,68,92,124,.35f,a,a);
        synth.cooldown=122;
    } else if (!v->left && f.mode==GROUND && f.avalanche>.08f && !synth.ambient) {
        float a=t*.41f*f.avalanche;
        tone(v,98,53,79,.31f,a,a);
        synth.ambient=103-(unsigned)(47*f.avalanche);
    } else if (snow && !v->left && f.mode==GROUND && f.speed>.25f &&
               (f.transition || (fabsf(f.turn)>.32f && !synth.curve))) {
        static const struct { unsigned ms,hz,accent,gap; float level; } profile[]={
            {45,103,149,98,.14f},{38,133,191,92,.16f},{46,106,151,102,.14f},
            {56,83,124,116,.13f},{68,65,103,134,.12f},
            {36,177,216,108,.14f},{32,123,213,88,.17f},{41,96,187,94,.17f},
            {35,155,234,100,.16f},{31,184,241,110,.14f}
        };
        unsigned d=f.surface<=CLASS8?f.surface:0;
        float a=t*profile[d].level*f.speed;
        tone(v,profile[d].ms,profile[d].hz,profile[d].accent,.38f,
             a*(1+.6f*f.turn),a*(1-.6f*f.turn));
        synth.curve=profile[d].gap;
    }
    if (f.crash || f.landing) synth.priority=(v->total+GRAIN-1)/GRAIN;
    synth.boosting=f.boost>.05f;
    return render(v);
}
/* 3 x 240 ms separated by ~510 ms of silence; left, right, both. */
static unsigned probe(unsigned grain)
{
    unsigned side=grain/141;
    if (side<3 && grain%141==0)
        tone(&synth.voice,240,105,155,.15f,side==1?0:.24f,side==0?0:.24f);
    return render(&synth.voice);
}
static int restore_mode(void)
{
    int rc=scePadSetVibrationMode(handle,2);
    if (!rc) scePadSetVibration(handle,&(Motors){0});
    fprintf(stderr,"[DSPCM] mode=2 rc=%x\n",(unsigned)rc);
    return rc;
}
static void close_pcm(void)
{
    if (port>=0) {
        sceAudioOutClose(port);
        port=-1;
    }
    synth=(Synth){0};
}
static int open_pcm(void)
{
    scePadSetVibration(handle,&(Motors){0});
    port=sceAudioOutOpen(pad_user,10,0,GRAIN,RATE,1);
    int rc=port<0?port:scePadSetVibrationMode(handle,1);
    fprintf(stderr,"[DSPCM] port=%x mode=1 rc=%x\n",(unsigned)port,(unsigned)rc);
    if (rc) { close_pcm(); return 0; }
    return 1;
}
static int send_pcm(void)
{
    /* Allow driver preroll. A sink discarding output without blocking could
     * otherwise spin the worker and burn through the entire effect. */
    static struct timespec start;
    static unsigned grains;
    if (!grains) clock_gettime(CLOCK_MONOTONIC,&start);
    int rc=sceAudioOutOutput(port,samples);
    if (rc>=0) {
        if (++grains<32) return 1;
        grains=0;
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC,&now)) return 1;
        double elapsed=(now.tv_sec-start.tv_sec)*1000.+(now.tv_nsec-start.tv_nsec)/1e6;
        if (elapsed>=75.) return 1;
        fprintf(stderr,"[DSPCM] unpaced output: 32 grains in %.1f ms\n",elapsed);
    } else fprintf(stderr,"[DSPCM] output failed rc=%x\n",(unsigned)rc);
    grains=0;
    close_pcm();
    return 0;
}
