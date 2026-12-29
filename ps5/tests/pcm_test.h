static void test_pcm(void)
{
    pad_user=42;
    for (unsigned i=0;i<TABLE;i++) wave[i]=sinf(6.283185307f*i/TABLE);
    for (int i=1;i<=3;i++) {
        fail=i;
        if (i<3) assert(!open_pcm());
        else { assert(open_pcm() && mock_mode==1); assert(!send_pcm()); }
        assert(port<0 && !restore_mode() && mock_mode==2);
    }
    assert(closed==2);
    fail=0;
    assert(open_pcm());
    for (unsigned n=0;n<31;n++) assert(send_pcm());
    assert(!send_pcm() && port<0);
    assert(open_pcm());
    for (unsigned n=0;n<423;n++) {
        unsigned p=probe(n);
        if (n%141<45) assert(p>0); else assert(!p);
        for (int i=0;i<GRAIN;i++) {
            if (n<141) assert(!samples[i][1]);
            else if (n<282) assert(!samples[i][0]);
            else assert(samples[i][0]==samples[i][1]);
        }
    }
    Feedback ground={.mode=GROUND,.speed=1};
    for(int i=0;i<500;i++) assert(!gameplay(ground));
    ground.landing=.2f;
    unsigned soft=gameplay(ground);
    ground.landing=1;
    assert(soft>0 && gameplay(ground)>soft);
    assert(!gameplay((Feedback){.mode=AIR,.boost=1,.landing=1}));
    assert(!gameplay((Feedback){.mode=IDLE}));
    ground.landing=0;
    ground.boost=1;
    for(int i=0;i<500;i++) {
        unsigned p=gameplay(ground);
        if(i>13) assert(!p);
    }
    ground.boost=0;
    ground.turn=.8f;
    assert(gameplay(ground)>0);
    assert(!gameplay((Feedback){.mode=AIR}));
    assert(gameplay((Feedback){.mode=RAIL,.speed=1}));
    assert(!gameplay((Feedback){.mode=IDLE}));
    assert(gameplay((Feedback){.mode=FALL,.crash=.85f}));
    gain=0;
    assert(!gameplay(ground));
    gain=70;
    close_pcm();
    assert(!restore_mode());
    puts("PASS mock PCM channels, gaps, landing scale, air, idle, boost, turn, grind, fall, mute, API failures");
}
