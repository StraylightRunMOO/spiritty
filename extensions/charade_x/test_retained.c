/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_retained.h"
#include "escapade/escapade_chx_atlas.h"
#include "charade_x.h"
#include <stdio.h>
#include <stdlib.h>
#define W 32u
#define H 8u
#define N (W*H)
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define OK(x) CHECK((x)==0)
static unsigned calls,fail_at;
static bool atlas(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t attrs,esc_chx_atlas_ref *out){
    (void)ctx;(void)n;(void)cols;++calls;if(calls==fail_at)return false;
    *out=(esc_chx_atlas_ref){(uint32_t)(unsigned char)s[0]%16u,(uint32_t)(attrs&15u),1,1};return true;
}
static unsigned owner_calls;
static bool owner_source(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t flags,esc_chx_mask *out){
    (void)ctx;(void)n;(void)flags;static uint8_t mask[256];++owner_calls;
    memset(mask,(unsigned char)s[0],sizeof mask);
    *out=(esc_chx_mask){mask,8u*cols,16,8u*cols,sizeof mask};return true;
}
static uint32_t rng=0x12345678u;
static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static charade_x_limits l={CHARADE_X_FEATURES_P5,N,65536,16,0,2,1024,W,H,16};
static void rec(charade_x_encoder *e,uint8_t op,const uint8_t *p,size_t n){OK(charade_x_record(e,op,p,n));}
static void begin(charade_x_encoder *e,char *wire,size_t cap,uint32_t epoch,uint32_t seq){
    uint8_t p[12];OK(charade_x_encoder_init(e,l,CHARADE_X_MODE_BINARY,wire,cap));charade_x_u32(p,epoch);charade_x_u32(p+4,seq);charade_x_u16(p+8,W);charade_x_u16(p+10,H);rec(e,CHARADE_X_BEGIN,p,sizeof p);
}
static void point(charade_x_encoder *e,unsigned at,charade_cell8 c){
    uint8_t p[15];charade_x_u16(p,(uint16_t)(at%W));charade_x_u16(p+2,(uint16_t)(at/W));charade_x_u16(p+4,1);p[6]=0;charade_x_cell_write(p+7,c);rec(e,CHARADE_X_RUN,p,sizeof p);
}
static void end(esc_chx *s,charade_x_encoder *e,uint32_t seq){uint8_t p[4];size_t used;charade_x_u32(p,seq);rec(e,CHARADE_X_COMMIT,p,4);OK(esc_chx_feed(s,e->out.data,e->out.len,&used));CHECK(used==e->out.len);}
static void keyframe(esc_chx *s,uint32_t epoch,uint32_t seq){char wire[8192];uint8_t p[64]={0};charade_x_encoder e;begin(&e,wire,sizeof wire,epoch,seq);
    for(unsigned i=0;i<3;++i){charade_x_style st=charade_x_style_plain(charade_style_new());st.base.fg=charade_color_rgb((uint8_t)(i*80u),100,200);if(i==2)st.base.attrs=CHARADE_ATTR_BOLD;
        charade_x_u16(p,(uint16_t)i);charade_x_style_write(p+2,&st);rec(&e,CHARADE_X_STYLE,p,2+CHARADE_X_STYLE_BYTES);}
    charade_x_u16(p,0);charade_x_u16(p+2,0);charade_x_u16(p+4,W);charade_x_u16(p+6,H);charade_x_cell_write(p+8,(charade_cell8){'A',0,1,0});rec(&e,CHARADE_X_FILL_RECT,p,16);end(s,&e,seq);
}
int main(void){
    esc_chx_config c={ESC_CHX_P5,N,65536,16,0,2,1024,W,H,16,0,0};uint8_t hello[32];esc_chx *s=NULL;
    OK(esc_chx_offer(&c,hello));OK(esc_chx_create(&c,hello,ESC_CHX_MODE_BINARY,&s));keyframe(s,1,1);
    esc_chx_gpu_config cfg={8,16,{240,240,240},{12,18,26},32,32,atlas,NULL};esc_chx_retained *a=esc_chx_retained_create(s),*b=esc_chx_retained_create(s);CHECK(a&&b);
    esc_chx_retained_batch x,y;esc_chx_instance16 mirror[N];OK(esc_chx_retained_prepare(a,&cfg,1,&x));memcpy(mirror,x.instances,sizeof mirror);
    char wire[8192];charade_x_encoder e;uint32_t epoch=1,seq=1;
    for(unsigned k=0;k<1000;++k){
        if(k==500){++epoch;++seq;keyframe(s,epoch,seq);}else{
            ++seq;begin(&e,wire,sizeof wire,epoch,seq);
            unsigned count=1u+next()%32u;
            for(unsigned j=0;j<count;++j){unsigned at=next()%N;uint32_t glyph='A'+next()%26u;uint16_t style=(uint16_t)(next()%3u);point(&e,at,(charade_cell8){glyph,style,1,0});}
            end(s,&e,seq);
        }
        OK(esc_chx_retained_prepare(a,&cfg,1,&x));CHECK(x.full==(k==500));
        for(size_t j=0;j<x.range_count;++j){esc_chx_gpu_range r=x.ranges[j];CHECK(r.count&&r.first+r.count<=N);if(j)CHECK(x.ranges[j-1].first+x.ranges[j-1].count<r.first);memcpy(mirror+r.first,x.instances+r.first,r.count*sizeof *mirror);}
        esc_chx_retained_invalidate(b);OK(esc_chx_retained_prepare(b,&cfg,1,&y));CHECK(y.full&&y.range_count==1);
        CHECK(!memcmp(mirror,y.instances,sizeof mirror));CHECK(!memcmp(x.styles,y.styles,x.style_count*sizeof *x.styles));
        unsigned old_calls=calls;OK(esc_chx_retained_prepare(a,&cfg,1,&x));CHECK(!x.full&&!x.range_count&&calls==old_calls);
    }
    /* Failed glyph lookup after at least one modified slot: no output batch
     * is published; subsequent retry must request complete replacement. */
    ++seq;begin(&e,wire,sizeof wire,epoch,seq);point(&e,0,(charade_cell8){'!',2,1,0});point(&e,1,(charade_cell8){'?',1,1,0});end(s,&e,seq);
    fail_at=calls+2;CHECK(esc_chx_retained_prepare(a,&cfg,1,&x)==ESC_CHX_GLYPH);fail_at=0;
    OK(esc_chx_retained_prepare(a,&cfg,1,&x));CHECK(x.full&&x.range_count==1&&x.ranges[0].count==N);
    esc_chx_retained_invalidate(b);OK(esc_chx_retained_prepare(b,&cfg,1,&y));CHECK(!memcmp(x.instances,y.instances,N*sizeof *x.instances));
    esc_chx_atlas_config ac={256,256,8,16,128,16,owner_source,NULL};
    esc_chx_atlas *owner=esc_chx_atlas_create(&ac);CHECK(owner);
    cfg.atlas=esc_chx_atlas_lookup;cfg.ctx=owner;cfg.atlas_w=cfg.atlas_h=256;
    esc_chx_retained_invalidate(a);OK(esc_chx_retained_prepare(a,&cfg,esc_chx_atlas_generation(owner),&x));
    CHECK(x.full&&owner_calls>0&&owner_calls<=54u);
    unsigned cached_calls=owner_calls;
    esc_chx_retained_invalidate(b);OK(esc_chx_retained_prepare(b,&cfg,esc_chx_atlas_generation(owner),&y));
    CHECK(!memcmp(x.instances,y.instances,N*sizeof *x.instances)&&owner_calls==cached_calls);
    CHECK(esc_chx_atlas_reset(owner));OK(esc_chx_retained_prepare(a,&cfg,esc_chx_atlas_generation(owner),&x));
    CHECK(x.full&&owner_calls==cached_calls*2u);
    esc_chx_atlas_destroy(owner);
    esc_chx_retained_destroy(a);esc_chx_retained_destroy(b);esc_chx_destroy(s);puts("1000 retained commits, epoch reset, upload mirror, atlas failure/retry passed");return 0;
}
