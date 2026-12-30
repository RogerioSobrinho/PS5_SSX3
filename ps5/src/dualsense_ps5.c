/* P1: game update -> bounded SPSC queue -> output worker. No guest pointers
 * are dereferenced by the worker. Compatible rumble is one consumer. */
#include <stdint.h>
#include <stdatomic.h>
#include <math.h>
#include <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef DS_TEST
#include "recomp/gen/recomp_types.h"
#endif
extern int scePadSetVibration(int32_t,const void *);
extern int scePadSetVibrationMode(int32_t,int32_t);
extern int scePadSetLightBar(int32_t,const void *);
extern uint32_t ssx3_RiderObj(int);
extern int ssx3_InGameNow(void);
extern int ssx3_InGameMenuUp(void);
extern volatile int g_ssx3_event_result;

enum { GROUND, AIR, FALL, RESET, RAIL, IDLE };
enum { ICE, BLUE, READY, BOOST, SUPER, GOLD };
enum { UNKNOWN, PACKED, LOOSE, POWDER, DEEP, CLASS3, CLASS7, CLASS5, CLASS4, CLASS8 };
/* PAL 13C03C jump table, named depth controls in E52A0. Other
 * surfaces grouped by board sound class (10FC60, table 10FCD0). */
static unsigned depth(unsigned id)
{
    static const uint8_t ids[]={PACKED,LOOSE,POWDER,DEEP,CLASS3,PACKED,PACKED,
        CLASS7,CLASS7,CLASS5,CLASS4,CLASS8,PACKED,POWDER,0,0,0,0,CLASS7};
    return id<sizeof ids ? ids[id] : UNKNOWN;
}
typedef struct {
    unsigned rider, mode, wipes, light, downs;
    float x,y,z,boost;
    float side;
    int paired;
    float history,nx,ny;
    unsigned surface;
    float avalanche;
} Sample;
typedef struct {
    unsigned mode, light;
    float speed, turn, boost, landing, crash, rail_exit;
    float bump,side;
    int world,knockdown;
    unsigned surface,transition;
    float avalanche;
} Feedback;
typedef struct { uint8_t low,high; } Motors;
static Sample queue[16];
static atomic_uint rd,wr,running,offline,overflow,won;
static pthread_t worker;
static atomic_int handle;
static int trace;
static atomic_int rebound;
void ssx3_DsRebind(int32_t pad)
{
    atomic_store(&handle,pad);
    atomic_store(&rebound,1);
}
static int enabled=1, gain=70, terrain=65, impacts=100, lights=1, collisions=100;
static int environment=70,snow=1;
static float sat(float x) { return x<0 ? 0 : x>1 ? 1 : x; }
static int valid(uint32_t p, unsigned len)
{
    return !(p&3) && ((p>=0x10000 && p<=0x4000000-len) ||
                       (p>=0x80000000 && p<=0x84000000-len));
}

/* PAL 139D70: active slots, linked nodes, world position +60 and
 * intensity +B0. Bound traversal and use only the closest 75 m. */
static float nearby(unsigned b)
{
    float best=0;
    unsigned budget=32;
    for (unsigned a=0x00373560u;a<0x00373720u && budget;a+=28) {
        if (!MEM32(a)) continue;
        for (unsigned p=MEM32(a+4);budget && valid(p,0x300);p=MEM32(p+0x2f4)) {
            budget--;
            if (!valid(MEM32(p+0x2f0),0x120)) continue;
            float strength=MEMF(p+0xb0);
            if (!(strength>0 && strength<=1)) continue;
            float x=MEMF(p+0x60)-MEMF(b+0x180);
            float y=MEMF(p+0x64)-MEMF(b+0x184);
            float z=MEMF(p+0x68)-MEMF(b+0x188);
            float d=x*x+y*y+z*z;
            if (d<7500.f*7500.f) best=fmaxf(best,strength*(1-sqrtf(d)/7500.f));
        }
    }
    return best;
}

/* sub_000217C0 returns motion. sub_0003F560 checks 4 for the rail
 * path to sub_00035370. sub_00034D70 increments the wipeout total. */
static Sample capture(void)
{
    Sample idle={.mode=IDLE};
    if (!ssx3_InGameNow() || ssx3_InGameMenuUp() || MEM8(VA(0x003680DC)))
        return idle;
    uint32_t b=ssx3_RiderObj(0);
    if (!valid(b,0x848) || MEM32(b)!=VA(0x00282B08) || !MEM8(b+0x844)
        || !(MEMF(b+0x4d0)<0)) return idle;
    uint32_t phys=MEM32(b+0x74c), trick=MEM32(b+0x760);
    if (!valid(phys,0xe64) || !valid(trick,0x1a8) || MEM32(trick+0x1a4)!=b)
        return idle;
    unsigned mode=MEM32(phys+0xe60);
    if (mode==RESET || mode>RAIL) return idle;
    Sample s={.rider=b,.mode=mode,.wipes=MEM32(trick+0x11c),.light=BLUE,
              .x=MEMF(b+0x250),.y=MEMF(b+0x254),.z=MEMF(b+0x258),.boost=MEMF(b+0x368)};
    if (!(fabsf(s.x)<30000 && fabsf(s.y)<30000 && fabsf(s.z)<30000)) return idle;
    if (!(s.boost>=0 && s.boost<=1)) s.boost=0;
    /* PAL 29F80 writes the obstacle normal and adds 1-max(dot,0).
     * 221D0 decays these each tick. Rider pairs use a separate path. */
    s.history=MEMF(b+0x450);
    s.nx=MEMF(b+0x440);
    s.ny=MEMF(b+0x444);
    s.surface=depth(MEM32(b+0x498));
    s.downs=MEM32(trick+0x120); /* 2F293 -> 33D80, attacker only */
    if (mode==GROUND && environment && enabled && gain && terrain) s.avalanche=nearby(b);
    /* PAL 2BD30: +10 is the query tick. +0C is written on BOTH
     * records at 2C030/2C038 after the two calls to 2A770. */
    static unsigned last[6];
    for (unsigned i=1;i<6;i++) {
        unsigned stamp=MEM32(b+0x9c+32*i);
        unsigned old=last[i];
        last[i]=stamp;
        if (!stamp || stamp==old || MEM32(b+0x83c)!=0) continue;
        unsigned other=ssx3_RiderObj(i);
        if (!valid(other,0x840) || MEM32(other+0x83c)!=i ||
            MEM32(other+0x9c)!=stamp) continue;
        s.paired=1;
        float dx=MEMF(other+0x180)-MEMF(b+0x180);
        float dy=MEMF(other+0x184)-MEMF(b+0x184);
        float cross=s.x*dy-s.y*dx;
        if (fabsf(cross)<1e9f) s.side=cross>10000?1:cross< -10000?-1:0;
    }
    float meter=MEMF(b+0x364);
    if (MEM32(b+0x360)==10) s.light=SUPER;
    else if (s.boost>0) s.light=BOOST;
    else if (meter>.01f && meter<=1) s.light=READY;
    return s;
}
void ssx3_DsWin(void) { atomic_store(&won,1); }
void ssx3_DsTick(void)
{
    if (!atomic_load(&running)) return;
    unsigned w=atomic_load(&wr);
    if (w-atomic_load(&rd)>=16) { atomic_store(&overflow,1); return; }
    Sample s=capture();
    if (!g_ssx3_event_result) atomic_store(&won,0);
    if (atomic_load(&won)) s=(Sample){.mode=IDLE,.light=GOLD};
    queue[w%16]=s;
    atomic_store(&wr,w+1);
}
void ssx3_DsConnected(int ok)
{
    atomic_store(&offline,!ok);
}
int ssx3_DsGameRumble(uint8_t low,uint8_t high)
{
    /* P1 uses guest motion exclusively. A held Xbox motor command can
     * otherwise mask the landing or vibrate throughout a jump. Fail silent. */
    (void)low;
    (void)high;
    return 1;
}

/* Output-independent motion and impulses. Keep signed turn for stereo PCM. */
static Feedback advance(Sample s)
{
    static Sample prev;
    static float turn;
    static unsigned in_air;
    static unsigned quiet;
    static unsigned stable,run,rest;
    Feedback f={.mode=s.mode,.light=s.light};
    f.avalanche=s.avalanche*environment*.01f;
    int same=s.rider && s.rider==prev.rider && s.wipes>=prev.wipes;
    if (!same) in_air=quiet=0;
    if (quiet) quiet--;
    if (rest) rest--;
    if (!same || s.mode!=GROUND || !s.surface) stable=run=0;
    if (s.mode==GROUND && s.surface) {
        run=s.surface==prev.surface ? run+1 : 1;
        if (run>=3 && stable!=s.surface) {
            if (stable && !rest && s.x*s.x+s.y*s.y>2250000) {
                f.transition=1;
                rest=42;
            }
            stable=s.surface;
        }
        f.surface=stable;
    }
    if (!same || s.mode!=GROUND || prev.mode!=GROUND) turn=0;
    if (s.mode==GROUND || s.mode==RAIL) {
        float xy=s.x*s.x+s.y*s.y;
        f.speed=sat((sqrtf(xy+s.z*s.z)-800)/2700);
        if (s.mode==GROUND) {
            f.boost=s.boost;
            if (same && prev.mode==GROUND && xy>90000) {
                float d=atan2f(prev.x*s.y-prev.y*s.x,prev.x*s.x+prev.y*s.y);
                turn+=.105f*(fminf(1,fmaxf(-1,d*20))-turn);
                f.turn=turn;
            }
            int scored=same && s.downs>prev.downs && s.downs-prev.downs==1;
            if (same && prev.mode==GROUND && (scored || s.paired ||
                (s.history>prev.history+.015f && s.history<32 &&
                 s.nx*s.nx+s.ny*s.ny>.16f && s.nx*s.nx+s.ny*s.ny<1.1f &&
                 -(prev.x*s.nx+prev.y*s.ny)>180))) {
                if (!quiet || scored) {
                    float dx=s.x-prev.x,dy=s.y-prev.y;
                    f.bump=.38f+.62f*sat(sqrtf(dx*dx+dy*dy)/850);
                    f.side=s.side;
                    if (scored) {
                        f.bump=1;
                        f.knockdown=1;
                    } else if (!s.paired) {
                        f.world=1;
                        f.side=fminf(1,fmaxf(-1,(prev.y*s.nx-prev.x*s.ny)/1200));
                    }
                }
                quiet=12; /* extend while rubbing, 200 ms of separation */
            }
            if (same && prev.mode==AIR && in_air>=5)
                f.landing=.12f+.88f*sat((-prev.z-900)/3000);
            if (same && prev.mode==RAIL) f.rail_exit=.18f;
        }
    }
    if (same && s.mode!=AIR && s.wipes>prev.wipes) {
        f.crash=.85f;
        f.bump=0;
        f.landing=0;
    }
    in_air=s.mode==AIR ? in_air+1 : 0;
    prev=s;
    return f;
}
/* Compatible rumble has no independent waveform control. Keep real
 * silent intervals; never synthesize a steady motor floor from speed. */
typedef struct {
    unsigned left, duration, rail_tick, cooldown,ambient,priority;
    float low,high;
    int boosting;
} Envelope;
static void fire(Envelope *e,unsigned ticks,float low,float high)
{
    e->duration=e->left=ticks;
    e->low=low;
    e->high=high;
}
static Motors mix(Envelope *e,Feedback f)
{
    if (!enabled || !gain || f.mode==AIR || f.mode==IDLE) {
        *e=(Envelope){0};
        return (Motors){0};
    }
    float k=impacts*.01f, t=terrain*.01f;
    if (e->cooldown) e->cooldown--;
    if (e->ambient) e->ambient--;
    if (e->priority) e->priority--;
    if (f.mode!=RAIL) e->rail_tick=0;
    if (f.crash>0) fire(e,10,k*.85f,k*.25f);
    else if (f.landing>0) fire(e,4+(unsigned)(5*f.landing),
                               k*(.10f+.83f*f.landing),k*.25f*f.landing);
    else if (f.bump && collisions && k && !e->priority) {
        float a=k*collisions*.01f*f.bump;
        fire(e,f.knockdown?9:4+(unsigned)(4*f.bump),a*.74f,a*.52f);
    }
    else if (!e->left && f.rail_exit>0) fire(e,3,k*.14f,k*.24f);
    else if (f.mode==RAIL && e->rail_tick++%32==0 && !e->left)
        fire(e,4,0,t*(.36f+.18f*f.speed));
    else if (!e->left && !e->cooldown && f.boost>.05f && !e->boosting) {
        fire(e,5,t*.32f*f.boost,t*.23f*f.boost);
        e->cooldown=65;
    } else if (!e->left && f.mode==GROUND && f.avalanche>.08f && !e->ambient) {
        fire(e,7,t*.46f*f.avalanche,0);
        e->ambient=55-(unsigned)(25*f.avalanche);
    } else if (snow && !e->left && f.transition && f.mode==GROUND) {
        fire(e,3,t*(f.surface<=DEEP?.15f:.08f),t*(f.surface<=DEEP?.1f:.24f));
    }
    if (f.crash || f.landing) e->priority=e->duration;
    e->boosting=f.boost>.05f;
    if (!e->left) return (Motors){0};
    float scale=gain*2.55f*e->left/e->duration;
    e->left--;
    return (Motors){scale*sat(e->low)+.5f,scale*sat(e->high)+.5f};
}
#include "ds_pcm.h"
#include "ds_trigger.h"
static void *output(void *arg)
{
    static const uint8_t rgb[][4]={{32,176,255,0},{20,66,132,0},{126,55,5,0},
                                   {255,83,4,0},{130,30,194,0},{230,158,22,0}};
    (void)arg;
    Feedback f={.mode=IDLE};
    unsigned age=0,tick=0,errors=0,light=99,previous=99;
    int disconnected=0,attempted=0,need_restore=0;
    unsigned ready=0,test=0,peak=0;
    for (unsigned i=0;i<TABLE;i++) wave[i]=sinf(6.283185307f*i/TABLE);
    Envelope env={0};
    TriggerState triggers={0};
    int detached=0,generation=-1;
    unsigned info_wait=0;
    Motors last={255,255}; /* explicitly silence at start */
    while (atomic_load(&running)) {
        unsigned r=atomic_load(&rd), end=atomic_load(&wr);
        int changed=0;
        if (!info_wait) {
            PadInfo info={0};
            if (!scePadGetControllerInformation(handle,&info)) {
                detached=!info.connected;
                changed=generation>=0 && info.generation!=generation;
                generation=info.generation;
            } else detached=0;
            info_wait=port>=0?47:25;
        }
        info_wait--;
        changed |= atomic_exchange(&rebound,0);
        int lost=atomic_load(&offline)||detached;
        if (lost || changed || disconnected!=lost || atomic_exchange(&overflow,0)) {
            r=end;
            age=10;
            light=99;
            last=(Motors){255,255};
            if (changed || lost!=disconnected) {
                release_triggers(&triggers);
                triggers=(TriggerState){0};
                close_pcm();
                attempted=ready=0;
                test=0;
                need_restore=1;
            }
            synth=(Synth){0};
            disconnected=lost;
        }
        if (r==end && age<10) age++;
        if (age>=10 && r==end) {
            f=advance((Sample){.mode=IDLE});
            env=(Envelope){0};
        }
        while (r!=end) {
            age=0;
            Sample s=queue[r++%16];
            Feedback pending=f;
            f=advance(s);
            if (trace && !pending.avalanche && f.avalanche)
                fprintf(stderr,"[DS] avalanche=%.2f\n",f.avalanche);
            if (f.mode==AIR || f.mode==IDLE) {
                env=(Envelope){0};
                if (!test || f.mode==AIR) synth=(Synth){0};
            } else {
                if (pending.crash) f.crash=pending.crash;
                if (pending.landing>f.landing) f.landing=pending.landing;
                if (pending.bump>f.bump && f.mode==GROUND) {
                    f.bump=pending.bump;
                    f.side=pending.side;
                    f.world=pending.world;
                    f.knockdown=pending.knockdown;
                }
            }
            if (trace && (f.crash || f.landing || f.rail_exit))
                fprintf(stderr,"[DS] landing=%.2f wipeout=%.2f rail_exit=%.2f\n",
                        f.landing,f.crash,f.rail_exit);
        }
        atomic_store(&rd,r);
        if (lost) { usleep(10000); continue; }
        update_triggers(&triggers,f);
        if (need_restore) {
            if (restore_mode()) { usleep(100000); continue; }
            need_restore=0;
        }
        if (!attempted && pcm && enabled && gain && xa2_is_active() && ++ready>=250) {
            attempted=1;
            if (open_pcm()) {
                env=(Envelope){0};
                if (selftest && f.mode==IDLE) {
                    test=1;
                    selftest=0;
                    fprintf(stderr,"[DSPCM] test L R LR\n");
                }
            } else {
                fprintf(stderr,"[DSPCM] open failed; fallback v3\n");
                need_restore=1;
                continue;
            }
        }
        if (test && f.mode!=IDLE) { test=0; synth=(Synth){0}; }
        Motors v={0};
        if (port>=0) {
            peak=test ? probe(test-1) : gameplay(f);
            if (test && ++test>423) {
                test=0;
                fprintf(stderr,"[DSPCM] test complete\n");
            }
        } else v=mix(&env,f);
        if (trace && f.bump) fprintf(stderr,"[DS] %s=%.2f side=%.1f\n",
                                     f.knockdown?"knockdown":f.world?"obstacle":"rider",f.bump,f.side);
        if (trace && f.transition) fprintf(stderr,"[DS] surface=%u\n",f.surface);
        f.landing=f.crash=f.rail_exit=f.bump=0;
        f.transition=0;
        if (port<0 && (last.low!=v.low || last.high!=v.high || (tick%50==0 && (v.low||v.high)))) {
            int rc=scePadSetVibration(handle,&v);
            if (!rc) last=v;
            else if (++errors<=3) fprintf(stderr,"[DS] rumble error %x\n",(unsigned)rc);
        }
        if (lights && !lost && light!=f.light && tick%5==0) {
            int rc=scePadSetLightBar(handle,rgb[f.light]);
            if (!rc) light=f.light;
            else if (++errors<=3) fprintf(stderr,"[DS] LED error %x\n",(unsigned)rc);
        }
        if (trace && (tick%200==0 || previous!=f.mode))
            fprintf(stderr,"[DS] motion=%u speed=%.2f turn=%.2f boost=%.2f LED=%u motors=%u/%u pcm=%d peak=%u\n",
                    f.mode,f.speed,f.turn,f.boost,light,v.low,v.high,port>=0,peak);
        previous=f.mode;
        tick++;
        if (port<0) usleep(10000);
        else if (!send_pcm()) {
            fprintf(stderr,"[DSPCM] fallback v3\n");
            need_restore=1;
            test=peak=0;
            last=(Motors){255,255};
        }
    }
    release_triggers(&triggers);
    close_pcm();
    restore_mode();
    if (lights) scePadSetLightBar(handle,rgb[ICE]);
    return NULL;
}
static void shutdown_ds(void)
{
    if (atomic_exchange(&running,0)) pthread_join(worker,NULL);
}
void ssx3_DsInit(int32_t pad,int32_t user)
{
    if (pad<0 || atomic_load(&running)) return;
    FILE *fp=fopen("/data/SSX3/dualsense.ini","r");
    if (fp) {
        char line[96],key[32];
        int value;
        while (fgets(line,sizeof line,fp)) {
            if (sscanf(line,"%31[a-z]=%4d",key,&value)!=2 || value<0 || value>100) continue;
            if (!strcmp(key,"enabled")) enabled=!!value;
            if (!strcmp(key,"gain")) gain=value;
            if (!strcmp(key,"terrain")) terrain=value;
            if (!strcmp(key,"impacts")) impacts=value;
            if (!strcmp(key,"collisions")) collisions=value;
            if (!strcmp(key,"environment")) environment=value;
            if (!strcmp(key,"triggers")) trigger_gain=value;
            if (!strcmp(key,"lights")) lights=!!value;
            if (!strcmp(key,"pcm")) pcm=!!value;
            if (!strcmp(key,"selftest")) selftest=!!value;
            if (!strcmp(key,"snow")) snow=!!value;
        }
        fclose(fp);
    }
    const char *e=getenv("RECOMP_RUMBLE");
    if (e && *e=='0') enabled=0;
    e=getenv("RECOMP_DS_TRACE");
    trace=e && *e=='1';
    if ((!enabled || !gain) && !lights) return;
    handle=pad;
    pad_user=user;
    atomic_store(&running,1);
    if (pthread_create(&worker,NULL,output,NULL)!=0) {
        atomic_store(&running,0);
        fprintf(stderr,"[DS] thread unavailable, P1 muted\n");
        return;
    }
    atexit(shutdown_ds);
    fprintf(stderr,"[DS] v5 P1 enabled=%d gain=%d terrain=%d impacts=%d lights=%d\n",
            enabled,gain,terrain,impacts,lights);
}
