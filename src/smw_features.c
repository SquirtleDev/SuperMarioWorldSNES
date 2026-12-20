#include "smw_features.h"
#include "desktop/sdl_compat.h"
#include "common_rtl.h"
#include "snes/ppu.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Super Mario World title features.
 * Presentation contract: the SNES shell fills the whole drawable edge to
 * edge (no black borders/inset); gameplay stays exact 4:3 in the center
 * (299x224 logical) and is never covered or stretched. Sidebar width
 * absorbs any extra screen width; controls stay smooth SNES shapes. */
#define FW 486
#define FH 224
#define CX 94
#define CW 299
#define RX 393
enum { B_B=1<<0,B_Y=1<<1,B_SELECT=1<<2,B_START=1<<3,B_UP=1<<4,B_DOWN=1<<5,
       B_LEFT=1<<6,B_RIGHT=1<<7,B_A=1<<8,B_X=1<<9,B_L=1<<10,B_R=1<<11 };
enum { MODE_CONTROLS=0,MODE_CHEATS=1,MODE_SETTINGS=2,MODE_EDIT=3 };
enum { STYLE_WHITE=0,STYLE_DARK=1,STYLE_NONE=2 };
enum { PAD_US=0,PAD_PAL=1 }; /* US purple vs PAL/Japan colorful */
/* draggable control groups */
enum { G_CHEAT,G_SET,G_L,G_R,G_DPAD,G_SELECT,G_START,G_TOUCH,G_FACE,NGROUPS };
static SDL_Window *g_window;
static int g_mode, g_touch_seat;
static uint16_t g_touch_bits[2];
static struct { int64_t id; uint16_t bit; int seat; } g_pointers[16];
static struct { int crt,button_haptics,hit_haptics,style,opacity,pad,swipe; } g_set={0,1,1,STYLE_WHITE,100,PAD_US,1};
static int g_cheat_on[24]; /* swipe between buttons ON by default */
static int g_pos[NGROUPS][2]; /* per-group x/y offsets, clamped to sidebar */
static struct { int64_t id; int group,dx,dy; } g_drag={-2,-1,0,0};
static int64_t g_slider_id=-2;
static uint32_t g_prev_inputs;
static int g_flash_action,g_flash_frames; /* func-button press animation */
static int g_flash_menu_mode=-1,g_flash_menu_idx=-1,g_flash_menu_frames;

__attribute__((weak)) void SmwHaptic(int strength){(void)strength;}

/* Boot log: SNES.log in Documents, truncated (rewritten) every launch so
 * it always holds only the latest session; each stage line is flushed
 * immediately so a crash/kill still leaves the last stage reached. */
static FILE *g_log;
static void boot_log(const char *stage){
  if(!g_log){
    char path[1024];
#if defined(__APPLE__) && defined(__IPHONE_OS_VERSION_MIN_REQUIRED)
    const char *home=getenv("HOME"); /* app sandbox; Documents under it */
    snprintf(path,sizeof path,"%s/Documents/SNES.log",home?home:".");
#else
    char *p=SDL_GetPrefPath("SuperMarioWorld","SNESRecomp");
    if(p){snprintf(path,sizeof path,"%sSNES.log",p);SDL_free(p);}
    else snprintf(path,sizeof path,"SNES.log");
#endif
    g_log=fopen(path,"w"); /* truncate: fresh log every boot */
    if(!g_log)return;
  }
  fprintf(g_log,"%s\n",stage);
  fflush(g_log);
}

bool SmwSidebarEnabled(void){
#if defined(__APPLE__) && defined(__IPHONE_OS_VERSION_MIN_REQUIRED)
  return true;
#else
  const char *e=getenv("SMW_SIDEBAR");
  return e && e[0] && strcmp(e,"0");
#endif
}
static const char *settings_path(void){
  static char path[1024];
  if(!path[0]){ char *p=SDL_GetPrefPath("SuperMarioWorld","SNESRecomp");
    if(p){snprintf(path,sizeof path,"%ssmw_settings.ini",p);SDL_free(p);}
    else snprintf(path,sizeof path,"smw_settings.ini"); }
  return path;
}
static void save_settings(void){ FILE *f=fopen(settings_path(),"w"); if(!f)return;
  fprintf(f,"crt=%d\nbutton_haptics=%d\nhit_haptics=%d\nsidebar_style=%d\nbutton_opacity=%d\npad_style=%d\nswipe=%d\ntouch_seat=%d\n",
    g_set.crt,g_set.button_haptics,g_set.hit_haptics,g_set.style,g_set.opacity,g_set.pad,g_set.swipe,g_touch_seat);
  for(int i=0;i<NGROUPS;i++)fprintf(f,"pos%d_x=%d\npos%d_y=%d\n",i,g_pos[i][0],i,g_pos[i][1]);
  for(int i=0;i<24;i++)fprintf(f,"cheat%d=%d\n",i,g_cheat_on[i]);
  fclose(f); }
static void env_overrides(void){
  const char *m=getenv("SMW_MENU");
  if(m&&!strcmp(m,"cheats"))g_mode=MODE_CHEATS;
  if(m&&!strcmp(m,"settings"))g_mode=MODE_SETTINGS;
  if(m&&!strcmp(m,"edit"))g_mode=MODE_EDIT;
  if(getenv("SMW_CRT"))g_set.crt=1;
  if(getenv("SMW_SWIPE_OFF"))g_set.swipe=0;
  const char *st=getenv("SMW_STYLE");
  if(st){ if(!strcmp(st,"dark"))g_set.style=STYLE_DARK;
    else if(!strcmp(st,"none"))g_set.style=STYLE_NONE;
    else if(!strcmp(st,"white"))g_set.style=STYLE_WHITE; }
  else if(getenv("SMW_DARK"))g_set.style=STYLE_DARK;
  const char *pad=getenv("SMW_PAD");
  if(pad)g_set.pad=!strcmp(pad,"pal")?PAD_PAL:PAD_US;
  const char *op=getenv("SMW_OPACITY");
  if(op){int v=atoi(op); if(v<20)v=20; if(v>100)v=100; g_set.opacity=v;}
  if(getenv("SMW_DEMO_POS")){ /* capture/demo offsets only */
    g_pos[G_DPAD][0]=-4;g_pos[G_DPAD][1]=10;g_pos[G_FACE][0]=0;g_pos[G_FACE][1]=12;
    g_pos[G_L][1]=6;g_pos[G_R][1]=6;g_pos[G_SELECT][1]=-8;g_pos[G_START][1]=-8; }
  const char *co=getenv("SMW_CHEAT_ON"); /* test harness: force cheats on */
  if(co){ char buf[128]; snprintf(buf,sizeof buf,"%s",co);
    for(char *t=strtok(buf,",");t;t=strtok(NULL,",")){
      int i=atoi(t); if(i>=0&&i<24)g_cheat_on[i]=1; } }
}
void SmwFeaturesInit(void){
  boot_log("[boot] Super Mario World SNES port starting");
  for(int i=0;i<16;i++)g_pointers[i].id=-2;
  FILE *f=fopen(settings_path(),"r");
  if(f){ char line[128];
    while(fgets(line,sizeof line,f)){ char *e=strchr(line,'='); if(!e)continue; *e=0; int v=atoi(e+1);
      if(!strcmp(line,"crt"))g_set.crt=v; else if(!strcmp(line,"button_haptics"))g_set.button_haptics=v;
      else if(!strcmp(line,"hit_haptics"))g_set.hit_haptics=v;
      else if(!strncmp(line,"cheat",5)){ int ci=atoi(line+5); if(ci>=0&&ci<24)g_cheat_on[ci]=v?1:0; }
      else if(!strcmp(line,"dark_mode"))g_set.style=v?STYLE_DARK:STYLE_WHITE; /* migrate */
      else if(!strcmp(line,"sidebar_style"))g_set.style=v<0?0:(v>2?2:v);
      else if(!strcmp(line,"button_opacity"))g_set.opacity=v<20?20:(v>100?100:v);
      else if(!strcmp(line,"pad_style"))g_set.pad=v?PAD_PAL:PAD_US;
      else if(!strcmp(line,"swipe"))g_set.swipe=v?1:0;
      else if(!strcmp(line,"touch_seat"))g_touch_seat=v<0?0:(v>1?1:v);
      else if(!strncmp(line,"pos",3)){ int gi=line[3]-'0';
        if(gi>=0&&gi<NGROUPS){ if(line[4]=='_'&&line[5]=='x')g_pos[gi][0]=v;
          else if(line[4]=='_'&&line[5]=='y')g_pos[gi][1]=v; } } }
    fclose(f);
  }
  env_overrides();
  boot_log("[boot] settings loaded, sidebar ready");
}
void SmwPrepareFrame(int dw,int dh,int *fw,int *fh){(void)dw;(void)dh;
  /* Design frame stays 486x224 so host window sizing keeps the sidebar
   * aspect; SmwPresentFrame adapts the surface to the real drawable. */
  if(SmwSidebarEnabled()){*fw=FW;*fh=FH;}}
void SmwComputeViewport(int fw,int fh,int dw,int dh,SnesDisplayViewport *v){
  (void)fw;(void)fh;
  if(!SmwSidebarEnabled()||dw<=0||dh<=0)return;
  /* Full-bleed: shell reaches every screen edge, no black borders. The
   * present surface already matches the drawable aspect and keeps the
   * center gameplay exact 4:3, so filling the viewport stretches nothing. */
  v->x=0; v->y=0; v->width=dw; v->height=dh;
}
void SmwAttachWindow(SDL_Window *w){g_window=w;}
int SmwWindowBaseWidth(int frame_w){(void)frame_w;return SmwSidebarEnabled()?FW:320;}
int SmwWindowBaseHeight(void){return SmwSidebarEnabled()?FH:240;}

/* Button lettering: Noto Sans Display ExtraBold (user-picked font 4),
 * embedded alpha atlas, no runtime font dependency. */
#include "smw_font.h"

/* ---- Smooth vector canvas ----
 * Logical layout stays 486x224 (94 + 299 center + 93), but shapes are
 * rasterized from signed-distance fields at the present surface's integer
 * scale (up to 4x) with analytic edge coverage. Buttons are actual smooth
 * SNES shapes, not enlarged logical pixels. Center gameplay is composed
 * separately, nearest-neighbor, and never written by sidebar drawing. */
static struct { uint8_t *d; size_t pitch; int w,h,s; double alpha;
  double lw,lcx,lrx,loff,lscale,roff,rscale; } CV;
/* Design coords stay 486x224; actual logical width lw follows the screen
 * aspect. Center maps 1:1 (exact 4:3 gameplay); each sidebar's controls
 * center in whatever width the screen gives them (scaled down only if a
 * narrow screen leaves less than the design width), shell fills the rest. */
static void layout_for(double lw,double *lcx,double *lrx,double *loff,
                       double *lscale,double *roff,double *rscale){
  *lcx=(lw-CW)/2; if(*lcx<0)*lcx=0; *lrx=*lcx+CW;
  double rw=lw-*lrx; if(rw<0)rw=0;
  *lscale=*lcx<CX?(*lcx>0?*lcx/CX:0.01):1;
  *loff=(*lcx-CX**lscale)/2;
  *rscale=rw<(FW-RX)?(rw>0?rw/(FW-RX):0.01):1;
  *roff=*lrx+(rw-(FW-RX)**rscale)/2;
}
static double design_to_actual(double x){
  if(x<CX)return CV.loff+x*CV.lscale;
  if(x<RX)return CV.lcx+(x-CX);
  return CV.roff+(x-RX)*CV.rscale;
}
static double actual_to_design(double ax){
  if(ax<CV.lcx)return (ax-CV.loff)/CV.lscale;
  if(ax<CV.lrx)return CX+(ax-CV.lcx);
  return RX+(ax-CV.roff)/CV.rscale;
}
static double design_x(int i){return actual_to_design((i+0.5)/CV.s);}
static uint32_t mixc(uint32_t a,uint32_t b,int t){
  if(t<0)t=0; if(t>255)t=255;
  unsigned r=((a>>16)&255)+(((int)((b>>16)&255)-(int)((a>>16)&255))*t/255);
  unsigned g=((a>>8)&255)+(((int)((b>>8)&255)-(int)((a>>8)&255))*t/255);
  unsigned bl=(a&255)+(((int)(b&255)-(int)(a&255))*t/255);
  return 0xff000000|(r<<16)|(g<<8)|bl; }
static double clamp01(double v){return v<0?0:v>1?1:v;}
static void blend_px(int x,int y,uint32_t c,double a){
  a*=CV.alpha>0?CV.alpha:1;
  if(x<0||x>=CV.w||y<0||y>=CV.h||a<=0)return;
  uint32_t *dst=&((uint32_t*)(CV.d+(size_t)y*CV.pitch))[x];
  if(a>=1){*dst=c;return;}
  *dst=mixc(*dst,c,(int)(a*255+0.5)); }
static double coverage(double dist){ /* dist in logical units, <0 inside */
  return clamp01(0.5-dist*CV.s); }
static void bbox(double x,double y,double w,double h,int *x0,int *y0,int *x1,int *y1){
  *x0=(int)floor((design_to_actual(x)-1)*CV.s); *y0=(int)floor((y-1)*CV.s);
  *x1=(int)ceil((design_to_actual(x+w)+1)*CV.s); *y1=(int)ceil((y+h+1)*CV.s);
  if(*x0<0)*x0=0; if(*y0<0)*y0=0;
  if(*x1>CV.w)*x1=CV.w; if(*y1>CV.h)*y1=CV.h; }
static double sdf_rrect(double px,double py,double x,double y,double w,double h,double r){
  double cx=x+w/2, cy=y+h/2;
  double qx=fabs(px-cx)-(w/2-r), qy=fabs(py-cy)-(h/2-r);
  double ax=qx>0?qx:0, ay=qy>0?qy:0;
  return sqrt(ax*ax+ay*ay)+(qx>qy?qx:qy>0?qy:0)-r; }
static void fill_rrect(double x,double y,double w,double h,double r,
                       uint32_t top,uint32_t bot,int pressed,int shadow){
  int x0,y0,x1,y1; bbox(x,y-1,w,h+2,&x0,&y0,&x1,&y1);
  for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
    double px=design_x(i), py=(j+0.5)/CV.s;
    if(shadow){ double sd=sdf_rrect(px,py,x,y+1.1,w,h,r);
      blend_px(i,j,0xff3f3f46,coverage(sd)*0.35); }
    double dist=sdf_rrect(px,py,x,y,w,h,r);
    double a=coverage(dist); if(a<=0)continue;
    double t=clamp01((py-y)/h);
    uint32_t c=mixc(top,bot,(int)((pressed?1-t:t)*255));
    /* Bevel: light catches the upper/left inner edge, shade lower/right. */
    if(dist>-1.4){
      double band=clamp01(1+dist/1.4);
      double lx=clamp01(1-fabs(px-(x+w/2))/(w/2));
      double topness=clamp01(1-(py-y)/fmin(h,10));
      double botness=clamp01(1-(y+h-py)/fmin(h,10));
      if(pressed){ c=mixc(c,0xff000000,(int)(band*topness*70));
                   c=mixc(c,0xffffffff,(int)(band*botness*45)); }
      else { c=mixc(c,0xffffffff,(int)(band*topness*(40+50*lx)));
             c=mixc(c,0xff000000,(int)(band*botness*65)); }
    }
    blend_px(i,j,c,a);
  }
}
static void fill_circle(double cx,double cy,double r,uint32_t top,uint32_t bot){
  int x0,y0,x1,y1; bbox(cx-r,cy-r,2*r,2*r,&x0,&y0,&x1,&y1);
  for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
    double px=design_x(i), py=(j+0.5)/CV.s;
    double dx=px-cx, dy=py-cy;
    double dist=sqrt(dx*dx+dy*dy)-r;
    double a=coverage(dist); if(a<=0)continue;
    blend_px(i,j,mixc(top,bot,(int)(clamp01((dy/r+1)/2)*255)),a);
  }
}
static double sdf_segment(double px,double py,double x1,double y1,double x2,double y2){
  double vx=x2-x1, vy=y2-y1, wx=px-x1, wy=py-y1;
  double len2=vx*vx+vy*vy;
  double t=len2>0?(wx*vx+wy*vy)/len2:0; t=clamp01(t);
  double dx=wx-vx*t, dy=wy-vy*t;
  return sqrt(dx*dx+dy*dy); }
static void stroke_segment(double x1,double y1,double x2,double y2,double width,uint32_t c){
  double r=width/2;
  int bx0,by0,bx1,by1;
  bbox(fmin(x1,x2)-r,fmin(y1,y2)-r,fabs(x2-x1)+width,fabs(y2-y1)+width,&bx0,&by0,&bx1,&by1);
  for(int j=by0;j<by1;j++)for(int i=bx0;i<bx1;i++){
    double px=design_x(i), py=(j+0.5)/CV.s;
    blend_px(i,j,c,coverage(sdf_segment(px,py,x1,y1,x2,y2)-r));
  }
}
static const SmwGlyph *smw_glyph(char c){
  c=(char)toupper((unsigned char)c);
  for(size_t i=0;i<sizeof kSmwGlyphs/sizeof kSmwGlyphs[0];i++)
    if(kSmwGlyphs[i].c==c)return &kSmwGlyphs[i];
  return &kSmwGlyphs[36]; /* space */
}
/* scale: legacy unit where cap height = 5*scale design units. */
static double text_em(double scale){return 5.0*scale*SMW_FONT_EM/SMW_FONT_CAP;}
static double text_w(const char *s,double scale){
  double em=text_em(scale),w=0;
  for(;*s;s++)w+=smw_glyph(*s)->adv/4.0/SMW_FONT_EM*em;
  return w;
}
static double glyph_alpha(const SmwGlyph *g,double u,double v){
  /* bilinear sample of the 4-bit packed alpha, u/v in glyph pixels */
  if(u<-0.5||v<-0.5||u>g->w-0.5||v>g->h-0.5)return 0;
  double x0=floor(u),y0=floor(v),fx=u-x0,fy=v-y0,sum=0;
  for(int j=0;j<2;j++)for(int i=0;i<2;i++){
    int gx=(int)x0+i,gy=(int)y0+j;
    if(gx<0||gy<0||gx>=g->w||gy>=g->h)continue;
    int idx=gy*g->w+gx;
    unsigned char byte=kSmwFontData[g->off+idx/2];
    double a=((idx&1)?(byte&15):(byte>>4))/15.0;
    sum+=a*(i?fx:1-fx)*(j?fy:1-fy);
  }
  return sum;
}
/* Draw with pen at (x, baseline). Real ExtraBold letterforms, smooth at
 * present scale, exactly centered by text_c/text_cc via true advances. */
static void text(double x,double baseline,const char *s,double scale,uint32_t c){
  double em=text_em(scale),k=em/SMW_FONT_EM; /* design units per atlas px */
  for(;*s;s++){
    const SmwGlyph *g=smw_glyph(*s);
    if(g->w&&g->h){
      double gx=x+g->bx*k, gy=baseline-g->by*k;
      int bx0,by0,bx1,by1; bbox(gx,gy,g->w*k,g->h*k,&bx0,&by0,&bx1,&by1);
      for(int j=by0;j<by1;j++)for(int i=bx0;i<bx1;i++){
        double px=design_x(i),py=(j+0.5)/CV.s;
        double a=glyph_alpha(g,(px-gx)/k-0.5,(py-gy)/k-0.5);
        if(a>0)blend_px(i,j,c,a);
      }
    }
    x+=g->adv/4.0*k;
  }
}
static void text_c(double cx,double baseline,const char *s,double scale,uint32_t c){
  text(cx-text_w(s,scale)/2.0,baseline,s,scale,c); }
/* Centered on both axes: cap-height center sits exactly on cy. */
static void text_cc(double cx,double cy,const char *s,double scale,uint32_t c){
  text_c(cx,cy+2.5*scale,s,scale,c); }
/* Centered, shrinking only if the label would overflow max_w. */
static void text_cc_fit(double cx,double cy,const char *s,double scale,
                        double max_w,uint32_t c){
  double w=text_w(s,scale);
  if(w>max_w)scale*=max_w/w;
  text_cc(cx,cy,s,scale,c);
}

typedef struct{int x,y,w,h;uint16_t bit;const char *label;int action;} Btn;
/* action: 1 cheats 2 settings 4 touch-seat toggle (co-op) */
static const Btn kBtns[]={
 {4,4,85,18,0,"CHEAT",1},{397,4,85,18,0,"SET",2},
 {8,34,77,20,B_L,"L",0},{401,34,77,20,B_R,"R",0},
 {35,72,22,24,B_UP,"",0},{35,118,22,24,B_DOWN,"",0},
 {11,95,24,24,B_LEFT,"",0},{57,95,24,24,B_RIGHT,"",0},
 {18,166,56,16,B_SELECT,"SELECT",0},{411,166,56,16,B_START,"START",0},
 {411,196,56,16,0,"P1-2",4},
};
static const struct{int x,y;uint16_t bit;const char *label;} kFace[]={
 {439,72,B_X,"X"},{414,98,B_Y,"Y"},{464,98,B_A,"A"},{439,124,B_B,"B"}};
static int in_rect(int x,int y,int rx,int ry,int w,int h){return x>=rx&&x<rx+w&&y>=ry&&y<ry+h;}
/* Group bounding boxes (design coords, before offset) for drag/clamp. */
static const struct{int x,y,w,h,left;} kGroups[NGROUPS]={
 {4,4,85,18,1},{397,4,85,18,0},{8,34,77,20,1},{401,34,77,20,0},
 {8,69,76,76,1},{18,158,56,24,1},{411,158,56,24,0},{411,196,56,16,0},
 {395,54,88,88,0}};
static void clamp_pos(int g){
  int lo_x=kGroups[g].left?0:RX, hi_x=kGroups[g].left?CX:FW;
  int minx=lo_x-kGroups[g].x, maxx=hi_x-(kGroups[g].x+kGroups[g].w);
  int miny=-kGroups[g].y, maxy=FH-(kGroups[g].y+kGroups[g].h);
  if(g_pos[g][0]<minx)g_pos[g][0]=minx; if(g_pos[g][0]>maxx)g_pos[g][0]=maxx;
  if(g_pos[g][1]<miny)g_pos[g][1]=miny; if(g_pos[g][1]>maxy)g_pos[g][1]=maxy;
}
static int btn_group(const Btn *b){
  if(b->action==1)return G_CHEAT; if(b->action==2)return G_SET;
  if(b->action==4)return G_TOUCH;
  if(b->bit==B_L)return G_L; if(b->bit==B_R)return G_R;
  if(b->bit==B_SELECT)return G_SELECT; if(b->bit==B_START)return G_START;
  return G_DPAD; }
static Btn adj_btn(const Btn *b){ Btn r=*b; int g=btn_group(b);
  clamp_pos(g); r.x+=g_pos[g][0]; r.y+=g_pos[g][1]; return r; }

/* Settings. */
static const char *kSettings[]={"CRT FILTER","BTN HAPTIC","HIT HAPTIC",
 "SIDEBAR","PAD STYLE","OPACITY","SWIPE BTNS","EDIT LAYOUT",
 "TOUCH P1-2","LOCAL 2P ALT"};
#define NSETTINGS 10
#define SET_SIDEBAR 3
#define SET_PAD 4
#define SET_OPACITY 5
#define SET_SWIPE 6
#define SET_EDIT 7
#define SET_SEAT 8
#define SET_LOCAL2P 9
static int *setting_ptr(int i){
  switch(i){case 0:return &g_set.crt;
  case 1:return &g_set.button_haptics;
  case 2:return &g_set.hit_haptics;
  case SET_SWIPE:return &g_set.swipe;
  default:return NULL;}}
/* Super Mario World (USA) cheat toggles.
 *
 * Accuracy rules (user: "make sure all cheat codes and shit are
 * accurate"): only Pro Action Replay RAM freezes are implemented as
 * per-frame pokes. Game Genie codes and PAR codes whose address is a
 * CPU ROM address (e.g. keep-powerup 00F600A9, dragon-coin 1-UP
 * 00F37F0D, Star World warp EDB7-0FBD) are ROM patches, not RAM
 * pokes, so those menu entries stay inert (n=0) rather than being
 * faked with a wrong address.
 *
 * Addresses cross-checked against the SMWCentral RAM map plus
 * published PAR/Game Genie lists, with known list mislabels fixed:
 *  - $0DBE is the CURRENT player's lives (not Luigi's; Luigi stored
 *    lives are $0DB5). Lives are stored count-1: internal $62 = 99.
 *  - $0DBF current coins, $63 = 99. $0019 powerup 1/2/3 =
 *    Super/Cape/Fire. $1490 star timer, $1497 post-hit i-frames
 *    (flashing, does not kill enemies). $0F31-$0F33 timer digits.
 *  - $0DC1 is carry-Yoshi-over-levels: it preserves Yoshi between
 *    levels, it does NOT spawn one. $0DB3 character 0=Mario 1=Luigi.
 *
 * kCheatVerified gates every poke: an entry only applies after its
 * address/effect has been verified in live WRAM/gameplay in this
 * build. Unverified entries toggle in the menu but poke nothing. */
static const char *kCheats[]={
 "INF LIVES","99 LIVES","INF COINS","STAR POWER",
 "INVINCIBLE","ALWAYS SUPER","ALWAYS CAPE","ALWAYS FIRE",
 "INF TIME","CARRY YOSHI","PLAY AS LUIGI","KEEP POWERUP",
 "DRAGON 1UP","STAR WARP","YOSHI SAFE","YOSHI FLY"};
#define NCHEATS 16
typedef struct { int n; struct { int addr; uint8_t value; } p[8]; } CheatPokes;
static const CheatPokes kCheatPokes[NCHEATS]={
 {1,{{0x0dbe,0x05}}},                 /* INF LIVES */
 {1,{{0x0dbe,0x62}}},                 /* 99 LIVES (internal 98+1) */
 {1,{{0x0dbf,0x63}}},                 /* INF COINS 99 */
 {1,{{0x1490,0xff}}},                 /* STAR POWER */
 {1,{{0x1497,0xff}}},                 /* INVINCIBLE i-frames */
 {1,{{0x0019,0x01}}},                 /* ALWAYS SUPER */
 {1,{{0x0019,0x02}}},                 /* ALWAYS CAPE */
 {1,{{0x0019,0x03}}},                 /* ALWAYS FIRE */
 {3,{{0x0f31,0x09},{0x0f32,0x09},{0x0f33,0x09}}}, /* INF TIME 999 */
 {1,{{0x0dc1,0x01}}},                 /* CARRY YOSHI */
 {1,{{0x0db3,0x01}}},                 /* PLAY AS LUIGI */
 {0}, /* KEEP POWERUP: ROM patch only, inert */
 {0}, /* DRAGON 1UP: ROM patch only, inert */
 {0}, /* STAR WARP: ROM patch only, inert */
 {0}, /* YOSHI SAFE: ROM patch only, inert */
 {0}};/* YOSHI FLY: ROM patch only, inert */
/* Flip to 1 only after live WRAM/gameplay verification in this build. */
static const int kCheatVerified[NCHEATS]={
 1,1,1,1, 1,1,1,1, 1,1,1,0, 0,0,0,0};
static void cheat_press(int idx){
  if(idx<0||idx>=NCHEATS)return;
  g_cheat_on[idx]=!g_cheat_on[idx];
  if(g_cheat_on[idx]){
    /* Lives and powerup groups share one address: last one wins. */
    if(idx==0)g_cheat_on[1]=0; else if(idx==1)g_cheat_on[0]=0;
    if(idx>=5&&idx<=7)for(int i=5;i<=7;i++)if(i!=idx)g_cheat_on[i]=0;
  }
  if(g_set.button_haptics)SmwHaptic(1);
  { char line[96]; snprintf(line,sizeof line,"[cheat] %s %s",
      kCheats[idx],g_cheat_on[idx]?"ON":"OFF"); boot_log(line); }
  save_settings();
}
static void menu_press(int idx){
  if(idx<0||idx>=NSETTINGS)return;
  int *p=setting_ptr(idx);
  if(p)*p=!*p;
  else if(idx==SET_SIDEBAR)g_set.style=(g_set.style+1)%3; /* White>Dark>None */
  else if(idx==SET_PAD)g_set.pad=!g_set.pad;
  else if(idx==SET_EDIT){g_mode=MODE_EDIT;return;}
  else if(idx==SET_SEAT)g_touch_seat=(g_touch_seat+1)%2;
  /* SET_OPACITY handled by slider drag in press_at/motion */
  /* LOCAL 2P ALT is informational: both seats are always live
   * (controllers/keyboard/touch-seat), nothing to toggle. Mario and
   * Luigi alternate turns in the game's own 2P mode; touch seat
   * chooses which player the sidebar drives. */
  if(g_set.button_haptics)SmwHaptic(1);
  save_settings();
}
/* Menu item geometry, shared by draw + hit test. Items split across both
 * sidebars so the center is never covered. */
static int menu_item_at(int x,int y,int count){
  int half=(count+1)/2;
  for(int i=0;i<count;i++){
    int rx=i<half?4:RX+4, ry=30+(i%half)*20;
    if(in_rect(x,y,rx+2,ry-1,81,19))return i;
  } return -1;
}
static int group_at(int x,int y){
  for(int g=NGROUPS-1;g>=0;g--){ clamp_pos(g);
    if(in_rect(x,y,kGroups[g].x+g_pos[g][0],kGroups[g].y+g_pos[g][1],
               kGroups[g].w,kGroups[g].h))return g; }
  return -1;
}
static void opacity_from_x(int x){
  /* slider track inside the OPACITY settings item (right sidebar) */
  int half=(NSETTINGS+1)/2, i=SET_OPACITY;
  int rx=(i<half?4:RX+4)+8, rw=61;
  double t=(double)(x-rx)/rw; if(t<0)t=0; if(t>1)t=1;
  g_set.opacity=20+(int)lround(t*80);
}
static void recompute_bits(void){
  g_touch_bits[0]=g_touch_bits[1]=0;
  for(int j=0;j<16;j++)if(g_pointers[j].id!=-2)
    g_touch_bits[g_pointers[j].seat]|=g_pointers[j].bit;
}
/* Shared hit test for press + swipe. Returns 1 and sets *mask for a game
 * button, or *action for CHEAT/SET/seat. Nearest-center wins where hit
 * areas overlap (face diamond, D-pad arms) instead of first-in-list. */
static int control_at(int x,int y,uint16_t *mask,int *action){
  *mask=0;*action=0;
  if(x>=CX&&x<RX)return 0;
  for(size_t i=0;i<sizeof kBtns/sizeof kBtns[0];i++){Btn b=adj_btn(&kBtns[i]);
    if(b.bit&(B_UP|B_DOWN|B_LEFT|B_RIGHT))continue; /* dpad handled below */
    int pad=(b.bit==B_SELECT||b.bit==B_START)?5:2;
    if(in_rect(x,y,b.x-pad,b.y-pad,b.w+2*pad,b.h+2*pad)){
      if(b.action)*action=b.action; else *mask=b.bit;
      return 1;
    }
  }
  clamp_pos(G_FACE);
  int best=-1; long bestd=19L*19L;
  for(size_t i=0;i<4;i++){long dx=x-(kFace[i].x+g_pos[G_FACE][0]),
      dy=y-(kFace[i].y+g_pos[G_FACE][1]),d=dx*dx+dy*dy;
    if(d<bestd){bestd=d;best=(int)i;}}
  if(best>=0){*mask=kFace[best].bit;return 1;}
  clamp_pos(G_DPAD);
  int dx=x-(46+g_pos[G_DPAD][0]), dy=y-(107+g_pos[G_DPAD][1]);
  if(dx>=-34&&dx<=34&&dy>=-34&&dy<=34){
    uint16_t m=0;
    if(dy<-8)m|=B_UP; else if(dy>8)m|=B_DOWN;
    if(dx<-8)m|=B_LEFT; else if(dx>8)m|=B_RIGHT;
    if(m&&((dx>=-13&&dx<=13)||(dy>=-13&&dy<=13)||
           (dx*dx+dy*dy<=34*34))){*mask=m;return 1;}
  }
  return 0;
}
static void press_at(int64_t id,int x,int y){
  if(x>=CX&&x<RX)return; /* gameplay: never a control */
  for(int j=0;j<16;j++)if(g_pointers[j].id==id)return; /* duplicate event */
  if(g_mode==MODE_EDIT){
    if(in_rect(x,y,4,2,85,24)){g_mode=MODE_SETTINGS;save_settings();return;}
    if(in_rect(x,y,397,2,85,24)){memset(g_pos,0,sizeof g_pos);save_settings();
      if(g_set.button_haptics)SmwHaptic(1);return;}
    int g=group_at(x,y);
    if(g>=0){g_drag.id=id;g_drag.group=g;
      g_drag.dx=x-g_pos[g][0];g_drag.dy=y-g_pos[g][1];
      if(g_set.button_haptics)SmwHaptic(1);}
    return;
  }
  if(g_mode!=MODE_CONTROLS){
    /* BACK hit area matches the drawn button on each sidebar. Tapping it
     * closes to controls only; the CHEAT/SET button underneath must not
     * re-fire from the same tap (synthetic mouse events are filtered in
     * SmwHandleEvent, which was the double-fire root cause). */
    if(in_rect(x,y,4,2,85,24)||in_rect(x,y,397,2,85,24)){
      g_mode=MODE_CONTROLS;
      boot_log("[ui] menu closed via BACK");
      if(g_set.button_haptics)SmwHaptic(1);
      return;}
    int idx=menu_item_at(x,y,g_mode==MODE_CHEATS?NCHEATS:NSETTINGS);
    if(g_mode==MODE_SETTINGS&&idx==SET_OPACITY){
      g_slider_id=id;opacity_from_x(x);save_settings();return;}
    if(idx>=0){g_flash_menu_mode=g_mode;g_flash_menu_idx=idx;
      g_flash_menu_frames=8;if(g_mode==MODE_CHEATS)cheat_press(idx);else menu_press(idx);}
    return;
  }
  uint16_t mask;int action;
  if(!control_at(x,y,&mask,&action))return;
  if(action==1){g_flash_action=1;g_flash_frames=8;g_mode=MODE_CHEATS;
    boot_log("[ui] CHEAT popup opened");
    if(g_set.button_haptics)SmwHaptic(1);return;}
  if(action==2){g_flash_action=2;g_flash_frames=8;g_mode=MODE_SETTINGS;
    if(g_set.button_haptics)SmwHaptic(1);return;}
  if(action==4){g_flash_action=4;g_flash_frames=8;
    g_touch_seat=(g_touch_seat+1)%2;save_settings();
    if(g_set.button_haptics)SmwHaptic(1);return;}
  for(int j=0;j<16;j++)if(g_pointers[j].id==-2){
    g_pointers[j].id=id;g_pointers[j].bit=mask;
    g_pointers[j].seat=g_touch_seat;break;}
  recompute_bits();
  if(g_set.button_haptics)SmwHaptic(1);
}
static void motion_at(int64_t id,int x,int y){
  if(g_slider_id==id&&g_mode==MODE_SETTINGS){opacity_from_x(x);return;}
  if(g_mode==MODE_EDIT){
    if(g_drag.id!=id)return;
    int g=g_drag.group;
    g_pos[g][0]=x-g_drag.dx; g_pos[g][1]=y-g_drag.dy; clamp_pos(g);
    return;
  }
  if(g_mode!=MODE_CONTROLS||!g_set.swipe)return; /* swipe setting, default on */
  for(int j=0;j<16;j++)if(g_pointers[j].id==id){
    uint16_t mask;int action;
    if(control_at(x,y,&mask,&action)&&mask&&mask!=g_pointers[j].bit){
      g_pointers[j].bit=mask;recompute_bits();
      if(g_set.button_haptics)SmwHaptic(1);
    }
    return;
  }
}
static void release_id(int64_t id){
  if(g_drag.id==id){g_drag.id=-2;g_drag.group=-1;save_settings();}
  if(g_slider_id==id){g_slider_id=-2;save_settings();}
  for(int j=0;j<16;j++)if(g_pointers[j].id==id)g_pointers[j].id=-2;
  recompute_bits();
}
static void to_frame(double nx,double ny,int *x,int *y){
  /* tfinger coords are normalized to the window; the present surface
   * fills the whole drawable (SmwComputeViewport), so window aspect is
   * the only transform. Use pixel size when available (same aspect,
   * immune to point/pixel confusion), clamp to the window. */
  int ww=FW,wh=FH;
  if(g_window){
#if SNESRECOMP_SDL3
    if(!SDL_GetWindowSizeInPixels(g_window,&ww,&wh)||ww<=0||wh<=0)
      SDL_GetWindowSize(g_window,&ww,&wh);
#else
    SDL_GetWindowSize(g_window,&ww,&wh);
#endif
  }
  if(ww<=0||wh<=0){ww=FW;wh=FH;}
  if(nx<0)nx=0; if(nx>1)nx=1; if(ny<0)ny=0; if(ny>1)ny=1;
  double lw=(double)FH*ww/wh, lcx,lrx,loff,lscale,roff,rscale;
  layout_for(lw,&lcx,&lrx,&loff,&lscale,&roff,&rscale);
  double ax=nx*lw;
  double dx=ax<lcx?(ax-loff)/lscale:(ax<lrx?CX+(ax-lcx):RX+(ax-roff)/rscale);
  *x=(int)floor(dx); *y=(int)floor(ny*FH);
}
int SmwHandleEvent(const SDL_Event *e){
  if(!SmwSidebarEnabled())return 0;
  int x,y;
  switch(e->type){
  case SDL_FINGERDOWN: to_frame(e->tfinger.x,e->tfinger.y,&x,&y);
    press_at((int64_t)e->tfinger.fingerID+1000,x,y); return 1;
  case SDL_FINGERUP: release_id((int64_t)e->tfinger.fingerID+1000); return 1;
  case SDL_FINGERMOTION: to_frame(e->tfinger.x,e->tfinger.y,&x,&y);
    motion_at((int64_t)e->tfinger.fingerID+1000,x,y); return 1;
  /* SDL synthesizes mouse events from touch by default. Handling both
   * double-fired every tap: SET opened then the synthetic click hit
   * BACK and closed it, BACK reopened CHEAT/SET underneath, menu
   * toggles flipped twice. Real mouse only below. */
  case SDL_MOUSEBUTTONDOWN:
    if(e->button.which==SDL_TOUCH_MOUSEID)return 1;
    if(e->button.button==SDL_BUTTON_LEFT){
      int ww=FW,wh=FH; if(g_window)SDL_GetWindowSize(g_window,&ww,&wh);
      if(ww<=0||wh<=0){ww=FW;wh=FH;}
      to_frame((double)e->button.x/ww,(double)e->button.y/wh,&x,&y);
      if(x<CX||x>=RX){press_at(-1,x,y);return 1;} } return 0;
  case SDL_MOUSEBUTTONUP:
    if(e->button.which==SDL_TOUCH_MOUSEID)return 1;
    release_id(-1); return 0;
  case SDL_MOUSEMOTION:
    if(e->motion.which==SDL_TOUCH_MOUSEID)return 1;
    if(e->motion.state&SDL_BUTTON_LMASK){
      int ww=FW,wh=FH; if(g_window)SDL_GetWindowSize(g_window,&ww,&wh);
      if(ww<=0||wh<=0){ww=FW;wh=FH;}
      to_frame((double)e->motion.x/ww,(double)e->motion.y/wh,&x,&y);
      motion_at(-1,x,y); return 1; } return 0;
  default: return 0;
  }
}
bool SmwFrameBegin(uint32_t *inputs){
  { static int fb_frames; fb_frames++;
    if(fb_frames==1)boot_log("[boot] first frame");
    /* Test harness: SMW_TEST_TOUCH=1 taps CHEAT (frame 60) then BACK
     * (frame 120) through the real press_at path and logs the mode. */
    if(getenv("SMW_TEST_TOUCH")){
      if(fb_frames==60){press_at(-99,46,13);
        boot_log(g_mode==MODE_CHEATS?"[test] CHEAT tap -> popup open"
                                   :"[test] CHEAT tap FAILED");}
      if(fb_frames==120){press_at(-98,46,13);
        boot_log(g_mode==MODE_CONTROLS?"[test] BACK tap -> controls"
                                      :"[test] BACK tap FAILED");}
    } }
  if(g_flash_frames>0)g_flash_frames--;
  if(g_flash_menu_frames>0)g_flash_menu_frames--;
  /* Super Mario World 2P: Mario and Luigi alternate turns (host
   * routes controllers/keyboard to both seats, num_players=2); the
   * touch seat is folded into *inputs below. */
  if(!SmwSidebarEnabled())return true;
  uint32_t in=*inputs;
  in|=(uint32_t)g_touch_bits[0]|((uint32_t)g_touch_bits[1]<<12);
  if(g_set.button_haptics && (in&0xffffffu) && !(g_prev_inputs&0xffffffu))SmwHaptic(1);
  g_prev_inputs=in;
  *inputs=in;
  return true;
}
void SmwFrameEnd(void){
  /* Hit haptics: heavy impact when powerup drops or a life is lost
   * (addresses $0019/$0DBE, SMWCentral RAM map). */
  { static int prev_power=-1, prev_lives=-1;
    int power=g_ram[0x0019], lives=g_ram[0x0dbe];
    if(g_set.hit_haptics&&prev_power>=0&&
       (power<prev_power||(prev_lives>0&&lives<prev_lives)))SmwHaptic(2);
    prev_power=power; prev_lives=lives;
  }
  /* Cheat pokes apply every frame only for verified addresses. */
  for(int i=0;i<NCHEATS;i++)if(g_cheat_on[i]&&kCheatVerified[i]){
    /* PLAY AS LUIGI: poking $0DB3 during title/file-select wedges the
     * title demo (verified live); apply only once in game (map/level). */
    if(i==10&&g_ram[0x100]<0x0b)continue;
    for(int j=0;j<kCheatPokes[i].n;j++){
      int a=kCheatPokes[i].p[j].addr;
      if(a>=0&&a<0x20000)g_ram[a]=kCheatPokes[i].p[j].value;
    } }
  /* Battery SRAM (2 KiB save files): the host writes it on clean exit,
   * but iOS can kill the app without one. Flush atomically (runtime
   * tmp+rename with one .bak revision) whenever SRAM changed, checked
   * every ~5 seconds, so an in-game save survives a kill. */
  static int frame_count; static uint32_t last_hash; static int hash_valid;
  static int total_frames; total_frames++;
  /* Test-only harness hooks (env-gated, inert in normal play):
   * SMW_TEST_SRAM_POKE=1 writes a marker into SRAM tail at frame 120;
   * SMW_TEST_SRAM_CHECK=1 prints whether the marker survived relaunch;
   * SMW_DUMP_RAM=<path> dumps WRAM every 600 frames for cheat-address
   * verification against the real game state. */
  { static int test_done;
    if(!test_done&&total_frames>=120){ test_done=1;
      if(getenv("SMW_TEST_SRAM_POKE")&&g_sram&&g_sram_size>=0x800)
        memcpy(g_sram+0x7F0,"SMW-SAVE-TEST!",14);
      if(getenv("SMW_TEST_SRAM_CHECK")&&g_sram&&g_sram_size>=0x800)
        printf("[smw-test] sram marker %s\n",
          !memcmp(g_sram+0x7F0,"SMW-SAVE-TEST!",14)?"PRESENT":"ABSENT");
    }
    const char *trace=getenv("SMW_TRACE_RAM");
    if(trace&&total_frames%30==0){
      FILE *f=fopen(trace,"a");
      if(f){ fprintf(f,"%d mode=%02x pow=%d star=%02x ifr=%02x lives=%d coins=%d char=%d yoshi=%d time=%d%d%d x=%02x%02x\n",
        total_frames,g_ram[0x100],g_ram[0x19],g_ram[0x1490],g_ram[0x1497],
        g_ram[0xdbe],g_ram[0xdbf],g_ram[0xdb3],g_ram[0xdc1],
        g_ram[0xf31],g_ram[0xf32],g_ram[0xf33],g_ram[0x95],g_ram[0x94]);
        fclose(f); }
    }
    const char *dump=getenv("SMW_DUMP_RAM");
    const char *dumpf=getenv("SMW_DUMP_RAM_FRAME");
    if(dump&&(dumpf?total_frames==atoi(dumpf):total_frames%600==0)){
      FILE *f=fopen(dump,"wb");
      if(f){fwrite(g_ram,1,0x20000,f);fclose(f);}
    }
  }
  if(g_sram&&g_sram_size>0){
    if(!hash_valid){ /* baseline from frame 1, before any in-game save */
      uint32_t h=2166136261u;
      for(int i=0;i<g_sram_size;i++){h^=g_sram[i];h*=16777619u;}
      hash_valid=1;last_hash=h;
    }else if(++frame_count>=300){
      frame_count=0;
      uint32_t h=2166136261u;
      for(int i=0;i<g_sram_size;i++){h^=g_sram[i];h*=16777619u;}
      if(h!=last_hash){last_hash=h;RtlTryWriteSram();}
    }
  }
}
/* ---- SNES controller plastic rendering (sidebars only, smooth SDF) ---- */
/* Shell palette: light SNES white-grey, or dark grey in dark mode. */
static int darkish(void){return g_set.style!=STYLE_WHITE;} /* dark shell or none/black */
static uint32_t shell_top(void){return g_set.style==STYLE_NONE?0xff000000:(darkish()?0xff4b4b54:0xffdcdce0);}
static uint32_t shell_bot(void){return g_set.style==STYLE_NONE?0xff000000:(darkish()?0xff2e2e35:0xffa9a9b0);}
static uint32_t label_col(void){return darkish()?0xffd8d8de:0xff3c3c44;}
/* Full-bleed shell: fills its whole sidebar rect edge to edge (screen
 * edge, top, bottom, and flush against the gameplay) — no black border,
 * no inset, no rounded outer corners. Drawn in actual logical coords. */
static void shell_actual(double x0,double x1){
  int px0=(int)floor(x0*CV.s), px1=(int)ceil(x1*CV.s);
  if(px0<0)px0=0; if(px1>CV.w)px1=CV.w;
  for(int j=0;j<CV.h;j++){
    double t=CV.h>1?(double)j/(CV.h-1):0;
    uint32_t c=mixc(shell_top(),shell_bot(),(int)(t*255));
    uint32_t *row=(uint32_t*)(CV.d+(size_t)j*CV.pitch);
    for(int i=px0;i<px1;i++)row[i]=c;
  }
  /* molded seam flush against gameplay + case screws near outer corners */
  double seam=(x0<=0)?x1-0.8:x0+0.8;
  int sx=(int)lround(seam*CV.s);
  if(sx>=0&&sx<CV.w)for(int j=0;j<CV.h;j++)
    blend_px(sx,j,darkish()?0xff17171c:0xff7c7c84,0.55);
  double cx=(x0<=0)?x0+10:x1-10;
  const double cys[1]={FH-12};
  for(int k=0;k<1;k++){
    int bx0=(int)floor((cx-5)*CV.s),bx1=(int)ceil((cx+5)*CV.s);
    int by0=(int)floor((cys[k]-5)*CV.s),by1=(int)ceil((cys[k]+5)*CV.s);
    for(int j=by0;j<by1;j++)for(int i=bx0;i<bx1;i++){
      double dx=(i+0.5)/CV.s-cx, dy=(j+0.5)/CV.s-cys[k];
      double rr=sqrt(dx*dx+dy*dy);
      blend_px(i,j,darkish()?0xff26262d:0xff8f8f97,coverage(rr-4.2));
      blend_px(i,j,darkish()?0xff3d3d46:0xffc2c2c8,coverage(rr-3.2));
    }
    /* cross slot, actual coords */
    for(int j=by0;j<by1;j++)for(int i=bx0;i<bx1;i++){
      double dx=fabs((i+0.5)/CV.s-cx), dy=fabs((j+0.5)/CV.s-cys[k]);
      if((dx<2&&dy<0.55)||(dy<2&&dx<0.55))
        blend_px(i,j,darkish()?0xff141419:0xff66666e,0.9);
    }
  }
}
static void shells(void){ if(g_set.style==STYLE_NONE)return; /* black bars, buttons only */
  shell_actual(0,CV.lcx); shell_actual(CV.lrx,CV.lw); }
static void func_button(const Btn *b,const char *label){
  int pressed=g_flash_frames>0&&g_flash_action==b->action;
  double y=b->y+1+(pressed?1.5:0);
  fill_rrect(b->x+5,y,b->w-10,b->h-2,7,
             pressed?0xff8657c2:0xff55555f,pressed?0xff4e2b7e:0xff2b2b32,
             pressed,!pressed);
  text_cc_fit(b->x+b->w/2.0,y+(b->h-2)/2.0,label,1.5,b->w-16,0xffffffff);
}
static void shoulder(const Btn *b,int held){
  double y=b->y+(held?2:0);
  uint32_t stop=darkish()?(held?0xff3a3a42:0xff55555f):(held?0xffa8a8af:0xffd2d2d7);
  uint32_t sbot=darkish()?(held?0xff26262d:0xff38383f):(held?0xff82828a:0xffa2a2a9);
  fill_rrect(b->x+2,y,b->w-4,b->h-2,7,stop,sbot,held,!held);
  stroke_segment(b->x+9,y+b->h-5,b->x+b->w-9,y+b->h-5,1,
                 darkish()?0xff1d1d23:0xff7c7c84);
  text_cc(b->x+b->w/2.0,y+(b->h-2)/2.0,b->label,2,label_col());
}
static double sdf_cross(double px,double py,double cx,double cy,double hw,double ext,double r){
  double v=sdf_rrect(px,py,cx-hw,cy-ext,2*hw,2*ext,r);
  double h=sdf_rrect(px,py,cx-ext,cy-hw,2*ext,2*hw,r);
  return v<h?v:h; }
static double edge_dist(double px,double py,double x1,double y1,double x2,double y2){
  double vx=x2-x1,vy=y2-y1,len=sqrt(vx*vx+vy*vy);
  return len>0?((px-x1)*vy-(py-y1)*vx)/len:0; }
static void fill_triangle(double x1,double y1,double x2,double y2,
                          double x3,double y3,uint32_t c){
  double mnx=fmin(x1,fmin(x2,x3)),mxx=fmax(x1,fmax(x2,x3));
  double mny=fmin(y1,fmin(y2,y3)),mxy=fmax(y1,fmax(y2,y3));
  int bx0,by0,bx1,by1; bbox(mnx,mny,mxx-mnx,mxy-mny,&bx0,&by0,&bx1,&by1);
  double area=edge_dist(x3,y3,x1,y1,x2,y2);
  for(int j=by0;j<by1;j++)for(int i=bx0;i<bx1;i++){
    double px=design_x(i),py=(j+0.5)/CV.s;
    double d1=edge_dist(px,py,x1,y1,x2,y2);
    double d2=edge_dist(px,py,x2,y2,x3,y3);
    double d3=edge_dist(px,py,x3,y3,x1,y1);
    double dist=area<0?fmax(d1,fmax(d2,d3)):-fmin(d1,fmin(d2,d3));
    blend_px(i,j,c,coverage(dist));
  }
}
static void dpad(void){
  clamp_pos(G_DPAD);
  const double cx=46+g_pos[G_DPAD][0],cy=107+g_pos[G_DPAD][1];
  int x0,y0,x1,y1;
  if(g_set.style!=STYLE_NONE){
  /* circular recess dish */
  bbox(cx-38,cy-38,76,76,&x0,&y0,&x1,&y1);
  for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
    double px=design_x(i), py=(j+0.5)/CV.s;
    double dx=px-cx, dy=py-cy, rr=sqrt(dx*dx+dy*dy);
    double a=coverage(rr-37); if(a<=0)continue;
    uint32_t c=darkish()?mixc(0xff33333b,0xff45454e,(int)(clamp01((dy/37+1)/2)*255)):mixc(0xff9d9da4,0xffc8c8ce,(int)(clamp01((dy/37+1)/2)*255));
    if(rr>33) c=mixc(c,dy<0?0xff5f5f68:0xffffffff,(int)(clamp01((rr-33)/4)*80));
    blend_px(i,j,c,a);
  }
  } /* end dish (skipped in None style: floating cross only) */
  /* Tilt, don't highlight: the whole cross pivots toward the pressed
   * direction — pressed arm sinks into the dish (darker, shadow closes
   * on that side), opposite arm lifts (lighter, shadow opens). */
  uint16_t bits=g_touch_bits[g_touch_seat];
  double tx=((bits&B_RIGHT)?1:0)-((bits&B_LEFT)?1:0);
  double ty=((bits&B_DOWN)?1:0)-((bits&B_UP)?1:0);
  double tl=sqrt(tx*tx+ty*ty); if(tl>0){tx/=tl;ty/=tl;}
  const double kx=cx+tx*1.8, ky=cy+ty*1.8; /* pivot shift */
  for(int pass=0;pass<2;pass++){
    double ox=pass?0:-tx*1.5, oy=pass?0:2-ty*1.5;
    bbox(kx-34+ox,ky-34+oy,68,68,&x0,&y0,&x1,&y1);
    for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
      double px=design_x(i), py=(j+0.5)/CV.s;
      double dist=sdf_cross(px-ox,py-oy,kx,ky,11,31,3);
      double a=coverage(dist); if(a<=0)continue;
      if(!pass){ blend_px(i,j,0xff55555e,a*0.45); continue; }
      /* height shading along tilt axis: sunk side dark, lifted side light */
      double along=((px-cx)*tx+(py-cy)*ty)/31.0; /* -1..1 toward press */
      uint32_t c=mixc(0xff484850,0xff222228,
                      (int)(clamp01((py-(cy-31))/62)*255));
      if(tl>0){
        c=mixc(c,0xff000000,(int)(clamp01(along)*95));
        c=mixc(c,0xffffffff,(int)(clamp01(-along)*55));
      }
      if(dist>-1.6){ /* bevel light upper-left, shade lower-right */
        double e=1e-3;
        double gx=sdf_cross(px+e,py,kx,ky,11,31,3)-sdf_cross(px-e,py,kx,ky,11,31,3);
        double gy=sdf_cross(px,py+e,kx,ky,11,31,3)-sdf_cross(px,py-e,kx,ky,11,31,3);
        double gl=sqrt(gx*gx+gy*gy); if(gl>0){gx/=gl;gy/=gl;}
        double light=clamp01((-gx-gy)*0.5+0.5);
        double band=clamp01(1+dist/1.6);
        c=mixc(c,0xffffffff,(int)(band*light*85));
        c=mixc(c,0xff000000,(int)(band*(1-light)*80));
      }
      blend_px(i,j,c,a);
    }
  }
  /* pivot dimple + arrow markers ride the tilt */
  fill_circle(kx,ky,6,0xff2b2b33,0xff3d3d46);
  fill_circle(kx,ky-0.7,4,0xff22222a,0xff33333c);
  fill_triangle(kx,ky-27,kx-5,ky-18,kx+5,ky-18,0xff17171d);
  fill_triangle(kx,ky+27,kx-5,ky+18,kx+5,ky+18,0xff17171d);
  fill_triangle(kx-27,ky,kx-18,ky-5,kx-18,ky+5,0xff17171d);
  fill_triangle(kx+27,ky,kx+18,ky-5,kx+18,ky+5,0xff17171d);
}
/* Face button: concave lavender dish (X/Y), convex purple dome (A/B). */
/* Same smooth shapes in both pad styles; only colors change.
 * US: concave lavender X/Y, convex purple A/B.
 * PAL/Japan: X blue, A red, Y green, B yellow. */
static void face_button(double cx,double cy,int concave,int held,const char *label){
  fill_circle(cx,cy+2,17.5,0xff1d1d23,0xff1d1d23);
  fill_circle(cx,cy,17.5,0xff34343e,0xff23232b);
  double by=cy+(held?2.2:0);
  int x0,y0,x1,y1; bbox(cx-16,by-16,32,32,&x0,&y0,&x1,&y1);
  for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
    double px=design_x(i), py=(j+0.5)/CV.s;
    double dx=px-cx, dy=py-by, rr=sqrt(dx*dx+dy*dy);
    double a=coverage(rr-15); if(a<=0)continue;
    uint32_t c,top,bot,deep,hi;
    if(g_set.pad==PAD_PAL){
      switch(label[0]){
      case 'X': top=0xff5b8fe0;bot=0xff2b56b0;deep=0xff17336e;hi=0xffbcd4f7;break;
      case 'A': top=0xffe05b5b;bot=0xffb02b2b;deep=0xff6e1717;hi=0xfff7bcbc;break;
      case 'Y': top=0xff4fbf6a;bot=0xff228544;deep=0xff14532a;hi=0xffbce8c6;break;
      default:  top=0xfff7cf4a;bot=0xffd99e16;deep=0xff8a5f08;hi=0xfffbe9a8;break; /* B yellow */
      }
    } else if(concave){ top=0xffd3c6ec;bot=0xffa58fd0;deep=0xff7e63b4;hi=0xffffffff; }
    else { top=0xff8657c2;bot=0xff4e2b7e;deep=0xff2a1548;hi=0xffc4a6ea; }
    if(concave){
      c=mixc(top,bot,(int)(clamp01((dy/15+1)/2)*255));
      double dish=clamp01(1-rr/11);
      c=mixc(c,deep,(int)(dish*dish*120));
      double cres=clamp01(1-fabs(rr-10.5)/3)*clamp01((dy-2)/8);
      c=mixc(c,0xffffffff,(int)(cres*75));
      if(dy<-9)c=mixc(c,0xffffffff,(int)(clamp01((-dy-9)/6)*55));
    } else {
      c=mixc(top,bot,(int)(clamp01((dy/15+1)/2)*255));
      double hx=dx+5, hy=dy+6, hd=sqrt(hx*hx+hy*hy);
      c=mixc(c,hi,(int)(clamp01(1-hd/11)*150));
      if(dy>9)c=mixc(c,deep,(int)(clamp01((dy-9)/6)*85));
    }
    if(rr>13.6)c=mixc(c,0xff000000,(int)(clamp01((rr-13.6)/1.4)*75));
    if(held)c=mixc(c,0xff000000,85);
    blend_px(i,j,c,a);
  }
  text_cc(cx,by,label,2,
    g_set.pad==PAD_PAL?(label[0]=='B'?0xff5c3d05:0xffffffff)
                      :(concave?0xff4a3570:0xffe9defc));
}
/* Angled dark-rubber capsule pill (Select/Start), label above on shell. */
static void pill(const Btn *b,int held){
  const double cx=b->x+b->w/2.0, cy=b->y+b->h/2.0+3;
  text_cc(cx,b->y-4,b->label,1.2,label_col());
  int x0,y0,x1,y1; bbox(cx-29,cy-15,58,30,&x0,&y0,&x1,&y1);
  for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
    double px=design_x(i), py=(j+0.5)/CV.s;
    double dx=px-cx, dy=py-cy-(held?1.6:0);
    double u=dx*0.951-dy*0.309, v=dx*0.309+dy*0.951;
    double ex=u>14?u-14:(u<-14?u+14:0);
    double dist=sqrt(ex*ex+v*v)-6.5;
    double a=coverage(dist); if(a<=0)continue;
    uint32_t c=mixc(0xff52525c,0xff24242c,(int)(clamp01((v/6.5+1)/2)*255));
    if(v<-3)c=mixc(c,0xffffffff,(int)(clamp01((-v-3)/3.5)*75));
    if(v>3)c=mixc(c,0xff000000,(int)(clamp01((v-3)/3.5)*75));
    if(held)c=mixc(c,0xff000000,85);
    blend_px(i,j,c,a);
  }
}
static void back_button(double rx){
  /* Visible BACK / Cancel, both sidebars, closes cheats/settings. */
  fill_rrect(rx+5,4,77,20,8,0xff55555f,0xff2b2b32,0,1);
  text_cc(rx+43.5,14,"BACK",1.7,0xffffffff);
}
static void draw_menu(int mode){
  int count=mode==MODE_CHEATS?NCHEATS:NSETTINGS, half=(count+1)/2;
  shells();
  CV.alpha=g_set.opacity/100.0;
  back_button(2); back_button(RX+2);
  for(int i=0;i<count;i++){
    int rx=i<half?4:RX+4, ry=30+(i%half)*20;
    int on=mode==MODE_CHEATS?g_cheat_on[i]:(setting_ptr(i)?*setting_ptr(i):(i==SET_SEAT?g_touch_seat>0:(i==SET_LOCAL2P?1:0)));
    int flash=g_flash_menu_frames>0&&g_flash_menu_mode==mode&&
              g_flash_menu_idx==i;
    double iy=ry+(flash?1.5:0);
    if(on)fill_rrect(rx+4,iy,77,17,7,0xff8657c2,0xff4e2b7e,flash,!flash);
    else if(darkish())fill_rrect(rx+4,iy,77,17,7,0xff55555f,0xff38383f,flash,!flash);
    else fill_rrect(rx+4,iy,77,17,7,0xffe2e2e6,0xffb2b2b9,flash,!flash);
    char label[32];
    if(mode==MODE_CHEATS)
      snprintf(label,sizeof label,"%s",kCheats[i]);
    else if(i==SET_SIDEBAR)
      snprintf(label,sizeof label,"SIDE:%s",
        g_set.style==STYLE_WHITE?"WHITE":g_set.style==STYLE_DARK?"DARK":"NONE");
    else if(i==SET_PAD)
      snprintf(label,sizeof label,"PAD:%s",g_set.pad==PAD_PAL?"PAL":"US");
    else if(i==SET_OPACITY)
      snprintf(label,sizeof label,"OPACITY %d",g_set.opacity);
    else snprintf(label,sizeof label,"%s",kSettings[i]);
    text_cc_fit(rx+42.5,iy+(mode==MODE_SETTINGS&&i==SET_OPACITY?5.5:8.5),
            label,1.25,71,on?0xffffffff:(darkish()?0xffe2e2e8:0xff33333b));
    if(mode==MODE_SETTINGS&&i==SET_OPACITY){ /* slider track + knob */
      double tx=rx+8, tw=61, ty=iy+12.5;
      stroke_segment(tx,ty,tx+tw,ty,2.2,darkish()?0xff2b2b32:0xff8f8f97);
      double t=(g_set.opacity-20)/80.0;
      stroke_segment(tx,ty,tx+tw*t,ty,2.2,0xffa58fd0);
      fill_circle(tx+tw*t,ty,3.6,0xffd3c6ec,0xff8657c2);
    }
  }
  CV.alpha=1;
}
static void draw_edit_bar(void){
  /* DONE / RESET fixed top buttons while dragging controls */
  CV.alpha=g_set.opacity/100.0;
  fill_rrect(9,4,77,20,8,0xff8657c2,0xff4e2b7e,0,1);
  text_cc(47.5,14,"DONE",1.7,0xffffffff);
  fill_rrect(402,4,77,20,8,0xff55555f,0xff2b2b32,0,1);
  text_cc(RX+43.5,14,"RESET",1.7,0xffffffff);
  /* dashed-ish outline around each draggable group */
  for(int g=0;g<NGROUPS;g++){ clamp_pos(g);
    double x=kGroups[g].x+g_pos[g][0], y=kGroups[g].y+g_pos[g][1];
    double w=kGroups[g].w, h=kGroups[g].h;
    for(double t=0;t<w;t+=6){
      stroke_segment(x+t,y,x+fmin(t+3,w),y,1,0xff00ff66);
      stroke_segment(x+t,y+h,x+fmin(t+3,w),y+h,1,0xff00ff66); }
    for(double t=0;t<h;t+=6){
      stroke_segment(x,y+t,x,y+fmin(t+3,h),1,0xff00ff66);
      stroke_segment(x+w,y+t,x+w,y+fmin(t+3,h),1,0xff00ff66); }
  }
  CV.alpha=1;
}
/* Hi-res (Mode 5/6 / pseudo-hires) sub-screen dots for the current field,
 * set by the present/draw hooks. Super Mario World's menus and dialogue are
 * hi-res: without interleaving the sub dots every glyph loses half its
 * columns and the text reads garbled. NULL = ordinary 256-column field. */
static const uint8_t *g_hires_sub; static size_t g_hires_pitch;
static const uint8_t *g_hires_lines;
static size_t g_field_pitch=256*4;
static void compose(uint8_t *dst,size_t pitch,const uint8_t *field,int scale,int width){
  CV.d=dst; CV.pitch=pitch; CV.s=scale; CV.w=width; CV.h=FH*scale; CV.alpha=1;
  CV.lw=(double)width/scale;
  layout_for(CV.lw,&CV.lcx,&CV.lrx,&CV.loff,&CV.lscale,&CV.roff,&CV.rscale);
  /* Whole surface starts as shell (white / dark grey), never black. */
  for(int y=0;y<CV.h;y++){
    uint32_t c=mixc(shell_top(),shell_bot(),
                    (int)((CV.h>1?(double)y/(CV.h-1):0)*255));
    uint32_t *row=(uint32_t*)(dst+(size_t)y*pitch);
    for(int x=0;x<CV.w;x++)row[x]=c;
  }
  /* Center gameplay: 256x224 -> 299x224 logical (exact 4:3), nearest
   * neighbor at present scale. Sidebar drawing never writes this rect. */
  for(int y=0;y<CV.h;y++){
    int ly=y/scale;
    const uint32_t *src=(const uint32_t*)(field+(size_t)ly*g_field_pitch);
    const uint32_t *sub=(g_hires_sub&&g_hires_lines&&g_hires_lines[(ly+1)%240])
      ?(const uint32_t*)(g_hires_sub+(size_t)ly*g_hires_pitch):src;
    uint32_t *row=(uint32_t*)(dst+(size_t)y*pitch);
    for(int x=0;x<CW*scale;x++){
      int lx=x/scale;
      /* Sample physical dots: 512 across the center when hi-res (even dot
       * = sub screen, odd = main), else the plain 256 columns. */
      int dot=lx*512/CW;
      uint32_t c=(dot&1)?src[dot/2]:sub[dot/2];
      if(g_set.crt){
        unsigned r=(c>>16)&255,g=(c>>8)&255,b=c&255;
        if(ly%2){r=r*3/4;g=g*3/4;b=b*3/4;}
        if(lx%3==0)r=r*7/8; else if(lx%3==1)g=g*7/8; else b=b*7/8;
        c=0xff000000|(r<<16)|(g<<8)|b;
      }
      row[(int)lround(CV.lcx*scale)+x]=c;
    }
  }
  if(g_mode==MODE_CHEATS||g_mode==MODE_SETTINGS){draw_menu(g_mode);return;}
  shells();
  CV.alpha=g_set.opacity/100.0; /* customizable button opacity */
  if(g_set.style!=STYLE_NONE)
    for(int i=0;i<3;i++)
      stroke_segment(18,193+i*6,74,193+i*6,2,darkish()?0xff26262d:0xff9a9aa1);
  for(size_t i=0;i<sizeof kBtns/sizeof kBtns[0];i++){Btn ab=adj_btn(&kBtns[i]);const Btn *b=&ab;
    int held=b->bit&&(g_touch_bits[g_touch_seat]&b->bit);
    if(b->action==1||b->action==2)func_button(b,b->label);
    else if(b->action==4)func_button(b,g_touch_seat?"TOUCH P2":"TOUCH P1");
    else if(b->bit==B_L||b->bit==B_R)shoulder(b,held);
    else if(b->bit==B_SELECT||b->bit==B_START)pill(b,held);
  }
  dpad();
  clamp_pos(G_FACE);
  double fcx=439+g_pos[G_FACE][0], fcy=98+g_pos[G_FACE][1];
  /* dark circular disc behind face buttons, like the real pad
   * (skipped in None style: floating buttons only) */
  if(g_set.style!=STYLE_NONE){
    int x0,y0,x1,y1; bbox(fcx-44,fcy-44,88,88,&x0,&y0,&x1,&y1);
    for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
      double px=design_x(i), py=(j+0.5)/CV.s;
      double dx=px-fcx, dy=py-fcy, rr=sqrt(dx*dx+dy*dy);
      double a=coverage(rr-43); if(a<=0)continue;
      uint32_t c=mixc(0xff5c5c66,0xff3a3a43,(int)(clamp01((dy/43+1)/2)*255));
      if(rr>40)c=mixc(c,dy<0?0xffffffff:0xff000000,(int)(clamp01((rr-40)/3)*55));
      blend_px(i,j,c,a);
    }
  }
  for(size_t i=0;i<4;i++){
    int held=g_touch_bits[g_touch_seat]&kFace[i].bit;
    face_button(kFace[i].x+g_pos[G_FACE][0],kFace[i].y+g_pos[G_FACE][1],
                i<2,held,kFace[i].label);
  }
  CV.alpha=1;
  if(g_mode==MODE_EDIT)draw_edit_bar();
}
int SmwDrawFrame(uint8_t *dst,size_t pitch,const uint8_t *field,int fw,int fh,double alpha){
  (void)alpha;
  if(!SmwSidebarEnabled()||fh!=FH||fw<CW+40)return 0;
  g_hires_sub=NULL;g_hires_lines=NULL;g_field_pitch=256*4;
  compose(dst,pitch,field,1,fw);
  return 1;
}
/* Hi-res field: dst is 2*frame_w physical dots wide. Compose at scale 2
 * (sidebars stay smooth, center interleaves sub/main dots). Registering
 * this hook is also what makes the host bind the PPU hi-res surface, which
 * SmwPresentFrame then reads for the full-bleed iOS presentation. */
int SmwDrawHiresFrame(uint8_t *dst,size_t pitch,const SnesHiresField *field,
                      int fw,int fh,double alpha){
  (void)alpha;
  if(!SmwSidebarEnabled()||!field||fh!=FH||fw<CW+40)return 0;
  g_hires_sub=field->sub_pixels;g_hires_pitch=field->sub_pitch;
  g_hires_lines=field->lines;
  g_field_pitch=field->main_pitch;
  compose(dst,pitch,field->main_pixels,2,fw*2);
  g_hires_sub=NULL;g_hires_lines=NULL;g_field_pitch=256*4;
  return 1;
}
/* High-resolution full-bleed presentation: surface matches the drawable
 * aspect (shell fills every edge, no black borders), sidebar shapes
 * rasterize smooth at up to 4x, center stays exact 4:3 gameplay. */
int SmwPresentFrame(const uint8_t *field,int field_w,int field_h,
                   int drawable_w,int drawable_h,SnesDesktopPresentSurface *out_surface){
  (void)field_w;(void)field_h;
  if(!SmwSidebarEnabled()||!field||!out_surface)return 0;
  if(g_ppu&&g_ppu->hiresBuffer&&PpuHiresFrame(g_ppu)){
    g_hires_sub=g_ppu->hiresBuffer;g_hires_pitch=g_ppu->hiresPitch;
    g_hires_lines=g_ppu->hiresLines;
  }else{g_hires_sub=NULL;g_hires_lines=NULL;}
  int scale=3, w=FW*scale;
  if(drawable_w>0&&drawable_h>0){
    scale=(int)lround((double)drawable_h/FH);
    if(scale<1)scale=1; if(scale>4)scale=4;
    w=(int)lround((double)drawable_w*FH*scale/drawable_h);
    if(w<CW*scale+40*scale)w=CW*scale+40*scale;
  }
  static uint8_t *buf; static size_t cap;
  int h=FH*scale;
  size_t need=(size_t)w*h*4;
  if(need>cap){ uint8_t *nb=realloc(buf,need); if(!nb)return 0; buf=nb; cap=need; }
  g_field_pitch=256*4;
  compose(buf,(size_t)w*4,field,scale,w);
  g_hires_sub=NULL;g_hires_lines=NULL;
  out_surface->pixels=(const uint32_t*)buf;
  out_surface->width=w; out_surface->height=h; out_surface->pitch=(size_t)w*4;
  return 1;
}
