/* SPDX-License-Identifier: MIT */
#ifndef ESC_OWNER_BOX_H
#define ESC_OWNER_BOX_H
#include "text.h"
#include <math.h>
#include <string.h>
/* Rasterize tight glyph instances into a normalized owner box, nearest
 * sampling at pixel centers. Source-over coverage union in byte space.
 * Isolated owner only; clipping deliberately discards bearing overspill. */
static inline bool esc_owner_compose(uint8_t *dst,unsigned w,unsigned h,
    const uint8_t *atlas,unsigned aw,unsigned ah,const esc_text_instance *g,size_t n){
    if(!dst||!w||!h||w>512u||h>256u||!atlas||!aw||!ah||aw>4096u||ah>4096u||(!g&&n))return false;
    for(size_t i=0;i<n;++i){
        const esc_text_instance *p=g+i;
        if(!isfinite(p->bearing_x)||!isfinite(p->bearing_y)||!isfinite(p->glyph_w)||!isfinite(p->glyph_h)||
           !isfinite(p->atlas_x)||!isfinite(p->atlas_y)||!isfinite(p->atlas_w)||!isfinite(p->atlas_h)||
           !isfinite(p->grid_x)||!isfinite(p->grid_y)||p->grid_x!=0||p->grid_y!=0||
           p->glyph_w<=0||p->glyph_h<=0||p->atlas_x<0||p->atlas_y<0||p->atlas_w<1||p->atlas_h<1||
           p->atlas_x+p->atlas_w>(float)aw||p->atlas_y+p->atlas_h>(float)ah||
           floorf(p->atlas_x)!=p->atlas_x||floorf(p->atlas_y)!=p->atlas_y||
           floorf(p->atlas_w)!=p->atlas_w||floorf(p->atlas_h)!=p->atlas_h)return false;
    }
    memset(dst,0,(size_t)w*h);
    for(size_t i=0;i<n;++i){
        const esc_text_instance *p=g+i;
        for(unsigned y=0;y<h;++y){
            float v=((float)y+.5f-p->bearing_y)/p->glyph_h;
            if(v<0||v>=1)continue;
            unsigned ay=(unsigned)p->atlas_y+(unsigned)(v*p->atlas_h);
            if(ay>=(unsigned)(p->atlas_y+p->atlas_h))--ay;
            for(unsigned x=0;x<w;++x){
                float u=((float)x+.5f-p->bearing_x)/p->glyph_w;
                if(u<0||u>=1)continue;
                unsigned ax=(unsigned)p->atlas_x+(unsigned)(u*p->atlas_w);
                if(ax>=(unsigned)(p->atlas_x+p->atlas_w))--ax;
                unsigned s=atlas[(size_t)ay*aw+ax];uint8_t *d=dst+(size_t)y*w+x;
                *d=(uint8_t)(s+((unsigned)*d*(255u-s)+127u)/255u);
            }
        }
    }
    return true;
}
#endif
