/* SPDX-License-Identifier: MIT
 * CPU-only packet preparation benchmark; no GPU, allocation, shaping or I/O
 * inside timed batches. Cached atlas provider; dense 240x80 frame. */
#define _POSIX_C_SOURCE 200809L
#include "escapade/escapade_chx_gpu.h"
#include "charade_x.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#define W 240u
#define H 80u
#define N (W*H)
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static esc_chx_gpu_instance bg[N],ink[N];static esc_cell cells[N];
static bool atlas(void *ctx,const char *s,size_t n,uint8_t cols,uint16_t attrs,esc_chx_atlas_ref *out){(void)ctx;(void)s;(void)n;(void)cols;(void)attrs;*out=(esc_chx_atlas_ref){0,0,3,3};return true;}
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
int main(void){esc_chx_gpu_config cfg={8,16,{240,240,240},{12,18,26},3,3,atlas,NULL};volatile double checksum=0;
    puts("workload,cells,median_ns,packet_bytes,checksum");
    for(unsigned mode=0;mode<3;++mode){esc_chx *s=make(mode==2);double samples[9];esc_chx_gpu_batch b;
        for(unsigned rep=0;rep<9;++rep){uint64_t start=ns();for(unsigned k=0;k<32;++k){
            if(!mode){CHECK(esc_chx_copy_cells(s,cells,N,cfg.fg,cfg.bg)==ESC_CHX_OK);checksum+=cells[k].codepoint;}
            else{CHECK(esc_chx_gpu_build(s,&cfg,(uint64_t)k*17u,false,bg,N,ink,N,&b)==ESC_CHX_OK&&b.backgrounds==N&&b.ink==N);checksum+=ink[k].geom[0]+ink[k].meta[0];}}
            samples[rep]=(double)(ns()-start)/32.0;}
        qsort(samples,9,sizeof *samples,cmp);printf("%s,%u,%.2f,%zu,%.4f\n",mode==0?"fallback_copy":mode==1?"plain_gpu_packets":"animated_gradient_packets",N,samples[4],mode?2u*N*sizeof *bg:N*sizeof *cells,checksum);esc_chx_destroy(s);}
    return 0;}
