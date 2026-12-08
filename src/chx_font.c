/* SPDX-License-Identifier: MIT */
#include "escapade/escapade_chx_font.h"
#include "owner_box.h"
#include "grid_glyph.h"
#include <stdlib.h>
struct esc_chx_font {esc_font_set *fonts;esc_text *text;uint8_t *mask;uint16_t w,h;};
esc_chx_font *esc_chx_font_create(esc_font_set *fonts,uint16_t w,uint16_t h,unsigned size){
    if(!w||!h||w>256u||h>256u)return NULL;
    esc_chx_font *f=calloc(1,sizeof *f);if(!f)return NULL;
    f->fonts=fonts?esc_font_set_retain(fonts):esc_font_set_default(14,1);
    f->w=w;f->h=h;f->mask=malloc((size_t)w*2u*h);
    if(f->fonts)f->text=esc_text_create(f->fonts,size);
    if(!f->text||!f->mask){esc_chx_font_destroy(f);return NULL;}return f;
}
void esc_chx_font_destroy(esc_chx_font *f){if(f){esc_text_destroy(f->text);esc_font_set_destroy(f->fonts);free(f->mask);free(f);}}
uint64_t esc_chx_font_generation(const esc_chx_font *f){return f?esc_font_set_generation(f->fonts):0;}
static bool decode(const char *s,size_t n,esc_cell *c){
    size_t i=0;unsigned count=0;
    while(i<n){
        uint32_t cp=(uint8_t)s[i++];unsigned more=0;uint32_t min=0;
        if(cp<0x80u){}
        else if(cp>=0xc2u&&cp<=0xdfu){cp&=31u;more=1;min=0x80u;}
        else if(cp>=0xe0u&&cp<=0xefu){cp&=15u;more=2;min=0x800u;}
        else if(cp>=0xf0u&&cp<=0xf4u){cp&=7u;more=3;min=0x10000u;}
        else return false;
        if(more>n-i)return false;
        for(unsigned j=0;j<more;++j){uint8_t b=(uint8_t)s[i++];if((b&0xc0u)!=0x80u)return false;cp=(cp<<6)|(b&63u);}
        if(cp<min||cp>0x10ffffu||(cp>=0xd800u&&cp<=0xdfffu)||cp<0x20u||(cp>=0x7fu&&cp<=0x9fu)||count==16u)return false;
        if(count)c->combining[count-1u]=cp;else c->codepoint=cp;++count;
    }
    c->grapheme_len=(uint8_t)count;return count!=0;
}
bool esc_chx_font_mask(void *ctx,const char *text,size_t len,uint8_t columns,uint16_t flags,esc_chx_mask *out){
    esc_chx_font *f=ctx;if(!f||!text||!len||len>255u||!out||(columns!=1&&columns!=2))return false;
    esc_cell cells[2]={{0}};
    if(!decode(text,len,cells))return false;
    if(columns==1 && cells[0].grapheme_len==1 && esc_grid_glyph_supported(cells[0].codepoint)) {
        if(cells[0].codepoint==0x2800u){*out=(esc_chx_mask){0};return true;}
        if(!esc_grid_glyph_raster(cells[0].codepoint,f->w,f->h,f->mask,f->w,(size_t)f->w*f->h))return false;
        *out=(esc_chx_mask){f->mask,f->w,f->h,f->w,(size_t)f->w*f->h};return true;
    }
    cells[0].width=columns;cells[0].attrs.flags=flags&(ESC_ATTR_BOLD|ESC_ATTR_ITALIC);cells[0].attrs.fg=UINT32_MAX;
    esc_cell_batch b={0};b.cells=cells;b.cols=columns;b.rows=1;b.cell_count=columns;b.fonts=f->fonts;
    size_t n=0;const esc_text_instance *g=esc_text_prepare(f->text,&b,(float)f->w,(float)f->h,&n);
    if(!g||esc_text_exhausted(f->text))return false;
    if(!n){*out=(esc_chx_mask){0};return true;}
    int aw,ah,first,rows;const uint8_t *atlas=esc_text_atlas(f->text,&aw,&ah,&first,&rows);
    unsigned w=(unsigned)f->w*columns;
    if(aw<=0||ah<=0||!esc_owner_compose(f->mask,w,f->h,atlas,(unsigned)aw,(unsigned)ah,g,n))return false;
    *out=(esc_chx_mask){f->mask,w,f->h,w,(size_t)w*f->h};return true;
}
