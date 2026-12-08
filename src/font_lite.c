/* SPDX-License-Identifier: MIT */
/* Trusted built-in font backend. No arbitrary font data reaches stb. */
#include "font_internal.h"
#include "fonts_embed.h"
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>

static bool valid_size(float size, float scale) {
    return isfinite(size) && isfinite(scale) && size >= 1.0f && size <= 512.0f &&
        scale >= 0.25f && scale <= 8.0f && size * scale <= 1024.0f;
}
static float face_scale(const esc_font_set *f, const stbtt_fontinfo *face) {
    return stbtt_ScaleForMappingEmToPixels(face, f->size * f->scale);
}
static void metrics(esc_font_set *f) {
    const float px = f->size * f->scale;
    f->width = ceilf(px * 0.6f);
    f->height = ceilf(px * 1.3f);
    f->baseline = ceilf(px);
    if (f->count) {
        const stbtt_fontinfo *face = f->faces[0].face;
        int asc, desc, gap, adv, bearing;
        stbtt_GetFontVMetrics(face, &asc, &desc, &gap);
        stbtt_GetCodepointHMetrics(face, 'M', &adv, &bearing);
        float k = face_scale(f, face);
        f->width = fmaxf(1.0f, ceilf((float)adv * k));
        f->baseline = fmaxf(1.0f, ceilf((float)asc * k));
        f->height = fmaxf(f->baseline + 1.0f, ceilf(((float)asc - (float)desc + (float)gap) * k));
    }
    ++f->generation;
}
esc_font_set *esc_font_set_create(float size, float scale) {
    if (!valid_size(size, scale)) return NULL;
    esc_font_set *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    f->refs = 1; f->size = size; f->scale = scale;
    metrics(f); return f;
}
esc_font_set *esc_font_set_retain(esc_font_set *f) { if (f) ++f->refs; return f; }
void esc_font_set_destroy(esc_font_set *f) {
    if (!f || --f->refs) return;
    for (unsigned i=0; i<f->count; ++i) {
#ifdef ESC_LITE_KB
        esc_lite_kb_destroy(f->faces+i);
#endif
        free(f->faces[i].face);
    }
    free(f);
}
/* Deliberately reject public font bytes in Lite, even if they look valid.
 * stb does not validate nested table offsets. A superficial check is not enough. */
bool esc_font_set_add(esc_font_set *f, const uint8_t *bytes, size_t len, esc_font_style style) {
    (void)f; (void)bytes; (void)len; (void)style; return false;
}
/* Printable ASCII, box drawing + block elements, and Braille. The
 * direct table maps codepoints to font glyph IDs, not cell/atlas positions. */
static unsigned grid_slot(uint32_t cp) {
    if (cp>=0x20u && cp<=0x7eu) return (unsigned)(cp-0x20u);
    if (cp>=0x2500u && cp<=0x259fu) return 95u+(unsigned)(cp-0x2500u);
    if (cp>=0x2800u && cp<=0x28ffu) return 255u+(unsigned)(cp-0x2800u);
    return ESC_LITE_GRID_GLYPHS;
}
static bool add_builtin(esc_font_set *f, const uint8_t *bytes, size_t len, esc_font_style style) {
    esc_font_face next = {0};
    stbtt_fontinfo *face = calloc(1, sizeof *face);
    if (!face) return false;
    /* Embedded immutable bytes live for the process lifetime. No per-set copy. */
    if (!stbtt_InitFont(face, bytes, 0)) { free(face); return false; }
    next.face = face; next.len = len; next.style = style;
#ifdef ESC_LITE_KB
    next.trusted_bytes=bytes;
#endif
    if (face->numGlyphs<1 || face->numGlyphs>65535) { free(face); return false; }
    for (unsigned i=0;i<ESC_LITE_GRID_GLYPHS;++i) {
        uint32_t cp=i<95u?0x20u+i:i<255u?0x2500u+i-95u:0x2800u+i-255u;
        int glyph=stbtt_FindGlyphIndex(face,(int)cp);
        if(glyph<0||glyph>=face->numGlyphs) { free(face);return false; }
        next.grid_glyphs[i]=(uint16_t)glyph;
    }
    f->faces[f->count++] = next; metrics(f); return true;
}
esc_font_set *esc_font_set_default(float size, float scale) {
    esc_font_set *f = esc_font_set_create(size, scale);
    if (!f) return NULL;
    const uint8_t *data[] = {esc_font_data_0
#ifndef ESC_LITE_REGULAR_ONLY
        ,esc_font_data_1,esc_font_data_2,esc_font_data_3
#endif
    };
    const size_t lens[] = {sizeof esc_font_data_0
#ifndef ESC_LITE_REGULAR_ONLY
        ,sizeof esc_font_data_1,sizeof esc_font_data_2,sizeof esc_font_data_3
#endif
    };
    for (unsigned i=0;i<sizeof data/sizeof data[0];++i) if (!add_builtin(f,data[i],lens[i],(esc_font_style)i)) {
        esc_font_set_destroy(f); return NULL;
    }
    return f;
}
bool esc_font_set_size(esc_font_set *f, float size, float scale) {
    if (!f || !valid_size(size,scale)) return false;
    f->size=size; f->scale=scale; metrics(f); return true;
}
uint64_t esc_font_set_generation(const esc_font_set *f) { return f ? f->generation : 0; }
void esc_font_set_metrics(const esc_font_set *f,float *w,float *h,float *b) {
    if(w) *w=f?f->width:0.0f;
    if(h) *h=f?f->height:0.0f;
    if(b) *b=f?f->baseline:0.0f;
}
unsigned esc_lite_glyph(const esc_font_set *f,unsigned face,uint32_t cp) {
    if (!f || face>=f->count || cp>0x10ffffu || (cp>=0xd800u&&cp<=0xdfffu)) return 0;
    unsigned slot=grid_slot(cp);
    if(slot<ESC_LITE_GRID_GLYPHS) return f->faces[face].grid_glyphs[slot];
    return (unsigned)stbtt_FindGlyphIndex(f->faces[face].face,(int)cp);
}
unsigned esc_font_choose(esc_font_set *f,const esc_cell *cell) {
    esc_font_style style=(esc_font_style)(((cell->attrs.flags&ESC_ATTR_BOLD)?1:0)|((cell->attrs.flags&ESC_ATTR_ITALIC)?2:0));
    unsigned fallback=0;
    for(unsigned pass=0;pass<2;++pass) for(unsigned i=0;i<f->count;++i) {
        if(f->faces[i].style!=(pass?ESC_FONT_REGULAR:style)) continue;
        if(!pass) fallback=i;
        if(esc_lite_glyph(f,i,cell->codepoint)) return i;
    }
    return fallback;
}
bool esc_lite_raster(const esc_font_set *f,unsigned face,unsigned glyph,esc_lite_bitmap *out) {
    if(!f||face>=f->count||glyph>INT_MAX||!out) return false;
    const stbtt_fontinfo *font=f->faces[face].face;
    if(glyph>=(unsigned)font->numGlyphs) return false;
    float k=face_scale(f,font);
    int x0,y0,x1,y1;
    stbtt_GetGlyphBitmapBox(font,(int)glyph,k,k,&x0,&y0,&x1,&y1);
    if(x1<x0||y1<y0||x1-x0>4094||y1-y0>4094) return false;
    esc_lite_bitmap b={0}; b.w=x1-x0;b.h=y1-y0;b.left=x0;b.top=-y0;
    if(b.w&&b.h) {
        int w,h,x,y;
        b.pixels=stbtt_GetGlyphBitmap(font,k,k,(int)glyph,&w,&h,&x,&y);
        if(!b.pixels||w!=b.w||h!=b.h||x!=x0||y!=y0) { stbtt_FreeBitmap(b.pixels,NULL);return false; }
    }
    *out=b; return true;
}
void esc_lite_bitmap_free(esc_lite_bitmap *b) { stbtt_FreeBitmap(b->pixels,NULL); b->pixels=NULL; }

#ifdef ESC_LITE_KB
float esc_lite_em_scale(const esc_font_set *f,unsigned face) {
    return face_scale(f,f->faces[face].face);
}
#endif
