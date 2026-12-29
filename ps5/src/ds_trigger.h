/* PS5 ABI: ProsperoLight src/ps5_dualsense.cpp and SharpProspero
 * Interop/Pad/Pad.cs. Only Off and Feedback; never modify input. */
extern int32_t scePadSetTriggerEffect(int32_t,const void *);
extern int32_t scePadGetControllerInformation(int32_t,void *);
typedef struct {
    uint8_t prefix[11],generation,connected,rest[15];
    uint8_t spare[100];
} PadInfo;
typedef struct { uint32_t mode; uint8_t reserved[4],data[48]; } TriggerCommand;
typedef struct { uint8_t mask,reserved[7]; TriggerCommand side[2]; } TriggerParam;
_Static_assert(sizeof(TriggerParam)==120,"PS5 trigger layout");
static int trigger_gain=50;
typedef struct { unsigned level,wait,failures; } TriggerState;

static int apply_triggers(unsigned level)
{
    TriggerParam p={.mask=3};
    if (level) {
        p.side[0].mode=1;
        p.side[0].data[0]=5;
        p.side[0].data[1]=(uint8_t)level;
        p.side[1]=p.side[0];
    }
    int rc=scePadSetTriggerEffect(handle,&p);
    if (trace || rc) fprintf(stderr,"[DS] triggers=%u rc=%x\n",level,(unsigned)rc);
    return rc;
}
static void release_triggers(TriggerState *s)
{
    if (s->level && !apply_triggers(0)) s->level=0;
}
static void update_triggers(TriggerState *s,Feedback f)
{
    unsigned level=0;
    if (enabled && gain && trigger_gain && (f.mode==GROUND || f.mode==RAIL) &&
        f.speed>(s->level?.19f:.27f)) {
        unsigned max=1+(trigger_gain-1)/34;
        level=(f.mode==RAIL || f.boost>.05f)?max:1;
    }
    if (s->wait) s->wait--;
    if (s->failures) {
        if (s->level && !s->wait && s->failures<4) {
            release_triggers(s);
            s->wait=40;
            s->failures++;
        }
        return;
    }
    if (level==s->level || (level && s->wait)) return;
    if (apply_triggers(level)) {
        s->failures=1;
        release_triggers(s);
        return;
    }
    s->level=level;
    s->wait=port>=0?30:16;
}
