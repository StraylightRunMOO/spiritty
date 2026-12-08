/* SPDX-License-Identifier: MIT
 * CPU-only packet preparation benchmark; no GPU, allocation, shaping or I/O
 * inside timed batches. Cached atlas provider; dense 240x80 frame. */
#define _POSIX_C_SOURCE 200809L
#include "escapade/escapade_chx_retained.h"
#include "charade_x.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#define W 240u
#define H 80u
#define N (W*H)
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static esc_chx_gpu_instance bg[N],ink[N];
static bool atlas(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t attrs,esc_chx_atlas_ref *out){(void)ctx;(void)n;(void)cols;(void)attrs;*out=(esc_chx_atlas_ref){(uint32_t)(unsigned char)s[0]%16u,0,3,3};return true;}
static uint64_t ns(void){struct timespec t;CHECK(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;}
static int cmp(const void *a,const void *b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
static void rec(charade_x_encoder *e,uint8_t op,const uint8_t *p,size_t n){CHECK(charade_x_record(e,op,p,n)==CHARADE_OK);}
static esc_chx *make(bool rich){char wire[1024];uint8_t p[64]={0},hello[32];
    esc_chx_config c={ESC_CHX_P5,N,65536,4,0,2,1024,W,H,16,0,0};
    charade_x_limits l={CHARADE_X_FEATURES_P5,N,65536,4,0,2,1024,W,H,16};charade_x_encoder e;
    CHECK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire)==CHARADE_OK);
    charade_x_u32(p,1);charade_x_u32(p+4,1);charade_x_u16(p+8,W);charade_x_u16(p+10,H);rec(&e,CHARADE_X_BEGIN,p,12);
    charade_x_paint paint={.kind=1,.scope=2,.count=2,.angle=3200,.stops={{0,{40,150,250,255}},{65535,{245,40,120,255}}}};
    charade_x_u16(p,0);charade_x_paint_write(p+2,&paint);rec(&e,CHARADE_X_PAINT,p,2+CHARADE_X_PAINT_BYTES);
    charade_x_style st=charade_x_style_plain(charade_style_new());if(rich){st.fg_paint=0;st.animation=2;st.period_ms=1700;st.rotation=2300;st.scale=1300;}
    charade_x_u16(p,0);charade_x_style_write(p+2,&st);rec(&e,CHARADE_X_STYLE,p,2+CHARADE_X_STYLE_BYTES);
    charade_x_u16(p,0);charade_x_u16(p+2,0);charade_x_u16(p+4,W);charade_x_u16(p+6,H);charade_x_cell_write(p+8,(charade_cell8){'X',0,1,0});rec(&e,CHARADE_X_FILL_RECT,p,16);
    charade_x_u32(p,1);rec(&e,CHARADE_X_COMMIT,p,4);
    esc_chx *s=NULL;CHECK(esc_chx_offer(&c,hello)==ESC_CHX_OK);CHECK(esc_chx_create(&c,hello,ESC_CHX_MODE_BINARY,&s)==ESC_CHX_OK);size_t used;
    CHECK(esc_chx_feed(s,wire,e.out.len,&used)==ESC_CHX_OK&&used==e.out.len);return s;}
static uint8_t logical[N];
static void update(esc_chx *s,uint32_t seq,unsigned points){
    char wire[16384];uint8_t p[64]={0};charade_x_limits l={CHARADE_X_FEATURES_P5,N,65536,4,0,2,1024,W,H,16};charade_x_encoder e;
    CHECK(charade_x_encoder_init(&e,l,CHARADE_X_MODE_BINARY,wire,sizeof wire)==CHARADE_OK);
    charade_x_u32(p,1);charade_x_u32(p+4,seq);charade_x_u16(p+8,W);charade_x_u16(p+10,H);rec(&e,CHARADE_X_BEGIN,p,12);
    if(points==N){uint8_t glyph=(seq&1u)?'X':'Y';memset(logical,glyph,sizeof logical);
        charade_x_u16(p,0);charade_x_u16(p+2,0);charade_x_u16(p+4,W);charade_x_u16(p+6,H);charade_x_cell_write(p+8,(charade_cell8){glyph,0,1,0});rec(&e,CHARADE_X_FILL_RECT,p,16);
    }else for(unsigned j=0;j<points;++j){unsigned i=(seq*127u+j*173u)%N;logical[i]=logical[i]=='X'?'Y':'X';
        charade_x_u16(p,(uint16_t)(i%W));charade_x_u16(p+2,(uint16_t)(i/W));charade_x_u16(p+4,1);p[6]=0;charade_x_cell_write(p+7,(charade_cell8){logical[i],0,1,0});rec(&e,CHARADE_X_RUN,p,15);}
    charade_x_u32(p,seq);rec(&e,CHARADE_X_COMMIT,p,4);size_t used;CHECK(esc_chx_feed(s,wire,e.out.len,&used)==ESC_CHX_OK&&used==e.out.len);
}
int main(void){
    esc_chx_gpu_config cfg={8,16,{240,240,240},{12,18,26},64,64,atlas,NULL};volatile uint64_t checksum=0;
    puts("workload,cells,reference_ns,retained_ns,reference_instance_bytes,retained_upload_bytes,checksum");
    unsigned counts[]={0,1,8,64,512,N};
    for(unsigned mode=0;mode<6;++mode){unsigned points=counts[mode];esc_chx *s=make(true);memset(logical,'X',sizeof logical);esc_chx_retained *plan=esc_chx_retained_create(s);CHECK(plan);esc_chx_retained_batch b;esc_chx_gpu_batch ref;
        CHECK(esc_chx_retained_prepare(plan,&cfg,1,&b)==ESC_CHX_OK);uint32_t seq=1;
        double a[9],d[9];uint64_t bytes=0;
        for(unsigned rep=0;rep<9;++rep){uint64_t ta=0,td=0;unsigned it=32;
            for(unsigned k=0;k<it;++k){if(points)update(s,++seq,points);
                for(unsigned order=0;order<2u;++order){uint64_t start=ns();
                    if((k+order)&1u){CHECK(esc_chx_retained_prepare(plan,&cfg,1,&b)==ESC_CHX_OK);td+=ns()-start;}
                    else{CHECK(esc_chx_gpu_build(s,&cfg,k*17u,false,bg,N,ink,N,&ref)==ESC_CHX_OK&&ref.backgrounds==N&&ref.ink==N);ta+=ns()-start;}
                }
                CHECK(b.instances[k].atlas_xy==(uint32_t)ink[k].atlas[0]);
                for(size_t j=0;j<b.range_count;++j)bytes+=(uint64_t)b.ranges[j].count*sizeof *b.instances;
                bytes+=(b.style_count-b.style_first)*sizeof *b.styles+(b.paint_count-b.paint_first)*sizeof *b.paints;
                checksum+=b.instances[k].atlas_xy+(uint64_t)ink[k].atlas[0];
            }
            if(!points){uint64_t start=ns();for(unsigned k=0;k<100000u;++k){CHECK(esc_chx_retained_prepare(plan,&cfg,1,&b)==ESC_CHX_OK&&!b.range_count);checksum+=b.cells;}d[rep]=(double)(ns()-start)/100000.0;}
            else d[rep]=(double)td/it;
            a[rep]=(double)ta/it;
        }
        qsort(a,9,sizeof *a,cmp);qsort(d,9,sizeof *d,cmp);printf("%s,%u,%.2f,%.2f,%zu,%.2f,%llu\n",mode==0?"animation_only":mode==1?"point":mode==2?"eight_points":mode==3?"64_points":mode==4?"512_points":"dense_fill",N,a[4],d[4],2u*N*sizeof *bg,(double)bytes/(9.0*32.0),(unsigned long long)checksum);
        /* cold preparation (including conversion tables and atlas callbacks, no allocation) */
        if(!mode){for(unsigned rep=0;rep<9;++rep){uint64_t start=ns();for(unsigned k=0;k<32;++k){esc_chx_retained_invalidate(plan);CHECK(esc_chx_retained_prepare(plan,&cfg,1,&b)==ESC_CHX_OK&&b.full);checksum+=b.cells;}d[rep]=(double)(ns()-start)/32.0;}qsort(d,9,sizeof *d,cmp);printf("full_rebuild,%u,%.2f,%.2f,%zu,%zu,%llu\n",N,a[4],d[4],2u*N*sizeof *bg,N*sizeof *b.instances+b.style_count*sizeof *b.styles+b.paint_count*sizeof *b.paints,(unsigned long long)checksum);}
        esc_chx_retained_destroy(plan);esc_chx_destroy(s);
    }return 0;
}
