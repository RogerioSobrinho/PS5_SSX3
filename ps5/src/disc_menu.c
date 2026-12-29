/* First-run setup. Use the game's existing display and input on the main
 * thread before the guest and the presentation thread start. */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct VkrContext VkrContext;
extern VkrContext *ps5_setup_context(void);
extern int ps5_setup_extent(VkrContext *, uint32_t *, uint32_t *);
extern int vkr_ps5_present(VkrContext *, const uint8_t *, uint32_t, uint32_t);
extern uint32_t ps5_setup_buttons(void);
extern int disc_ready(const char *);
extern const char *disc_install(const char *, const char *, int (*)(int));

enum { UP=0x10, DOWN=0x40, TRIANGLE=0x1000, CIRCLE=0x2000, CROSS=0x4000 };
static VkrContext *context;
static uint32_t *pixels, width, height, previous;
static int scale, count, selected, last_percent;
static char paths[128][384];

/* Five columns per glyph, top pixel in bit zero. */
static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789./-_:()% ?";
static const uint8_t font[][5] = {
    {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
    {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
    {65,65,127,65,65},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
    {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
    {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
    {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},
    {3,4,120,4,3},{97,81,73,69,67},
    {62,81,73,69,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
    {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
    {54,73,73,73,54},{38,73,73,73,62},{0,96,96,0,0},{32,16,8,4,2},
    {8,8,8,8,8},{64,64,64,64,64},{0,54,54,0,0},{0,28,34,65,0},
    {0,65,34,28,0},{99,19,8,100,99},{0,0,0,0,0},{2,1,81,9,6}
};
static const uint32_t ice=0xff78e6ff, white=0xfff4faff, navy=0xff07172c;

static void rect(int x, int y, int w, int h, uint32_t color)
{
    for (int j=y*scale; j<(y+h)*scale && j<(int)height; j++)
        for (int i=x*scale; i<(x+w)*scale && i<(int)width; i++)
            pixels[j*width+i]=color;
}

static void text(int x, int y, int size, uint32_t color, const char *s)
{
    for (; *s && x+6*size<=612; s++, x+=6*size) {
        unsigned char c=*s;
        if (c>='a' && c<='z') c-='a'-'A';
        const char *g=strchr(alphabet,c);
        if (!g) g=strchr(alphabet,'?');
        for (int col=0; col<5; col++)
            for (int row=0; row<7; row++)
                if (font[g-alphabet][col] & (1<<row))
                    rect(x+col*size,y+row*size,size,size,color);
    }
}

static void header(void)
{
    rect(0,0,640,360,navy);
    rect(32,32,6,28,ice);
    text(50,32,4,white,"SSX 3");
    text(208,42,2,ice,"DISC SETUP / XBOX EUROPE");
}

static int present(void)
{
    return vkr_ps5_present(context,(const uint8_t *)pixels,width,height);
}

static uint32_t pressed(void)
{
    uint32_t now=ps5_setup_buttons(), changed=now & ~previous;
    previous=now;
    return changed;
}

static int progress(int percent)
{
    if (pressed() & CIRCLE) return 0;
    if (percent==last_percent) return 1;
    last_percent=percent;
    char line[64];
    snprintf(line,sizeof line,"COPYING AND CHECKING FILES   %d%%",percent);
    header();
    text(32,130,2,white,line);
    rect(32,173,576,12,0xff294360);
    rect(32,173,576*percent/100,12,ice);
    text(32,214,2,white,"KEEP THE DRIVE CONNECTED");
    text(32,310,2,ice,"CIRCLE CANCEL");
    return present();
}

static void scan(const char *dir)
{
    DIR *d=opendir(dir);
    if (!d) return;
    struct dirent *e;
    while (count<128 && (e=readdir(d))) {
        size_t n=strlen(e->d_name);
        if (n<=4 || e->d_name[0]=='.' || strcasecmp(e->d_name+n-4,".iso")) continue;
        int len=snprintf(paths[count],sizeof paths[count],"%s/%s",dir,e->d_name);
        struct stat st;
        if (len>0 && len<(int)sizeof paths[count] && !stat(paths[count],&st) && S_ISREG(st.st_mode))
            count++;
    }
    closedir(d);
}

static void rescan(void)
{
    count=selected=0;
    scan("/data/SSX3");
    scan("/data/iso");
    scan("/data");
    for (int i=0; i<8; i++) {
        char usb[32];
        snprintf(usb,sizeof usb,"/mnt/usb%d",i);
        scan(usb);
        strcat(usb,"/ISO");
        scan(usb);
    }
    fprintf(stderr,"[Setup] Found %d ISO images\n",count);
}

static int menu(const char *error)
{
    header();
    text(32,84,2,white,count ? "CHOOSE YOUR SSX 3 ISO" : "NO ISO FOUND");
    if (!count) {
        text(32,132,2,ice,"COPY YOUR ISO TO /DATA/SSX3/");
        text(32,164,2,white,"OR USE THE ROOT OF A USB DRIVE");
        text(32,196,2,white,"THEN PRESS TRIANGLE TO SCAN AGAIN");
    }
    for (int i=selected/5*5; i<count && i<selected/5*5+5; i++) {
        int y=112+(i%5)*29;
        if (i==selected) rect(32,y,576,26,ice);
        text(40,y+6,2,i==selected ? navy : white,strrchr(paths[i],'/')+1);
    }
    if (count) text(32,264,1,ice,paths[selected]);
    text(32,282,2,error ? 0xffffad73 : white,error ? error : "ALLOW 3 GB OF FREE SPACE");
    text(32,320,2,ice,count ? "UP/DOWN   X INSTALL   TRIANGLE SCAN   O EXIT" : "TRIANGLE SCAN   O EXIT");
    return present();
}

int ps5_disc_setup(void)
{
    const char *dir=getenv("RECOMP_GAME_DIR");
    if (disc_ready(dir)) return 1;
    fprintf(stderr,"[Setup] Game files missing or incomplete\n");
    context=ps5_setup_context();
    if (!ps5_setup_extent(context,&width,&height)) return 0;
    scale=width/640;
    if (scale>(int)height/360) scale=height/360;
    if (!scale || !(pixels=calloc((size_t)width*height,sizeof *pixels))) return 0;
    int ready=0;
    const char *error=NULL;
    previous=ps5_setup_buttons();
    rescan();
    while (menu(error)) {
        uint32_t key;
        do { usleep(16000); key=pressed(); } while (!key);
        if (key & CIRCLE) break;
        if (key & TRIANGLE) {
            if (disc_ready(dir)) { ready=1; break; }
            rescan();
            error=NULL;
        } else if (count && (key & (UP|DOWN))) {
            selected=(selected+((key & UP) ? count-1 : 1))%count;
            error=NULL;
        } else if (count && (key & CROSS)) {
            last_percent=-1;
            if (!progress(0)) break;
            error=disc_install(paths[selected],dir,progress);
            if (!error && disc_ready(dir)) { ready=1; break; }
            if (!error) error="Check install folder";
            fprintf(stderr,"[Setup] %s\n",error);
        }
    }
    free(pixels);
    pixels=NULL;
    return ready;
}
