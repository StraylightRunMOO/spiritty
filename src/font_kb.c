/* SPDX-License-Identifier: MIT */
#include "font_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <kb_text_shape.h>

void esc_lite_kb_destroy(esc_font_face *face) {
    if(face->kb)kbts_DestroyShapeContext(face->kb);
    free(face->kb_bytes);face->kb=NULL;face->kb_bytes=NULL;
}
static bool scalar(uint32_t cp) {
    return cp>=0x20u&&!(cp>=0x7fu&&cp<=0x9fu)&&cp<=0x10ffffu&&!(cp>=0xd800u&&cp<=0xdfffu);
}
bool esc_lite_shape(esc_font_set *f,unsigned face,const esc_cell *cell,
                    esc_lite_shaped out[16],unsigned *count) {
    *count=0;
    if(face>=f->count||cell->grapheme_len<2||cell->grapheme_len>16)return false;
    /* Restrict the initial adapter to complete isolated graphemes. Reject
     * unsupported scalars and ZWJ/VS sequences rather than silently dropping ink. */
    for(unsigned i=0;i<cell->grapheme_len;++i){
        uint32_t cp=i?cell->combining[i-1u]:cell->codepoint;
        if(!scalar(cp)||cp==0x200du||(cp>=0xfe00u&&cp<=0xfe0fu)||(cp>=0xe0100u&&cp<=0xe01efu)||!esc_lite_glyph(f,face,cp))return false;
    }
    esc_font_face *p=f->faces+face;
    if(!p->kb){
        if(!p->trusted_bytes||p->len>INT_MAX)return false;
        p->kb_bytes=malloc(p->len);if(!p->kb_bytes)return false;
        memcpy(p->kb_bytes,p->trusted_bytes,p->len);
        p->kb=kbts_CreateShapeContext(NULL,NULL);
        if(!p->kb||!kbts_ShapePushFontFromMemory(p->kb,p->kb_bytes,(int)p->len,0)){
            esc_lite_kb_destroy(p);return false;
        }
    }
    kbts_shape_context *ctx=p->kb;
    kbts_ShapeBegin(ctx,KBTS_DIRECTION_DONT_KNOW,KBTS_LANGUAGE_DONT_KNOW);
    kbts_ShapePushFeature(ctx,KBTS_FEATURE_TAG_liga,0);
    kbts_ShapePushFeature(ctx,KBTS_FEATURE_TAG_clig,0);
    kbts_ShapePushFeature(ctx,KBTS_FEATURE_TAG_dlig,0);
    kbts_ShapePushFeature(ctx,KBTS_FEATURE_TAG_calt,0);
    kbts_ShapeCodepoint(ctx,(int)cell->codepoint);
    for(unsigned i=1;i<cell->grapheme_len;++i)kbts_ShapeCodepoint(ctx,(int)cell->combining[i-1u]);
    kbts_ShapeEnd(ctx);
    kbts_run run;unsigned n=0;float scale=esc_lite_em_scale(f,face),pen=0.0f;
    bool ok=true;
    while(kbts_ShapeRun(ctx,&run)){
        kbts_glyph *g;
        while(kbts_GlyphIteratorNext(&run.Glyphs,&g)){
            if(n==16||!g->Id||g->AdvanceY){ok=false;break;}
            float advance=(float)g->AdvanceX*scale;
            out[n++]=(esc_lite_shaped){g->Id,pen+(float)g->OffsetX*scale,(float)g->OffsetY*scale,advance};
            pen+=advance;
        }
        if(!ok)break;
    }
    if(kbts_ShapeError(ctx)!=KBTS_SHAPE_ERROR_NONE||!ok){esc_lite_kb_destroy(p);return false;}
    *count=n;return n!=0;
}
