/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx.h"
#include "escapade/escapade_renderer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);} } while (0)
#define OK(x) CHECK((x)==ESC_CHX_OK)
#define N 240u
#define W 320u
#define H 72u
#define STRIDE (W*4u+16u)
static uint8_t a[STRIDE*H],b[STRIDE*H],before[STRIDE*H];
static esc_cell cells[N],other[N];
static const uint8_t fg[3]={240,240,240},bg[3]={12,18,26};
static bool fail_mask;
static unsigned calls;
static bool glyph(void *ctx,const char *utf8,size_t len,uint8_t columns,uint16_t flags,esc_chx_mask *out) {
    (void)ctx;(void)utf8;(void)len;(void)columns;(void)flags;
    static const uint8_t mask[]={255,0,0,255,128,0,255,255,0};
    ++calls;
    if(fail_mask)return false;
    *out=(esc_chx_mask){mask,3,3,3,9};return true;
}
static esc_chx_config config(void) {
    return (esc_chx_config){ESC_CHX_P5,N,65536,64,16,8,4096,40,6,16,W*H,65536};
}
static esc_chx *session(esc_chx_mode mode,esc_chx_config cfg) {
    uint8_t hello[32];esc_chx *s=NULL;
    OK(esc_chx_offer(&cfg,hello));OK(esc_chx_create(&cfg,hello,mode,&s));CHECK(s);return s;
}
static size_t load(const char *path,uint8_t *p,size_t cap) {
    FILE *f=fopen(path,"rb");CHECK(f);size_t n=fread(p,1,cap,f);CHECK(n<cap&&!ferror(f)&&fgetc(f)==EOF);CHECK(!fclose(f));return n;
}
static void feed(esc_chx *s,const uint8_t *p,size_t n,unsigned step) {
    for(size_t at=0;at<n;){size_t k=1u+(at*13u+step)%step;if(k>n-at)k=n-at;size_t used=0;
        OK(esc_chx_feed(s,p+at,k,&used));CHECK(used==k);at+=k;}
}
static void verify_cells(esc_chx *s) {
    esc_chx_frame f;OK(esc_chx_frame_info(s,&f));CHECK(f.epoch==1&&f.sequence==2&&f.cols==40&&f.rows==6&&!f.cursor_visible);
    OK(esc_chx_copy_cells(s,cells,N,fg,bg));
    for(size_t i=0;i<N;++i){uint32_t cp=' ';uint8_t width=1,len=1;
        if(i>=42&&i<57)cp=(uint8_t)"ENCHANTED SWORD"[i-42];
        if(i==122){cp=0x754cu;width=2;}
        if(i==123){cp=0;width=0;len=0;}
        if(i==125){cp='e';len=2;}
        if(i>=162&&i<168)cp=(uint8_t)"HP: 99"[i-162];
        CHECK(cells[i].codepoint==cp&&cells[i].width==width&&cells[i].grapheme_len==len);
        CHECK(!cells[i].uri_id);if(i==125)CHECK(cells[i].combining[0]==0x301u);
    }
    CHECK(cells[42].attrs.fg==UINT32_C(0xa0dcffff));
    /* Drive the real, unmodified ESCapade null backend. */
    esc_renderer *r=esc_renderer_null_create();CHECK(r);esc_renderer_opts opts={0};
    CHECK(r->vt->init(r->self,&opts));esc_renderer_null_capture_cells(r,true);
    esc_cell_batch batch={.cells=cells,.cell_count=N,.cols=40,.rows=6,.cursor_visible=false};
    r->vt->begin_frame(r->self);r->vt->draw_cells(r->self,&batch);r->vt->end_frame(r->self);
    CHECK(esc_renderer_null_draw_calls(r)==1&&esc_renderer_null_misordered_draws(r)==0);
    CHECK(esc_renderer_null_last_cell_count(r)==N);
    CHECK(!memcmp(cells,esc_renderer_null_captured_cells(r),sizeof cells));
    esc_renderer_null_destroy(r);
}
static void render_test(esc_chx *s) {
    esc_chx_paint_config cfg={8,12,{240,240,240},{12,18,26},glyph,NULL,0};
    esc_chx_rect d;
    memset(a,0xcc,sizeof a);memset(b,0xcc,sizeof b);
    OK(esc_chx_render(s,&cfg,0,false,false,a,STRIDE,sizeof a,&d));CHECK(d.x==0&&d.y==0&&d.w==W&&d.h==H);
    for(unsigned y=0;y<H;++y)for(unsigned x=W*4u;x<STRIDE;++x)CHECK(a[y*STRIDE+x]==0xcc);
    memcpy(before,a,sizeof a);unsigned oldcalls=calls;
    OK(esc_chx_render(s,&cfg,0,false,false,a,STRIDE,sizeof a,&d));CHECK(!d.w&&!d.h&&calls==oldcalls);
    OK(esc_chx_render(s,&cfg,450,false,false,a,STRIDE,sizeof a,&d));CHECK(d.w&&d.h&&memcmp(a,before,sizeof a));
    OK(esc_chx_render(s,&cfg,450,false,true,b,STRIDE,sizeof b,&d));CHECK(!memcmp(a,b,sizeof a));
    /* A callback failure cannot leak partially rendered pixels to host. */
    memcpy(before,b,sizeof b);fail_mask=true;
    CHECK(esc_chx_render(s,&cfg,700,false,true,b,STRIDE,sizeof b,&d)==ESC_CHX_GLYPH);
    CHECK(!memcmp(b,before,sizeof b));fail_mask=false;
    OK(esc_chx_render(s,&cfg,700,false,false,b,STRIDE,sizeof b,&d));CHECK(d.w==W&&d.h==H);
    OK(esc_chx_render(s,&cfg,700,true,false,a,STRIDE,sizeof a,&d));
    OK(esc_chx_render(s,&cfg,0,true,true,b,STRIDE,sizeof b,&d));CHECK(!memcmp(a,b,sizeof a));
    /* Generation and palette changes force rebuild even at same phase. */
    ++cfg.font_generation;OK(esc_chx_render(s,&cfg,0,true,false,b,STRIDE,sizeof b,&d));CHECK(d.w==W&&d.h==H);
    cfg.bg[0]=255;OK(esc_chx_render(s,&cfg,0,true,false,b,STRIDE,sizeof b,&d));CHECK(d.w==W&&d.h==H);
    CHECK(esc_chx_render(s,&cfg,0,true,false,b,STRIDE,sizeof b-1u,&d)==ESC_CHX_CAPACITY);
    cfg.cell_w=257;CHECK(esc_chx_render(s,&cfg,0,true,false,b,STRIDE,sizeof b,&d)==ESC_CHX_INVALID);
}
int main(int argc,char **argv) {
    CHECK(argc==3);uint8_t bin[8192],dcs[8192];size_t bn=load(argv[1],bin,sizeof bin),dn=load(argv[2],dcs,sizeof dcs);
    esc_chx_config cfg=config();uint8_t hello[32];OK(esc_chx_offer(&cfg,hello));
    esc_chx *s=NULL;hello[0]=0;CHECK(esc_chx_create(&cfg,hello,ESC_CHX_MODE_BINARY,&s)!=ESC_CHX_OK&&!s);
    OK(esc_chx_offer(&cfg,hello));CHECK(esc_chx_create(&cfg,hello,(esc_chx_mode)3,&s)==ESC_CHX_UNSUPPORTED&&!s);
    cfg.glyph_bytes=17;CHECK(esc_chx_offer(&cfg,hello)==ESC_CHX_INVALID);cfg=config();
    unsigned count=0;
    for(unsigned mode=1;mode<=2;++mode){const uint8_t *p=mode==1?bin:dcs;size_t n=mode==1?bn:dn;
        for(unsigned step=1;step<=33;++step){s=session((esc_chx_mode)mode,cfg);esc_chx_frame f;
            CHECK(esc_chx_frame_info(s,&f)==ESC_CHX_STATE);feed(s,p,n,step);verify_cells(s);
            if(step==1){render_test(s);memcpy(other,cells,sizeof cells);}
            else CHECK(!memcmp(cells,other,sizeof cells));
            OK(esc_chx_finish(s));size_t used=99;CHECK(esc_chx_feed(s,p,n,&used)==ESC_CHX_STATE&&!used);
            OK(esc_chx_frame_info(s,&f));CHECK(f.finished&&!f.failed);esc_chx_destroy(s);++count;
        }
        /* Truncate at every byte boundary. Previously committed sequence
         * must be readable after EOF error; no uncommitted sequence appears. */
        for(size_t k=0;k<n;++k){esc_chx_config headless=cfg;headless.max_pixels=headless.max_scratch_words=0;
            s=session((esc_chx_mode)mode,headless);feed(s,p,k,7);esc_chx_frame prev,now;
            esc_chx_status pre=esc_chx_frame_info(s,&prev);if(pre==ESC_CHX_OK){CHECK(prev.sequence==1);OK(esc_chx_copy_cells(s,other,N,fg,bg));}
            esc_chx_status end=esc_chx_finish(s);CHECK(end==ESC_CHX_OK||end==ESC_CHX_PROTOCOL);
            CHECK(esc_chx_frame_info(s,&now)==pre);if(pre==ESC_CHX_OK){CHECK(now.sequence==prev.sequence);OK(esc_chx_copy_cells(s,cells,N,fg,bg));CHECK(!memcmp(cells,other,sizeof cells));}
            esc_chx_destroy(s);
        }
        s=session((esc_chx_mode)mode,cfg);feed(s,p,n,9);uint8_t bad[]={0xff,0,0};size_t used;
        CHECK(esc_chx_feed(s,bad,sizeof bad,&used)!=ESC_CHX_OK);esc_chx_frame f;OK(esc_chx_frame_info(s,&f));CHECK(f.failed&&f.sequence==2);verify_cells(s);esc_chx_destroy(s);
    }
    printf("%u fragmented streams; %zu EOF cuts; fallback/null renderer; retained RGBA and failure tests passed\n",count,bn+dn);
    return 0;
}
