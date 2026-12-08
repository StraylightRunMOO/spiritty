/* SPDX-License-Identifier: MIT
 * Emit native instance packets and oracle pixels for the optional EGL test. */
#include "escapade/escapade_chx_retained.h"
#include "charade_x.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#define OK(x) CHECK((x)==0)
#define W 12u
#define H 6u
#define N (W*H)
#define CW 8u
#define CH 12u
#define PW (W*CW)
#define PH (H*CH)
static unsigned atlas_calls;
static const uint8_t mask[9]={255,0,64,255,128,0,255,255,0};
static bool glyph(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t attrs,esc_chx_mask *out){(void)ctx;(void)s;(void)n;(void)cols;(void)attrs;*out=(esc_chx_mask){mask,3,3,3,9};return true;}
static bool atlas(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t attrs,esc_chx_atlas_ref *out){(void)ctx;(void)s;(void)n;(void)cols;(void)attrs;++atlas_calls;*out=(esc_chx_atlas_ref){0,0,3,3};return true;}
static esc_chx_gpu_instance bg[N],ink[N];static uint8_t pixels[PW*PH*4u];
static void record(charade_x_encoder *e,uint8_t op,const uint8_t *p,size_t n){OK(charade_x_record(e,op,p,n));}
static void dump(const char *dir,const char *name,const void *data,size_t bytes){char path[4096];int n=snprintf(path,sizeof path,"%s/%s",dir,name);CHECK(n>0&&(size_t)n<sizeof path);FILE *f=fopen(path,"wb");CHECK(f);CHECK(fwrite(data,1,bytes,f)==bytes);CHECK(!fclose(f));}
int main(int argc,char **argv){
    CHECK(argc==2);char wire[8192];uint8_t hello[32],p[256]={0};
    esc_chx_config cfg={ESC_CHX_P5,N,8192,16,4,4,1024,W,H,16,PW*PH,4096};
    charade_x_limits l={CHARADE_X_FEATURES_P5,N,8192,16,4,4,1024,W,H,16};
    charade_x_encoder e;OK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire));
    charade_x_u32(p,1);charade_x_u32(p+4,1);charade_x_u16(p+8,W);charade_x_u16(p+10,H);record(&e,CHARADE_X_BEGIN,p,12);
    charade_x_paint paints[3]={
      {.kind=1,.scope=2,.count=3,.angle=3500,.stops={{0,{255,30,40,255}},{18000,{50,255,80,120}},{65535,{70,20,255,255}}}},
      {.kind=2,.scope=0,.count=2,.stops={{0,{220,180,70,255}},{65535,{50,80,190,90}}}},
      {.kind=1,.scope=1,.count=4,.angle=0,.x=2,.y=1,.w=7,.h=4,.stops={{0,{20,80,100,255}},{22000,{80,40,170,150}},{47000,{220,80,160,200}},{65535,{25,160,90,255}}}}};
    for(unsigned i=0;i<3;++i){charade_x_u16(p,(uint16_t)i);charade_x_paint_write(p+2,&paints[i]);record(&e,CHARADE_X_PAINT,p,2+CHARADE_X_PAINT_BYTES);}
    charade_x_style styles[8];for(unsigned i=0;i<8;++i)styles[i]=charade_x_style_plain(charade_style_new());
    styles[0].bg_paint=2;styles[0].animation=2;styles[0].period_ms=1700;
    styles[1].fg_paint=0;styles[1].rotation=2300;styles[1].scale=1750;styles[1].mirror=1;styles[1].baseline=170;
    styles[2].fg_paint=1;styles[2].scale=730;styles[2].baseline=-310;styles[2].opacity=170;
    styles[3].fg_paint=2;styles[3].bg_paint=0;styles[3].base.attrs=CHARADE_ATTR_REVERSE|CHARADE_ATTR_FAINT;styles[3].animation=1;styles[3].period_ms=1200;
    styles[4].base.attrs=CHARADE_ATTR_CONCEAL;styles[4].bg_paint=1;
    styles[5].fg_paint=1;styles[5].rotation=31000;styles[5].scale=1300;styles[5].mirror=2;
    styles[6].base.fg=charade_color_rgb(255,200,50);styles[6].base.bg=charade_color_rgb(3,17,40);
    styles[7].fg_paint=0;styles[7].glow=16;styles[7].glow_rgba[3]=255;
    for(unsigned i=0;i<8;++i){charade_x_u16(p,(uint16_t)i);charade_x_style_write(p+2,&styles[i]);record(&e,CHARADE_X_STYLE,p,2+CHARADE_X_STYLE_BYTES);}
    for(unsigned y=0;y<H;++y){charade_x_u16(p,0);charade_x_u16(p+2,(uint16_t)y);charade_x_u16(p+4,W);p[6]=0;
        for(unsigned x=0;x<W;++x){charade_cell8 c={' ',0,1,0};
            if(y==2&&x>=1&&x<=6){c.glyph='A'+x;c.style=(uint16_t)x;}
            if(y==3&&x==2)c=(charade_cell8){0x754c,5,2,0};
            if(y==3&&x==3)c=(charade_cell8){0,5,0,CHARADE_CELL8_CONT};
            charade_x_cell_write(p+7+8*x,c);}
        record(&e,CHARADE_X_RUN,p,7+8*W);}
    charade_x_u32(p,1);record(&e,CHARADE_X_COMMIT,p,4);dump(argv[1],"wire1.bin",wire,e.out.len);
    esc_chx *s=NULL;OK(esc_chx_offer(&cfg,hello));OK(esc_chx_create(&cfg,hello,ESC_CHX_MODE_BINARY,&s));size_t used;
    OK(esc_chx_feed(s,wire,e.out.len,&used));CHECK(used==e.out.len);
    esc_chx_gpu_config gc={CW,CH,{240,240,240},{12,18,26},3,3,atlas,NULL};
    esc_chx_paint_config pc={CW,CH,{240,240,240},{12,18,26},glyph,NULL,0};
    esc_chx_gpu_batch b;esc_chx_rect d;
    CHECK(esc_chx_gpu_build(s,&gc,0,false,bg,N-1,ink,N,&b)==ESC_CHX_CAPACITY);
    esc_chx_retained *plan=esc_chx_retained_create(s);CHECK(plan);esc_chx_retained_batch rb;
    OK(esc_chx_retained_prepare(plan,&gc,1,&rb));CHECK(rb.full&&rb.range_count==1&&rb.ranges[0].count==N&&rb.style_count==8&&rb.paint_count==3);
    dump(argv[1],"instances.bin",rb.instances,rb.cells*sizeof *rb.instances);
    dump(argv[1],"styles.bin",rb.styles,rb.style_count*sizeof *rb.styles);
    dump(argv[1],"paints.bin",rb.paints,rb.paint_count*sizeof *rb.paints);
    unsigned calls=atlas_calls;
    for(unsigned i=0;i<100;++i){OK(esc_chx_retained_prepare(plan,&gc,1,&rb));CHECK(!rb.full&&!rb.range_count&&rb.style_first==rb.style_count&&rb.paint_first==rb.paint_count);}
    CHECK(calls==atlas_calls);
    for(unsigned t=0;t<4;++t){uint64_t ms=t==0?0:t==1?393:t==2?1301:UINT64_MAX-12345u;bool reduced=t==2;
        OK(esc_chx_gpu_build(s,&gc,ms,reduced,bg,N,ink,N,&b));CHECK(b.backgrounds==N&&b.ink==6&&b.w==PW&&b.h==PH);
        OK(esc_chx_render(s,&pc,ms,reduced,true,pixels,PW*4u,sizeof pixels,&d));
        char name[64];snprintf(name,sizeof name,"bg%u.bin",t);dump(argv[1],name,bg,b.backgrounds*sizeof *bg);
        snprintf(name,sizeof name,"ink%u.bin",t);dump(argv[1],name,ink,b.ink*sizeof *ink);
        snprintf(name,sizeof name,"cpu%u.rgba",t);dump(argv[1],name,pixels,sizeof pixels);
    }
    dump(argv[1],"clear.bin",b.clear,sizeof b.clear);dump(argv[1],"atlas.bin",mask,sizeof mask);
    /* Change a single glyph, then append a distinct style with unchanged font flags. */
    OK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire));charade_x_u32(p,1);charade_x_u32(p+4,2);charade_x_u16(p+8,W);charade_x_u16(p+10,H);record(&e,CHARADE_X_BEGIN,p,12);
    styles[6].fg_paint=0;charade_x_u16(p,8);charade_x_style_write(p+2,&styles[6]);record(&e,CHARADE_X_STYLE,p,2+CHARADE_X_STYLE_BYTES);
    charade_x_u16(p,6);charade_x_u16(p+2,2);charade_x_u16(p+4,1);p[6]=0;charade_x_cell_write(p+7,(charade_cell8){'G',8,1,0});record(&e,CHARADE_X_RUN,p,15);
    charade_x_u32(p,2);record(&e,CHARADE_X_COMMIT,p,4);dump(argv[1],"wire2.bin",wire,e.out.len);OK(esc_chx_feed(s,wire,e.out.len,&used));calls=atlas_calls;
    OK(esc_chx_retained_prepare(plan,&gc,1,&rb));CHECK(!rb.full&&rb.range_count==1&&rb.ranges[0].first==30&&rb.ranges[0].count==1&&rb.style_first==8&&rb.style_count==9&&atlas_calls==calls);
    dump(argv[1],"delta_instance.bin",rb.instances+30,sizeof *rb.instances);dump(argv[1],"delta_style.bin",rb.styles+8,sizeof *rb.styles);
    OK(esc_chx_render(s,&pc,393,false,true,pixels,PW*4u,sizeof pixels,&d));dump(argv[1],"cpu_delta.rgba",pixels,sizeof pixels);
    OK(esc_chx_retained_prepare(plan,&gc,2,&rb));CHECK(rb.full&&atlas_calls==calls+6);
    esc_chx_retained_invalidate(plan);OK(esc_chx_retained_prepare(plan,&gc,2,&rb));CHECK(rb.full);
    /* A supported commit followed by unsupported glow must not publish GPU packets. */
    OK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire));charade_x_u32(p,1);charade_x_u32(p+4,3);charade_x_u16(p+8,W);charade_x_u16(p+10,H);record(&e,CHARADE_X_BEGIN,p,12);
    charade_x_u16(p,0);charade_x_u16(p+2,0);charade_x_u16(p+4,1);p[6]=0;charade_x_cell_write(p+7,(charade_cell8){'G',7,1,0});record(&e,CHARADE_X_RUN,p,15);
    charade_x_u32(p,3);record(&e,CHARADE_X_COMMIT,p,4);dump(argv[1],"wire3.bin",wire,e.out.len);OK(esc_chx_feed(s,wire,e.out.len,&used));CHECK(esc_chx_gpu_build(s,&gc,0,false,bg,N,ink,N,&b)==ESC_CHX_UNSUPPORTED);
    CHECK(esc_chx_retained_prepare(plan,&gc,2,&rb)==ESC_CHX_UNSUPPORTED);esc_chx_retained_destroy(plan);
    /* Alternative sequence for the C presenter: append a style without
     * texture growth, and cache a new procedural Braille owner. */
    OK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire));charade_x_u32(p,1);charade_x_u32(p+4,3);charade_x_u16(p+8,W);charade_x_u16(p+10,H);record(&e,CHARADE_X_BEGIN,p,12);
    styles[6].base.fg=charade_color_rgb(32,240,180);charade_x_u16(p,9);charade_x_style_write(p+2,&styles[6]);record(&e,CHARADE_X_STYLE,p,2+CHARADE_X_STYLE_BYTES);
    charade_x_u16(p,0);charade_x_u16(p+2,0);charade_x_u16(p+4,1);p[6]=0;charade_x_cell_write(p+7,(charade_cell8){0x28ff,9,1,0});record(&e,CHARADE_X_RUN,p,15);
    charade_x_u32(p,3);record(&e,CHARADE_X_COMMIT,p,4);dump(argv[1],"wire5.bin",wire,e.out.len);
    OK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire));charade_x_u32(p,1);charade_x_u32(p+4,4);charade_x_u16(p+8,W);charade_x_u16(p+10,H);record(&e,CHARADE_X_BEGIN,p,12);
    charade_x_u16(p,0);charade_x_u16(p+2,0);charade_x_u16(p+4,1);p[6]=0;charade_x_cell_write(p+7,(charade_cell8){'G',7,1,0});record(&e,CHARADE_X_RUN,p,15);
    charade_x_u32(p,4);record(&e,CHARADE_X_COMMIT,p,4);dump(argv[1],"wire4.bin",wire,e.out.len);
    esc_chx_destroy(s);puts("GPU packet fixture: three phases, wide glyph, six ink instances, unsupported effect fallback passed");return 0;
}
