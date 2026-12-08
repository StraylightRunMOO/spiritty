/* SPDX-License-Identifier: MIT */
#include "font_internal.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    esc_font_set *f=esc_font_set_default(16,1);CHECK(f);
    esc_text *t=esc_text_create(f,512);CHECK(t);
    esc_cell c[3]={0};for(unsigned i=0;i<3;++i){c[i].codepoint='e';c[i].grapheme_len=1;c[i].width=1;c[i].attrs.fg=UINT32_MAX;}
    esc_cell_batch b={0};b.cells=c;b.cols=3;b.rows=1;b.cell_count=3;b.fonts=f;
    float w,h;esc_font_set_metrics(f,&w,&h,NULL);size_t n;
    CHECK(esc_text_prepare(t,&b,w,h,&n)&&n==3&&esc_text_shape_count(t)==0);
    c[1].grapheme_len=2;c[1].combining[0]=0x301;
    bool covered=esc_lite_glyph(f,0,0x301)!=0;
    esc_lite_shaped out[16];unsigned count;
    if(covered){CHECK(esc_lite_shape(f,0,c+1,out,&count)&&count>0&&count<=16);
        CHECK(out[0].glyph!=0&&isfinite(out[0].x)&&isfinite(out[0].y));}
    const esc_text_instance *g=esc_text_prepare(t,&b,w,h,&n);CHECK(g&&n>=3);
    CHECK(esc_text_shape_count(t)==(covered?1u:0u));
    if(covered){CHECK(g[1].grid_x==1);CHECK(g[1].atlas_x!=g[0].atlas_x||g[1].atlas_y!=g[0].atlas_y||n>3);}
    uint64_t before=esc_text_shape_count(t);CHECK(esc_text_prepare(t,&b,w,h,&n)&&esc_text_shape_count(t)==before);
    c[1].combining[0]=0x200d;CHECK(esc_text_prepare(t,&b,w,h,&n)&&esc_text_shape_count(t)==before);
    c[1].combining[0]=0x301;CHECK(esc_font_set_size(f,20,1));esc_font_set_metrics(f,&w,&h,NULL);
    CHECK(esc_text_prepare(t,&b,w,h,&n));CHECK(esc_text_shape_count(t)==before+(covered?1u:0u));
    printf("KB real-font combining coverage: %s\n",covered?"shaped":"fallback");
    esc_text_destroy(t);esc_font_set_destroy(f);return 0;
}
