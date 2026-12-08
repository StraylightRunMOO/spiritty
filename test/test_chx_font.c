/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_font.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    esc_font_set *fonts=esc_font_set_default(14,1);CHECK(fonts);
    esc_chx_font *f=esc_chx_font_create(fonts,12,20,512);CHECK(f);
    esc_chx_atlas_config cfg={256,256,12,20,64,64,esc_chx_font_mask,f};
    esc_chx_atlas *a=esc_chx_atlas_create(&cfg);CHECK(a);
    esc_chx_mask m;CHECK(esc_chx_atlas_mask(a,"A",1,1,0,&m)&&m.w==12&&m.h==20);
    bool ink=false;for(unsigned y=0;y<m.h;++y)for(unsigned x=0;x<m.w;++x)ink|=m.data[y*m.stride+x]!=0;CHECK(ink);
    CHECK(esc_chx_atlas_mask(a,"e\xcc\x81",3,1,0,&m)&&m.w==12);
    CHECK(esc_chx_atlas_mask(a,"\xe7\x95\x8c",3,2,0,&m)&&m.w==24);
    CHECK(esc_chx_atlas_mask(a," ",1,1,0,&m)&&!m.data);
    CHECK(esc_chx_atlas_mask(a,"\xe2\xa0\x80",3,1,0,&m)&&!m.data); /* Braille blank */
    CHECK(esc_chx_atlas_mask(a,"\xe2\x96\x88",3,1,0,&m)&&m.w==12&&m.h==20);
    for(unsigned y=0;y<m.h;++y)for(unsigned x=0;x<m.w;++x)CHECK(m.data[y*m.stride+x]==255);
    CHECK(esc_chx_atlas_mask(a,"\xe2\xa3\xbf",3,1,0,&m)&&m.w==12&&m.h==20);
    CHECK(!esc_chx_atlas_mask(a,"\xc0\x80",2,1,0,&m));
    esc_chx_atlas_ref r,q;CHECK(esc_chx_atlas_lookup(a,"A",1,1,0,&r));
    CHECK(esc_chx_atlas_lookup(a,"A",1,1,ESC_ATTR_REVERSE,&q)&&!memcmp(&r,&q,sizeof r));
    uint64_t gen=esc_chx_font_generation(f);CHECK(esc_font_set_size(fonts,15,1));CHECK(esc_chx_font_generation(f)!=gen);
    CHECK(esc_chx_atlas_reset(a));CHECK(esc_chx_atlas_lookup(a,"A",1,1,0,&r));
    esc_chx_atlas_destroy(a);esc_chx_font_destroy(f);esc_font_set_destroy(fonts);return 0;
}
