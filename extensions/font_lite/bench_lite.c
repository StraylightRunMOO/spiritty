/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "text.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdint.h>
#define W 240
#define H 80
#define N (W*H)
#define REPS 128
static uint64_t ns(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))exit(2);return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;}
static int cmp(const void *a,const void *b){double x=*(const double *)a,y=*(const double *)b;return (x>y)-(x<y);}
int main(void){
    esc_font_set *fonts=esc_font_set_default(14,1);esc_text *t=esc_text_create(fonts,1024);
    esc_cell *cells=calloc(N,sizeof *cells);if(!fonts||!t||!cells)return 2;
    float w,h;esc_font_set_metrics(fonts,&w,&h,NULL);
    esc_cell_batch b={0};b.cols=W;b.rows=H;b.cell_count=N;b.cells=cells;b.fonts=fonts;
    for(size_t i=0;i<N;++i){cells[i].codepoint=(uint32_t)('A'+i%26);cells[i].width=1;cells[i].grapheme_len=1;cells[i].attrs.fg=UINT32_MAX;}
    size_t n;const esc_text_instance *g=esc_text_prepare(t,&b,w,h,&n);if(!g||n!=N)return 3;
    /* Warm both ASCII alternatives, including all glyph cache entries. */
    for(size_t i=0;i<N;++i)cells[i].codepoint=(uint32_t)('a'+i%26);
    if(!esc_text_prepare(t,&b,w,h,&n)||n!=N)return 3;
    uint64_t sum=0;
    puts("workload,median_ns,instances,shape_calls,checksum");
    for(unsigned mode=0;mode<4;++mode){
        double samples[9];
        for(unsigned sample=0;sample<9;++sample){
            uint64_t begin=ns();
            for(unsigned rep=0;rep<REPS;++rep){
                if(mode==1)cells[(size_t)(rep%H)*W+(rep%W)].attrs.fg^=0x00010000u;
                if(mode==2)for(unsigned j=0;j<W;++j)cells[(size_t)(rep%H)*W+j].codepoint^=32u;
                if(mode==3)for(size_t j=0;j<N;++j)cells[j].codepoint^=32u;
                g=esc_text_prepare(t,&b,w,h,&n);if(!g||n!=N)return 3;
                sum+=(uint64_t)g[rep%N].atlas_x+(uint64_t)g[rep%N].atlas_y+n;
            }
            samples[sample]=(double)(ns()-begin)/REPS;
        }
        qsort(samples,9,sizeof samples[0],cmp);
        printf("%s,%.2f,%zu,%llu,%llu\n",(const char*[]){"unchanged","one_style","one_row","all_rows"}[mode],samples[4],n,(unsigned long long)esc_text_shape_count(t),(unsigned long long)sum);
    }
    esc_text_destroy(t);esc_font_set_destroy(fonts);free(cells);return 0;
}
