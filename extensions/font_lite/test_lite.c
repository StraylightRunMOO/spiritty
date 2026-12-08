/* SPDX-License-Identifier: MIT */
#include "font_internal.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while(0)
int main(void) {
    CHECK(!esc_font_set_default(NAN,1));
    esc_font_set *f=esc_font_set_default(14,1); CHECK(f);
    float w,h,b; esc_font_set_metrics(f,&w,&h,&b); CHECK(w>0&&h>b&&b>0);
    /* All four built-in faces are checked; U+2800 is a blank glyph but
     * still has a valid nonzero mapping. */
    for(unsigned face=0;face<f->count;++face) {
        for(uint32_t cp=0x20;cp<=0x7e;++cp) CHECK(esc_lite_glyph(f,face,cp));
#ifndef ESC_EMBED_CUSTOM_FONT
        for(uint32_t cp=0x2500;cp<=0x259f;++cp) CHECK(esc_lite_glyph(f,face,cp));
        for(uint32_t cp=0x2800;cp<=0x28ff;++cp) CHECK(esc_lite_glyph(f,face,cp));
#endif
    }
    CHECK(!esc_font_set_add(f,(const uint8_t *)"bad",3,ESC_FONT_REGULAR));
    esc_text *t=esc_text_create(f,512); CHECK(t);
    esc_cell cells[8]={0};
    for(unsigned i=0;i<8;++i){cells[i].width=1;cells[i].grapheme_len=1;cells[i].codepoint='A';cells[i].attrs.fg=UINT32_MAX;}
    cells[1].attrs.flags=ESC_ATTR_BOLD;
    cells[2].attrs.flags=ESC_ATTR_ITALIC;
    cells[3].codepoint=' '; cells[4].codepoint='e'; cells[4].grapheme_len=2; cells[4].combining[0]=0x301;
#ifdef ESC_LITE_KB
    /* Dedicated KB suite tests supported combining sequences. This fixture
     * specifically exercises the replacement and direct paths. */
    cells[4].combining[0]=0x200d;
#endif
    cells[5].codepoint=0x754c; cells[5].width=2; cells[6].width=0;
    cells[7].attrs.flags=ESC_ATTR_HIDDEN;
    esc_cell_batch batch={0};batch.cells=cells;batch.cols=8;batch.rows=1;batch.cell_count=8;batch.fonts=f;
    size_t n;const esc_text_instance *g=esc_text_prepare(t,&batch,w,h,&n);
    CHECK(g&&n==5&&g[0].grid_x==0&&g[1].grid_x==1&&g[2].grid_x==2&&g[3].grid_x==4&&g[4].grid_x==5);
#ifdef ESC_LITE_REGULAR_ONLY
    CHECK(g[0].atlas_x==g[1].atlas_x&&g[0].atlas_y==g[1].atlas_y);
    CHECK(g[1].atlas_x==g[2].atlas_x&&g[1].atlas_y==g[2].atlas_y);
#else
    CHECK(g[0].atlas_x!=g[1].atlas_x||g[0].atlas_y!=g[1].atlas_y);
    CHECK(g[1].atlas_x!=g[2].atlas_x||g[1].atlas_y!=g[2].atlas_y);
#endif
    CHECK(g[3].glyph_w>0&&g[4].glyph_w>0);
    if (!esc_lite_glyph(f,0,0x754c)) {
        CHECK(g[3].atlas_x==g[4].atlas_x&&g[3].atlas_y==g[4].atlas_y);
    }
    int aw,ah,first,rows;const uint8_t *atlas=esc_text_atlas(t,&aw,&ah,&first,&rows);
    CHECK(atlas&&aw==512&&ah==512&&rows>0);
    bool gray=false; for(int i=0;i<aw*ah;++i) if(atlas[i]&&atlas[i]<255)gray=true; CHECK(gray);
    esc_text_instance saved[5];memcpy(saved,g,sizeof saved);
    g=esc_text_prepare(t,&batch,w,h,&n);CHECK(g&&n==5&&!memcmp(saved,g,sizeof saved));
    esc_text_atlas(t,&aw,&ah,&first,&rows); CHECK(rows==0&&esc_text_shape_count(t)==0);
    cells[0].attrs.fg=0x123456ff;g=esc_text_prepare(t,&batch,w,h,&n);CHECK(g&&g[0].atlas_x==saved[0].atlas_x&&g[0].atlas_y==saved[0].atlas_y);
    esc_text_atlas(t,&aw,&ah,&first,&rows);CHECK(rows==0);
    uint64_t generation=esc_text_generation(t);CHECK(esc_font_set_size(f,14,2));
    float w2,h2;esc_font_set_metrics(f,&w2,&h2,NULL);CHECK(w2>=w*1.8f&&h2>=h*1.8f);
    CHECK(esc_text_prepare(t,&batch,w2,h2,&n)&&esc_text_generation(t)!=generation);
    cells[0].grapheme_len=17;CHECK(!esc_text_prepare(t,&batch,w2,h2,&n)&&n==0);
    cells[0].grapheme_len=1;CHECK(esc_text_prepare(t,&batch,w2,h2,&n)&&n==5);
    esc_text_destroy(t);esc_font_set_destroy(f);
    puts("Lite real-font tests passed");return 0;
}
