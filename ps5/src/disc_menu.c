/* First-run setup. Share the game's display before starting its flip thread. */
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "setup_ui.inc"

typedef struct VkrContext VkrContext;
extern VkrContext *ps5_setup_context(void);
extern int ps5_setup_extent(VkrContext *, uint32_t *, uint32_t *);
extern int vkr_ps5_present(VkrContext *, const uint8_t *, uint32_t, uint32_t);
extern uint32_t ps5_setup_buttons(void);
extern int disc_ready(const char *);
extern const char *disc_check_image(const char *);
extern const char *disc_install(const char *, const char *, int (*)(int));

enum { UP=0x10, DOWN=0x40, TRIANGLE=0x1000, CIRCLE=0x2000, CROSS=0x4000 };
enum { SMALL, BODY, BOLD, TITLE, LABEL };
static const uint32_t white=0xfff7fbff, ice=0xff65e6fa, muted=0xffb6cbe0;
static const uint32_t panel=0xff11263d, edge=0xff2c465f, dark=0xff061222;
static VkrContext *context;
static uint32_t *pixels, width, height, previous;
static int scale, count, selected, last_percent, usb, local;
static char paths[128][384];
#ifndef SSX3_STORAGE
#define SSX3_STORAGE "/data/SSX3"
#endif
static const char install_dir[]=SSX3_STORAGE "/GameData";

static void trace(const char *message, int value)
{
    fprintf(stderr,"[Setup 0.2.3] %s: %d\n",message,value);
    (fflush)(stderr);
}

/* Coordinates are in 1080p units. Glyphs are rasterized for 4K at build time. */
static void box(int x,int y,int w,int h,int r,uint32_t color)
{
    x*=scale; y*=scale; w*=scale; h*=scale; r*=scale;
    for (int row=0; row<h; row++) {
        int dy=row<r ? r-row : row>=h-r ? row-h+r+1 : 0;
        int inset=0;
        while (inset<r && (r-inset)*(r-inset)+dy*dy>r*r) inset++;
        for (int i=inset; i<w-inset; i++) pixels[(y+row)*width+x+i]=color;
    }
}

static uint32_t blend(uint32_t a,uint32_t b,unsigned opacity)
{
    unsigned inv=256-opacity;
    uint32_t rb=((a&0xff00ff)*inv+(b&0xff00ff)*opacity)>>8;
    uint32_t g=((a&0xff00)*inv+(b&0xff00)*opacity)>>8;
    return 0xff000000|(rb&0xff00ff)|(g&0xff00);
}

static void text(int x,int baseline,int style,uint32_t color,int limit,const char *s)
{
    int pen=x*2;
    for (; *s; s++) {
        unsigned c=(unsigned char)*s;
        if (c<32 || c>126) c='?';
        const unsigned idx=c-32;
        const unsigned char *mask=setup_ui+faces[style][idx].offset;
        int w=faces[style][idx].w, h=faces[style][idx].h;
        if (pen+w>limit*2) break;
        int left=(pen-4)*scale/2, top=(baseline-h/3)*scale;
        int step=2/scale;
        for (int j=0; j<h; j+=step)
            for (int i=0; i<w; i+=step) {
                const unsigned char *p=mask+j*w+i;
                unsigned a=*p;
                if (step==2 && i+1<w && j+1<h) a=(a+p[1]+p[w]+p[w+1])/4;
                if (!a) continue;
                uint32_t *dst=pixels+(top+j/step)*width+left+i/step;
                *dst=blend(*dst,color,a);
            }
        pen+=faces[style][idx].advance;
    }
}

static void button(int x,int key,const char *name)
{
    int y=959;
    box(x-24,y-24,48,48,24,white);
    if (key==CIRCLE) {
        box(x-13,y-13,26,26,13,dark);
        box(x-9,y-9,18,18,9,white);
    } else if (key==TRIANGLE) {
        for (int i=0;i<23;i++) {
            int d=i*3/5;
            box(x-d-2,y-13+i,4,2,0,dark);
            box(x+d-2,y-13+i,4,2,0,dark);
        }
        box(x-14,y+7,29,4,0,dark);
    } else {
        for (int i=-10;i<=10;i++) {
            box(x+i-2,y+i-1,5,3,0,dark);
            box(x-i-2,y+i-1,5,3,0,dark);
        }
    }
    text(x+40,y+9,SMALL,white,x+300,name);
}

static void background(const char *title,const char *subtitle)
{
    const uint32_t *src=(const uint32_t *)(const void *)setup_ui;
    if (scale==1) memcpy(pixels,src,1920*1080*4);
    else for (int j=0;j<1080;j++) {
        uint32_t *out=pixels+2*j*width;
        for (int i=0;i<1920;i++) out[2*i]=out[2*i+1]=src[j*1920+i];
        memcpy(out+width,out,width*4);
    }
    for (int i=0;i<3;i++) for (int j=0;j<29;j++)
        box(122+17*i-j/2,100+j,11,1,0,i==2 ? white : ice);
    text(187,123,LABEL,white,460,"SSX 3   /   SETUP");
    text(110,280,TITLE,white,1050,title);
    text(112,344,BODY,muted,1090,subtitle);
    box(112,897,1696,2,0,edge);
    text(1536,968,LABEL,muted,1820,"SSX 3   /   0.2.3");
}

static void location(int y,int drive,int found,const char *label,const char *where)
{
    box(112,y,775,139,22,edge);
    box(114,y+2,771,135,20,panel);
    box(144,y+33,72,72,18,0xff1b3c57);
    if (drive) {
        box(170,y+47,20,17,2,ice);
        box(165,y+62,30,30,5,ice);
        box(173,y+51,4,6,0,panel);
        box(183,y+51,4,6,0,panel);
        box(172,y+71,16,4,0,panel);
    } else {
        box(159,y+52,42,34,6,ice);
        box(163,y+56,34,16,2,panel);
        box(188,y+76,6,6,3,panel);
    }
    text(242,y+59,BOLD,white,645,label);
    text(242,y+102,SMALL,muted,870,where);
    box(651,y+44,12,12,6,found ? ice : muted);
    text(674,y+58,SMALL,found ? ice : muted,880,found ? "Accessible" : "Unavailable");
}

static void show(void)
{
    /* Losing a frame must not return from main. Allow another scan after a
     * transient display failure. The presenter owns swapchain recovery. */
    for (int i=0;i<3;i++) {
        if (vkr_ps5_present(context,(const uint8_t *)pixels,width,height)) return;
        trace("Display retry",i+1);
        usleep(50000);
    }
}

static uint32_t pressed(void)
{
    uint32_t now=ps5_setup_buttons() & (UP|DOWN|TRIANGLE|CIRCLE|CROSS);
    uint32_t changed=now & ~previous;
    previous=now;
    return changed;
}

static int progress(int percent)
{
    if (pressed() & CIRCLE) return 0;
    if (percent==last_percent) return 1;
    last_percent=percent;
    if (percent%10==0) trace("Copy percent",percent);
    char value[32];
    snprintf(value,sizeof value,"%d%%",percent);
    background("Installing SSX 3","Keep your drive connected until the game starts.");
    box(112,426,780,216,22,panel);
    text(152,494,BOLD,white,728,"Extracting and verifying");
    text(750,494,BOLD,ice,890,value);
    box(152,535,700,15,7,edge);
    if (percent) box(152,535,7*percent,15,percent==1 ? 3 : 7,ice);
    text(152,602,SMALL,muted,855,"The game will start automatically.");
    button(138,CIRCLE,"Cancel installation");
    show();
    return 1;
}

static int scan(const char *dir)
{
    DIR *d=opendir(dir);
    if (!d) return 0;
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
    return 1;
}

static void rescan(void)
{
    count=selected=usb=0;
    local=scan(SSX3_STORAGE);
    scan("/data/iso");
    scan("/data");
    for (int i=0;i<8;i++) {
        char path[32];
        snprintf(path,sizeof path,"/mnt/usb%d",i);
        usb|=scan(path);
        snprintf(path,sizeof path,"/mnt/usb%d/SSX3",i);
        usb|=scan(path);
        snprintf(path,sizeof path,"/mnt/usb%d/ISO",i);
        usb|=scan(path);
    }
}

static void menu(const char *error, int valid)
{
    if (!count) {
        background("Add your disc image","Use your European copy of SSX 3 for the original Xbox.");
        location(414,0,local,"Console storage","Copy the ISO to /data/SSX3/ using FTP.");
        location(574,1,usb,"USB drive","Place the ISO at the root of an exFAT drive.");
        text(112,794,BODY,ice,994,"Looking for your ISO...");
        text(112,842,SMALL,muted,1020,"Allow 3 GB of free space in addition to the ISO.");
        button(138,TRIANGLE,"Scan again");
    } else {
        char detail[128];
        snprintf(detail,sizeof detail,"Original Xbox   /   Europe      %d of %d",selected+1,count);
        background(count==1 ? "Disc image found" : "Choose your ISO",detail);
        for (int i=selected/3*3;i<count && i<selected/3*3+3;i++) {
            int y=405+(i%3)*120, active=i==selected;
            const char *leaf=strrchr(paths[i],'/')+1;
            char folder[80];
            snprintf(folder,sizeof folder,"%.*s",(int)(leaf-paths[i]),paths[i]);
            box(112,y,815,106,18,active ? ice : panel);
            text(142,y+45,BOLD,active ? dark : white,910,leaf);
            text(142,y+82,SMALL,active ? dark : muted,910,folder);
        }
        text(112,802,BODY,error ? 0xffffbc85 : ice,1050,
             error ? error : valid ? "European disc detected" : "Checking disc image...");
        text(112,846,SMALL,muted,1020,"Extract to /data/SSX3/GameData/  (3 GB required)");
        if (valid) button(138,CROSS,"Install");
        button(valid ? 355 : 138,TRIANGLE,"Scan again");
        if (count>1) text(615,968,SMALL,muted,1040,"D-pad up / down to select");
    }
    show();
}

/* Prefer files already supplied by the store or a manual installation.
 * New local extractions live outside the title so updates can replace it. */
static int use_installed_files(void)
{
    if (disc_ready(getenv("RECOMP_GAME_DIR"))) return 1;
    if (!disc_ready(install_dir)) return 0;
    return setenv("RECOMP_GAME_DIR",install_dir,1)==0;
}

static int check_selection(void)
{
    trace("ISO images found",count);
    trace("USB path accessible",usb);
    trace("Internal path accessible",local);
    menu(NULL,0);
    if (!count) return 0;
    const char *error=disc_check_image(paths[selected]);
    trace(error ? error : "PAL disc detected",selected);
    menu(error,!error);
    /* Do not accept the button held during scanning as consent to install. */
    previous=ps5_setup_buttons();
    return !error;
}

int ps5_disc_setup(void)
{
    if (use_installed_files()) return 1;
    trace("Opening installer",1);
    context=ps5_setup_context();
    if (!ps5_setup_extent(context,&width,&height) ||
        !((width==1920 && height==1080) || (width==3840 && height==2160))) {
        trace("Unsupported display width",width);
        return 0;
    }
    scale=width/1920;
    pixels=malloc((size_t)width*height*4);
    if (!pixels) { trace("Frame allocation failed",errno); return 0; }
    previous=ps5_setup_buttons();
    rescan();
    int valid=check_selection(), idle=0;
    for (;;) {
        usleep(16000);
        uint32_t key=pressed();
        if (!key && !count && ++idle>=180) {
            idle=0;
            int old_usb=usb, old_local=local;
            if (use_installed_files()) break;
            rescan();
            if (count || usb!=old_usb || local!=old_local) valid=check_selection();
            continue;
        }
        if (!key) continue;
        trace("Button mask",key);
        if (key & TRIANGLE) {
            if (use_installed_files()) break;
            rescan();
            valid=check_selection();
        } else if (count>1 && (key & (UP|DOWN))) {
            selected=(selected+((key & UP) ? count-1 : 1))%count;
            valid=check_selection();
        } else if (valid && (key & CROSS) && !(key & CIRCLE)) {
            last_percent=-1;
            const char *error=progress(0) ? disc_install(paths[selected],install_dir,progress)
                                          : "Installation cancelled";
            if (!error && use_installed_files()) break;
            if (!error) error="Check the installation folder";
            trace(error,errno);
            menu(error,valid);
        } else continue;
        trace("Menu updated",selected);
    }
    trace("Game files ready",1);
    free(pixels);
    pixels=NULL;
    /* The game reuses the live setup renderer. A temporary quality probe
     * would replace the PS5 loader's instance and then destroy it before
     * the first game draw resolves vkCmdSetViewport. */
    if (setenv("RECOMP_AUTO_QUALITY","0",1) != 0) {
        trace("Cannot disable Vulkan probe",errno);
        return 0;
    }
    trace("Reusing installer Vulkan context; skipping quality probe",1);
    return 1;
}
