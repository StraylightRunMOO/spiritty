/* SPDX-License-Identifier: MIT */
#include "grid_glyph.h"
#include "text.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    uint8_t a[32*64],b[32*64];unsigned tested=0;
    for(unsigned w=7;w<=16;++w)for(unsigned h=13;h<=20;++h){
        for(uint32_t cp=0x2500;cp<=0x28ff;++cp){
            if(!esc_grid_glyph_supported(cp))continue;
            memset(a,0x5a,sizeof a);
            CHECK(esc_grid_glyph_raster(cp,w,h,a,32,sizeof a));++tested;
            for(unsigned y=0;y<h;++y)for(unsigned x=w;x<32;++x)CHECK(a[y*32+x]==0x5a);
            for(size_t i=h*32;i<sizeof a;++i)CHECK(a[i]==0x5a);
        }
        /* Straight lines and junctions sharing a light/heavy edge agree. */
        for(unsigned weight=0;weight<2;++weight){
            uint32_t hz=0x2500u+weight,v=0x2502u+weight,cross=weight?0x254bu:0x253cu;
            CHECK(esc_grid_glyph_raster(hz,w,h,a,32,sizeof a));
            CHECK(esc_grid_glyph_raster(cross,w,h,b,32,sizeof b));
            for(unsigned y=0;y<h;++y){CHECK(a[y*32]==b[y*32]);CHECK(a[y*32+w-1]==b[y*32+w-1]);}
            CHECK(esc_grid_glyph_raster(v,w,h,a,32,sizeof a));
            CHECK(!memcmp(a,b,w));CHECK(!memcmp(a+(h-1)*32,b+(h-1)*32,w));
        }
    }
    CHECK(tested==416u*80u);
    /* Powerline separators must span the cell and mirror exactly. */
    for(unsigned w=7;w<=16;++w)for(unsigned h=13;h<=20;++h){
        for(uint32_t cp=0xe0b0u;cp<=0xe0b1u;++cp){
            memset(a,0x5a,sizeof a);memset(b,0x5a,sizeof b);
            CHECK(esc_grid_glyph_raster(cp,w,h,a,32,sizeof a));
            CHECK(esc_grid_glyph_raster(cp+2u,w,h,b,32,sizeof b));
            unsigned covered=0;
            for(unsigned y=0;y<h;++y){
                for(unsigned x=0;x<w;++x){
                    CHECK(a[y*32+x]==b[y*32+w-1u-x]);
                    covered+=a[y*32+x];
                }
                for(unsigned x=w;x<32;++x)CHECK(a[y*32+x]==0x5a);
            }
            CHECK(covered>0 && covered<255u*w*h);
            for(size_t i=h*32;i<sizeof a;++i)CHECK(a[i]==0x5a);
        }
    }
    CHECK(esc_grid_glyph_raster(0xe0b0u,8,16,a,32,sizeof a));
    CHECK(a[7*32]==255 && a[7*32+7]>0 && a[7]==0);
    CHECK(!esc_grid_glyph_supported(0xe0b4u));
    /* Double corner and T shape connect both lanes to matching straight edges. */
    CHECK(esc_grid_glyph_raster(0x2554,16,32,a,32,sizeof a));
    CHECK(esc_grid_glyph_raster(0x2550,16,32,b,32,sizeof b));
    for(unsigned y=0;y<32;++y)CHECK(a[y*32+15]==b[y*32+15]);
    CHECK(esc_grid_glyph_raster(0x2551,16,32,b,32,sizeof b));
    CHECK(!memcmp(a+31*32,b+31*32,16));
    CHECK(esc_grid_glyph_raster(0x2560,16,32,a,32,sizeof a));
    CHECK(!memcmp(a,b,16)&&!memcmp(a+31*32,b+31*32,16));
    CHECK(esc_grid_glyph_raster(0x256d,16,32,a,32,sizeof a));
    CHECK(esc_grid_glyph_raster(0x2500,16,32,b,32,sizeof b));
    for(unsigned y=0;y<32;++y)CHECK(a[y*32+15]==b[y*32+15]);
    CHECK(esc_grid_glyph_raster(0x2502,16,32,b,32,sizeof b));
    CHECK(!memcmp(a+31*32,b+31*32,16));
    static const unsigned bit[2][4]={{0,1,2,6},{3,4,5,7}};
    for(unsigned mask=0;mask<256;++mask){
        CHECK(esc_grid_glyph_raster(0x2800u+mask,16,32,a,32,sizeof a));
        for(unsigned c=0;c<2;++c)for(unsigned r=0;r<4;++r)
            CHECK((a[(r*8+4)*32+c*8+4]>0)==((mask&(1u<<bit[c][r]))!=0));
    }
    CHECK(esc_grid_glyph_raster(0x2588,16,32,a,32,sizeof a));
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<16;++x)CHECK(a[y*32+x]==255);
    CHECK(esc_grid_glyph_raster(0x2584,16,32,a,32,sizeof a));
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<16;++x)CHECK(a[y*32+x]==(y>=16?255:0));
    CHECK(esc_grid_glyph_raster(0x259a,16,32,a,32,sizeof a));
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<16;++x)CHECK(a[y*32+x]==((x<8)==(y<16)?255:0));
    memset(a,0x5a,sizeof a);CHECK(!esc_grid_glyph_raster(0x2588,16,32,a,32,100));
    CHECK(!esc_grid_glyph_raster(0x2588,0,32,a,32,sizeof a));
    CHECK(!esc_grid_glyph_raster(0x2600,16,32,a,32,sizeof a));
    for(size_t i=0;i<sizeof a;++i)CHECK(a[i]==0x5a);
#ifdef ESC_FONT_LITE
    esc_font_set *f=esc_font_set_default(14,1);CHECK(f);
    esc_text *t=esc_text_create(f,512);CHECK(t);
    esc_cell cells[7]={0};
    uint32_t cps[]={0x28a5u,0x2588u,0x2500u,0xe0b0u,0xe0b1u,0xe0b2u,0xe0b3u};
    for(unsigned i=0;i<7;++i){cells[i].codepoint=cps[i];cells[i].width=1;cells[i].grapheme_len=1;cells[i].attrs.fg=UINT32_MAX;}
    esc_cell_batch batch={0};batch.cells=cells;batch.cols=7;batch.rows=1;batch.cell_count=7;batch.fonts=f;
    size_t n;const esc_text_instance *g=esc_text_prepare(t,&batch,8,16,&n);CHECK(g&&n==7);
    int aw,ah,first,rows;const uint8_t *atlas=esc_text_atlas(t,&aw,&ah,&first,&rows);CHECK(atlas&&rows>0);
    for(unsigned i=0;i<7;++i){CHECK(g[i].glyph_w==8&&g[i].glyph_h==16&&g[i].bearing_x==0&&g[i].bearing_y==0);
        CHECK(esc_grid_glyph_raster(cps[i],8,16,a,32,sizeof a));
        for(unsigned y=0;y<16;++y)CHECK(!memcmp(a+y*32,atlas+((size_t)g[i].atlas_y+y)*(size_t)aw+(size_t)g[i].atlas_x,8));}
    uint64_t generation=esc_text_generation(t);CHECK(esc_text_prepare(t,&batch,9,17,&n));CHECK(esc_text_generation(t)!=generation);
    CHECK(esc_text_shape_count(t)==0);esc_text_destroy(t);esc_font_set_destroy(f);
#endif
    printf("%u masks rasterized across dimensions\n",tested);return 0;
}
