#include <assert.h>
#include <stdint.h>
#include <unistd.h>
static int mock_sleep(unsigned);
#define usleep mock_sleep
#define DS_TEST
static union { uint32_t u; float f; } ram[0x40000/4];
#define MEM32(x) ram[((x)&0x3ffff)/4].u
#define MEMF(x) ram[((x)&0x3ffff)/4].f
#define MEM8(x) MEM32(x)
#define VA(x) x
#include "dualsense_ps5.c"
volatile int g_ssx3_event_result;
uint32_t ssx3_RiderObj(int i){return i==0?0x10000:i==1?0x18000:0;}
int ssx3_InGameNow(void){return 1;}
int ssx3_InGameMenuUp(void){return 0;}
int scePadSetVibration(int32_t h,const void *v){return 0;}
static int mock_mode,fail,closed;
int scePadSetVibrationMode(int32_t h,int32_t mode){mock_mode=mode;return fail==2 && mode==1?-1:0;}
int xa2_is_active(void){return 1;}
int32_t sceAudioOutOpen(int32_t u,int32_t t,int32_t i,uint32_t n,uint32_t r,uint32_t param){
    assert(u==42 && t==10 && !i && n==256 && r==48000 && param==1);
    return fail==1?-1:100;
}
int32_t sceAudioOutClose(int32_t h){assert(h==100);closed++;return 0;}
int32_t sceAudioOutOutput(int32_t h,const void *data){assert(h==100 && data==samples);return fail==3?-1:0;}
#include "pcm_test.h"
int scePadSetLightBar(int32_t h,const void *v){return 0;}
static unsigned loops;
int32_t scePadGetControllerInformation(int32_t h,void *p){
    PadInfo *info=p;
    info->generation=loops>=50;
    info->connected=loops<25 || loops>=50;
    return 0;
}
static unsigned calls,level;
int32_t scePadSetTriggerEffect(int32_t h,const void *p){
    const uint8_t *b=p;
    calls++;
    assert(b[0]==3 && !memcmp(b+8,b+64,56));
    level=b[17];
    assert(level<=3 && b[8]==!!level && b[16]==(level?5:0));
    return fail==4?-1:0;
}
static int mock_sleep(unsigned delay){
    assert(delay==10000 && ++loops<=100);
    if (loops==10 || loops==65) assert(level);
    if (loops==26 || loops==49 || loops==51 || loops==90) assert(!level);
    if (loops<75) ssx3_DsTick();
    if (loops==100) running=0;
    return 0;
}
int main(void){
    test_pcm();
    TriggerState t={0};
    Feedback fast={.mode=GROUND,.speed=.8f};
    for(int i=0;i<60;i++) update_triggers(&t,fast);
    assert(calls==1 && level==1);
    fast.boost=1;
    update_triggers(&t,fast);
    assert(level==2);
    update_triggers(&t,(Feedback){.mode=AIR});
    assert(!level);
    for(int i=0;i<30;i++) update_triggers(&t,fast);
    assert(level==2);
    update_triggers(&t,(Feedback){.mode=IDLE});
    assert(!level);
    fail=4;
    for(int i=0;i<60;i++) update_triggers(&t,fast);
    assert(t.failures && !t.level && calls==6);
    fail=0;
    puts("PASS triggers: ABI, bounded changes, boost, air, pause, API failure");
    MEM32(0x10000)=0x00282B08; MEM32(0x10844)=1;
    MEMF(0x104d0)=-1; MEM32(0x1074c)=0x20000;
    MEM32(0x10760)=0x30000; MEM32(0x301a4)=0x10000;
    MEMF(0x10250)=3500; MEMF(0x10368)=1;
    Sample s=capture();
    assert(s.light==BOOST && advance(s).speed==1);
    MEM32(0x1883c)=1;
    MEMF(0x18184)=60;
    MEM32(0x100bc)=100;
    assert(!advance(capture()).bump);
    MEM32(0x100bc)=MEM32(0x1809c)=104;
    Feedback bump=advance(capture());
    assert(bump.bump>0 && bump.side==1 && gameplay(bump)>0);
    assert(synth.voice.l>synth.voice.r && mix(&(Envelope){0},bump).low);
    assert(!advance(capture()).bump);
    MEM32(0x100bc)=MEM32(0x1809c)=108;
    assert(!advance(capture()).bump);
    for(int i=0;i<12;i++) advance(capture());
    MEM32(0x100bc)=MEM32(0x1809c)=124;
    MEMF(0x18184)=-60;
    MEMF(0x10254)=900;
    Feedback hard=advance(capture());
    assert(hard.bump>bump.bump && hard.side==-1);
    assert(gameplay(hard)>0 && synth.voice.r>synth.voice.l);
    MEM32(0x30120)++;
    Feedback scored=advance(capture());
    assert(scored.knockdown && scored.bump==1 && gameplay(scored) && synth.voice.step==72);
    assert(!advance(capture()).bump);
    MEM32(0x30120)=0;
    MEMF(0x10254)=0;
    assert(!gameplay((Feedback){.mode=AIR}));
    advance((Sample){.mode=IDLE});
    MEM32(0x100bc)=MEM32(0x1809c)=128;
    assert(!advance(capture()).bump);
    puts("PASS PAL reciprocal contact, cooldown, strength, stereo, fallback, resume");
    MEMF(0x10450)=1;
    assert(!advance(capture()).bump);
    MEMF(0x10440)=-1;
    MEMF(0x10450)=1.8f;
    Feedback wall=advance(capture());
    assert(wall.world && wall.bump && gameplay(wall) && synth.voice.step==68);
    assert(!advance(capture()).bump);
    assert(!gameplay((Feedback){.mode=IDLE}));
    puts("PASS obstacle normal, rejection of vertical contact and stale history");
    assert(depth(4)==CLASS3 && depth(7)==depth(18) && depth(13)==POWDER && !depth(~0u));
    for(int i=0;i<4;i++) advance(capture());
    MEM32(0x10498)=3;
    for(int i=0;i<2;i++) assert(!advance(capture()).transition);
    Feedback deep=advance(capture());
    deep.boost=0;
    assert(deep.transition && deep.surface==DEEP && gameplay(deep) && synth.voice.step==65);
    assert(!gameplay((Feedback){.mode=AIR}));
    MEM32(0x10498)=0;
    for(int i=0;i<4;i++) assert(!advance(capture()).transition);
    puts("PASS PAL snow depth, debounce, quiet interval");
    MEM32(0x373560)=0x18000;
    MEM32(0x373564)=0x19000;
    MEM32(0x192f0)=0x1a000;
    MEM32(0x192f4)=0x19000; /* cyclic input must terminate */
    MEMF(0x190b0)=1;
    MEMF(0x19060)=8000;
    assert(!capture().avalanche);
    MEMF(0x19060)=3750;
    assert(capture().avalanche==.5f);
    MEMF(0x19060)=0;
    Feedback ava=advance(capture());
    ava.boost=0;
    assert(ava.avalanche>.69f && gameplay(ava) && synth.voice.step==53);
    assert(!gameplay((Feedback){.mode=AIR}));
    MEM32(0x373560)=0;
    assert(!capture().avalanche);
    puts("PASS avalanche distance, activity, bounded traversal, air mute");
    s.mode=AIR; s.z=-1200;
    Envelope env={0};
    for (int i=0;i<500;i++) {
        Motors a=mix(&env,advance(capture()));
        if (i>=5) assert(!a.low && !a.high);
    }
    fire(&env,10,1,1);
    assert(ssx3_DsGameRumble(128,255));
    Motors v=mix(&env,advance(s));
    assert(!v.low && !v.high);
    assert(advance(capture()).landing==0);
    for(int i=0;i<10;i++) advance(s);
    float soft=advance(capture()).landing;
    s.z=-3900; for(int i=0;i<10;i++) advance(s);
    assert(soft>0 && soft<1 && advance(capture()).landing==1);
    Feedback hit={.mode=GROUND,.landing=1};
    assert(mix(&env,hit).low>120);
    hit.landing=0;
    for(int i=0;i<12;i++) v=mix(&env,hit);
    assert(!v.low && !v.high);
    s.mode=RAIL;
    int active=0;
    for(int i=0;i<320;i++) active+=mix(&env,advance(s)).high!=0;
    assert(active==40);
    assert(advance(capture()).rail_exit>0);
    s.mode=FALL; s.wipes++;
    assert(advance(s).crash>0 && advance(s).crash==0);
    assert(!mix(&env,(Feedback){.mode=IDLE}).low);
    running=1;
    pcm=0;
    output(NULL);
    assert(loops==100 && !level);
    puts("PASS worker disconnect, reconnect, stale input release, shutdown");
    MEMF(0x10250)=NAN; assert(capture().mode==IDLE);
    running=1;
    rd=wr=0;
    for(int i=0;i<17;i++) ssx3_DsTick();
    assert(overflow && wr==16);
    assert(ssx3_DsGameRumble(0,0));
    puts("PASS v3 held boost, short hop rejection, pulse expiry, rail duty, P1 capture, boost, speed, air mute, landing scale, rail, exit, wipeout, pause, NaN, queue, rumble stop");
}
