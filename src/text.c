/* Shared CPU glyph preparation for GL 3.3 and WebGL2. Atlas cache lifetime is
 * independent of GL objects. Eviction happens only between complete frames. */
#include "font_internal.h"
#include "renderer_batch.h"
#include "text_storage.h"
#include "grid_glyph.h"
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#define ESC_GLYPH_CACHE_MAX 8192
#define ESC_GLYPH_HASH_SIZE (ESC_GLYPH_CACHE_MAX * 2u)
typedef struct {
    unsigned face, glyph;
    int x, y, w, h, left, top;
} esc_cached_glyph;
struct esc_text {
    esc_font_set *fonts;
    uint64_t font_generation, generation, shapes;
    unsigned atlas_size;
    uint8_t *pixels;
    int x, y, shelf, dirty_first, dirty_last;
    bool exhausted;
    esc_cached_glyph cache[ESC_GLYPH_CACHE_MAX];
    unsigned cached;
    uint16_t glyph_index[ESC_GLYPH_HASH_SIZE];
#ifndef ESC_FONT_LITE
    hb_buffer_t *hb;
#endif
    esc_text_storage *row_cache;
    size_t row_capacity;
    esc_cell *previous;
    size_t previous_count, previous_capacity;
    esc_text_storage packed;
    float cw, ch;
    int cols, rows;
};
static void esc_text_reset(esc_text *t) {
    memset(t->pixels, 0, (size_t)t->atlas_size * t->atlas_size);
    t->x = t->y = t->shelf = 0;
    t->cached = 0;
    memset(t->glyph_index, 0, sizeof t->glyph_index);
    t->exhausted = false;
    t->dirty_first = 0;
    t->dirty_last = (int)t->atlas_size;
    ++t->generation;
    t->font_generation = t->fonts->generation;
    t->previous_count = 0;
}
esc_text *esc_text_create(esc_font_set *fonts, unsigned size) {
    if (!size)
        size = 2048;
    if (size < 64 || size > 4096)
        return NULL;
    esc_text *t = calloc(1, sizeof *t);
    if (!t)
        return NULL;
    t->fonts = fonts ? esc_font_set_retain(fonts) : esc_font_set_default(14, 1);
    t->pixels = calloc((size_t)size, size);
    t->atlas_size = size;
#ifndef ESC_FONT_LITE
    t->hb = hb_buffer_create();
    if (!t->fonts || !t->pixels || !hb_buffer_allocation_successful(t->hb)) {
#else
    if (!t->fonts || !t->pixels) {
#endif
        esc_text_destroy(t);
        return NULL;
    }
    esc_text_reset(t);
    return t;
}
void esc_text_destroy(esc_text *t) {
    if (!t)
        return;
    esc_font_set_destroy(t->fonts);
#ifndef ESC_FONT_LITE
    hb_buffer_destroy(t->hb);
#endif
    free(t->pixels);
    free(t->previous);
    esc_text_storage_destroy(&t->packed);
    for (size_t r = 0; r < t->row_capacity; ++r)
        esc_text_storage_destroy(t->row_cache + r);
    free(t->row_cache);
    free(t);
}
static esc_cached_glyph *esc_text_glyph(esc_text *t, unsigned face, unsigned glyph) {
    uint32_t hash = (uint32_t)glyph * UINT32_C(0x9e3779b1) ^ (uint32_t)face * UINT32_C(0x85ebca6b);
    hash ^= hash >> 16u;
    unsigned slot = hash & (ESC_GLYPH_HASH_SIZE - 1u);
    while (t->glyph_index[slot]) {
        unsigned i = t->glyph_index[slot] - 1u;
        if (t->cache[i].face == face && t->cache[i].glyph == glyph)
            return &t->cache[i];
        slot = (slot + 1u) & (ESC_GLYPH_HASH_SIZE - 1u);
    }
    if (t->cached == ESC_GLYPH_CACHE_MAX) {
        t->exhausted = true;
        return t->cached ? &t->cache[0] : NULL;
    }
#ifdef ESC_FONT_LITE
    esc_lite_bitmap b;
    if (!esc_lite_raster(t->fonts, face, glyph, &b)) return NULL;
    int w=b.w,h=b.h,size=(int)t->atlas_size;
#else
    FT_Face f = t->fonts->faces[face].face;
    if (FT_Load_Glyph(f, glyph, FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL) ||
        FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL))
        return NULL;
    FT_Bitmap *b = &f->glyph->bitmap;
    int w = (int)b->width, h = (int)b->rows, size = (int)t->atlas_size;
#endif
    if (t->x + w + 2 > size) {
        t->x = 0;
        t->y += t->shelf;
        t->shelf = 0;
    }
    if (w + 2 > size || t->y + h + 2 > size) {
#ifdef ESC_FONT_LITE
        esc_lite_bitmap_free(&b);
#endif
        t->exhausted = true;
        return t->cached ? &t->cache[0] : NULL;
    }
    esc_cached_glyph *g = &t->cache[t->cached++];
    t->glyph_index[slot] = (uint16_t)t->cached;
#ifdef ESC_FONT_LITE
    *g = (esc_cached_glyph){face,glyph,t->x+1,t->y+1,w,h,b.left,b.top};
    if (w && h) for (int y=0;y<h;++y)
        memcpy(t->pixels+(size_t)(g->y+y)*t->atlas_size+(size_t)g->x,
               b.pixels+(size_t)y*(size_t)w,(size_t)w);
    esc_lite_bitmap_free(&b);
#else
    *g = (esc_cached_glyph){
        face, glyph, t->x + 1, t->y + 1, w, h, f->glyph->bitmap_left, f->glyph->bitmap_top};
    for (int y = 0; y < h; ++y) {
        const uint8_t *src = b->buffer + (b->pitch >= 0 ? y : (h - 1 - y)) * abs(b->pitch);
        for (int x = 0; x < w; ++x)
            t->pixels[(size_t)(g->y + y) * t->atlas_size + (size_t)(g->x + x)] =
                b->pixel_mode == FT_PIXEL_MODE_GRAY ? src[x]
                                                    : (src[x / 8] & (0x80 >> (x % 8)) ? 255 : 0);
    }
#endif
    if (g->y < t->dirty_first)
        t->dirty_first = g->y;
    if (g->y + h > t->dirty_last)
        t->dirty_last = g->y + h;
    t->x += w + 2;
    if (h + 2 > t->shelf)
        t->shelf = h + 2;
    return g;
}
/* Procedural glyphs use a disjoint synthetic glyph namespace. Their cache
 * is invalidated whenever the cell dimensions change. */
#ifdef ESC_FONT_LITE
static esc_cached_glyph *esc_text_grid(esc_text *t, uint32_t cp) {
    unsigned glyph = (unsigned)cp, face = UINT_MAX;
    unsigned slot = (glyph * UINT32_C(0x9e3779b1) ^ face * UINT32_C(0x85ebca6b));
    slot ^= slot >> 16u; slot &= ESC_GLYPH_HASH_SIZE - 1u;
    while (t->glyph_index[slot]) {
        esc_cached_glyph *g=&t->cache[t->glyph_index[slot]-1u];
        if(g->face==face&&g->glyph==glyph)return g;
        slot=(slot+1u)&(ESC_GLYPH_HASH_SIZE-1u);
    }
    if(t->cw>1024.0f||t->ch>1024.0f)return NULL;
    int w=(int)ceilf(t->cw),h=(int)ceilf(t->ch),size=(int)t->atlas_size;
    if(t->x+w+2>size){t->x=0;t->y+=t->shelf;t->shelf=0;}
    if(t->cached==ESC_GLYPH_CACHE_MAX||w+2>size||t->y+h+2>size){t->exhausted=true;return NULL;}
    int x=t->x+1,y=t->y+1;
    size_t offset=(size_t)y*t->atlas_size+(size_t)x;
    if(!esc_grid_glyph_raster(cp,(unsigned)w,(unsigned)h,t->pixels+offset,t->atlas_size,
                             (size_t)size*(size_t)size-offset))return NULL;
    esc_cached_glyph *g=&t->cache[t->cached++];
    *g=(esc_cached_glyph){face,glyph,x,y,w,h,0,0};t->glyph_index[slot]=(uint16_t)t->cached;
    if(y<t->dirty_first)t->dirty_first=y;
    if(y+h>t->dirty_last)t->dirty_last=y+h;
    t->x+=w+2;if(h+2>t->shelf)t->shelf=h+2;
    return g;
}
#endif
static void esc_text_color(uint32_t c, float *out) {
    out[0] = (float)((c >> 24) & 255) / 255;
    out[1] = (float)((c >> 16) & 255) / 255;
    out[2] = (float)((c >> 8) & 255) / 255;
    out[3] = (float)(c & 255) / 255;
}
#ifdef ESC_LITE_KB
static bool esc_text_emit_kb(esc_text *t,const esc_cell *cell,unsigned face,int c,int row,
                             esc_text_storage *storage,size_t limit,bool *handled) {
    esc_lite_shaped shaped[16];unsigned n=0;*handled=false;
    if(!esc_lite_shape(t->fonts,face,cell,shaped,&n))return true;
    ++t->shapes;
    esc_cached_glyph *cache[16];float lo=0.0f,hi=0.0f;bool ink=false;
    for(unsigned i=0;i<n;++i){
        cache[i]=esc_text_glyph(t,face,shaped[i].glyph);
        if(!cache[i]||t->exhausted)return false;
        if(!cache[i]->w||!cache[i]->h)continue;
        ink=true;
        float x=shaped[i].x+(float)cache[i]->left;
        lo=fminf(lo,x);hi=fmaxf(hi,x+(float)cache[i]->w);
    }
    if(!ink)return true;
    float avail=(float)cell->width*t->cw;
    float factor=hi-lo>avail?avail/(hi-lo):1.0f;
    if(!esc_text_storage_reserve(storage,storage->count+n,limit))return false;
    for(unsigned i=0;i<n;++i){
        const esc_cached_glyph *g=cache[i];if(!g->w||!g->h)continue;
        esc_text_instance *o=storage->data+storage->count++;memset(o,0,sizeof *o);
        o->grid_x=(float)c;o->grid_y=(float)row;
        o->glyph_w=(float)g->w*factor;o->glyph_h=(float)g->h;
        o->bearing_x=(shaped[i].x+(float)g->left-lo)*factor;
        o->bearing_y=t->fonts->baseline-(float)g->top-shaped[i].y;
        o->atlas_x=(float)g->x;o->atlas_y=(float)g->y;o->atlas_w=(float)g->w;o->atlas_h=(float)g->h;
        esc_text_color(cell->attrs.fg,o->fg);esc_text_color(cell->attrs.bg,o->bg);
        if(cell->attrs.flags&ESC_ATTR_REVERSE){float temp[4];memcpy(temp,o->fg,sizeof temp);memcpy(o->fg,o->bg,sizeof temp);memcpy(o->bg,temp,sizeof temp);}
        if(cell->attrs.flags&ESC_ATTR_DIM)o->fg[3]*=0.5f;
    }
    *handled=true;return true;
}
#endif
static bool esc_text_shape_row(esc_text *t, const esc_cell *cells, int row, int cols,
                               esc_text_storage *storage) {
    storage->count = 0;
    const size_t limit = (size_t)cols * 16u;
    for (int c = 0; c < cols; ++c)
        if (cells[c].grapheme_len > 16u || cells[c].width > 2u)
            return false;
#ifdef ESC_FONT_LITE
    /* Direct grid path; optional KB handles isolated covered graphemes.
     * No cross-owner shaping or bidi reordering in Lite. */
    for (int c=0;c<cols;++c) {
        const esc_cell *cell=cells+c;
        if (!cell->width || (cell->attrs.flags&ESC_ATTR_HIDDEN) ||
            ((cell->codepoint==' ' || cell->codepoint==0x2800u) && cell->grapheme_len<=1)) continue;
        bool procedural=cell->width==1 && cell->grapheme_len<=1 && cell->codepoint>=0x2500u &&
            t->cw<=1024.0f && t->ch<=1024.0f && esc_grid_glyph_supported(cell->codepoint);
        unsigned face=procedural?0u:esc_font_choose(t->fonts,cell);
#ifdef ESC_LITE_KB
        if(cell->grapheme_len>1){bool handled;
            if(!esc_text_emit_kb(t,cell,face,c,row,storage,limit,&handled))return false;
            if(handled)continue;
        }
#endif
        uint32_t cp=cell->grapheme_len>1?0xfffdu:cell->codepoint;
        unsigned glyph=procedural?0u:esc_lite_glyph(t->fonts,face,cp);
        /* Some subset fonts have an empty .notdef. Prefer the visible
         * replacement glyph, preserving the original logical cell. */
        if (!glyph) glyph=esc_lite_glyph(t->fonts,face,0xfffdu);
        if (!glyph) glyph=esc_lite_glyph(t->fonts,face,0x25a1u);
        if (!glyph) glyph=esc_lite_glyph(t->fonts,face,0x3fu);
        esc_cached_glyph *g=procedural?esc_text_grid(t,cell->codepoint):esc_text_glyph(t,face,glyph);
        if (!g) return false;
        if (!g->w || !g->h) continue;
        if (!esc_text_storage_reserve(storage,storage->count+1u,limit)) return false;
        esc_text_instance *out=&storage->data[storage->count++];
        memset(out,0,sizeof *out);
        float available=(float)cell->width*t->cw;
        float factor=(float)g->w>available?available/(float)g->w:1.0f;
        out->grid_x=(float)c;out->grid_y=(float)row;
        out->glyph_w=(float)g->w*factor;out->glyph_h=(float)g->h;
        out->bearing_x=(float)g->left*factor;out->bearing_y=t->fonts->baseline-(float)g->top;
        if(procedural){out->glyph_w=t->cw;out->glyph_h=t->ch;out->bearing_x=out->bearing_y=0.0f;}
        out->atlas_x=(float)g->x;out->atlas_y=(float)g->y;
        out->atlas_w=(float)g->w;out->atlas_h=(float)g->h;
        esc_text_color(cell->attrs.fg,out->fg);esc_text_color(cell->attrs.bg,out->bg);
        if(cell->attrs.flags&ESC_ATTR_REVERSE) {
            float temp[4];memcpy(temp,out->fg,sizeof temp);memcpy(out->fg,out->bg,sizeof temp);memcpy(out->bg,temp,sizeof temp);
        }
        if(cell->attrs.flags&ESC_ATTR_DIM) out->fg[3]*=0.5f;
    }
#else
    int start = 0;
    while (start < cols) {
        if (!cells[start].width) {
            ++start;
            continue;
        }
        unsigned face = esc_font_choose(t->fonts, &cells[start]);
        hb_script_t script =
            hb_unicode_script(hb_unicode_funcs_get_default(), cells[start].codepoint);
        int end = start + 1;
        while (end < cols) {
            if (cells[end].width) {
                hb_script_t next =
                    hb_unicode_script(hb_unicode_funcs_get_default(), cells[end].codepoint);
                if (esc_font_choose(t->fonts, &cells[end]) != face ||
                    (next != script && next != HB_SCRIPT_COMMON && next != HB_SCRIPT_INHERITED))
                    break;
            }
            ++end;
        }
        hb_buffer_clear_contents(t->hb);
        hb_buffer_set_content_type(t->hb, HB_BUFFER_CONTENT_TYPE_UNICODE);
        bool rtl = hb_script_get_horizontal_direction(script) == HB_DIRECTION_RTL;
        /* Blank padding belongs to the terminal grid, not the shaped run:
         * including it would push a short RTL word to the far edge of a row. */
        if (rtl)
            while (end > start + 1 && cells[end - 1].codepoint == ' ' &&
                   cells[end - 1].grapheme_len <= 1)
                --end;
        hb_buffer_set_direction(t->hb, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        /* Directional shaping stays inside this script run's columns.
         * Paragraph bidi resolution and embedding controls are post-v1. */
        hb_buffer_set_script(t->hb, script);
        hb_buffer_set_language(t->hb, hb_language_from_string("und", -1));
        for (int c = start; c < end; ++c)
            if (cells[c].width) {
                hb_buffer_add(t->hb, cells[c].codepoint, (unsigned)c);
                for (unsigned j = 1; j < cells[c].grapheme_len; ++j)
                    hb_buffer_add(t->hb, cells[c].combining[j - 1], (unsigned)c);
            }
        hb_feature_t features[] = {{HB_TAG('l', 'i', 'g', 'a'), 0, 0, UINT_MAX},
                                   {HB_TAG('c', 'l', 'i', 'g'), 0, 0, UINT_MAX},
                                   {HB_TAG('d', 'l', 'i', 'g'), 0, 0, UINT_MAX},
                                   {HB_TAG('c', 'a', 'l', 't'), 0, 0, UINT_MAX}};
        hb_shape(t->fonts->faces[face].hb, t->hb, features, 4);
        ++t->shapes;
        if (!hb_buffer_allocation_successful(t->hb))
            return false;
        unsigned n = 0;
        hb_glyph_info_t *info = hb_buffer_get_glyph_infos(t->hb, &n);
        hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(t->hb, NULL);
        float run_advance = 0;
        if (rtl)
            for (unsigned i = 0; i < n; ++i)
                run_advance += (float)pos[i].x_advance / 64;
        float pen = 0;
        unsigned last = UINT_MAX, group_first = 0;
        for (unsigned i = 0; i < n; ++i) {
            unsigned col = info[i].cluster;
            if (col >= (unsigned)cols)
                continue;
            if (col != last) {
                if (!rtl)
                    pen = 0;
                last = col;
                group_first = i;
            }
            const esc_cell *cell = &cells[col];
            esc_cached_glyph *g = esc_text_glyph(t, face, info[i].codepoint);
            if (!g)
                return false;
            if (!g->w || !g->h || (cell->attrs.flags & ESC_ATTR_HIDDEN) ||
                (cell->codepoint == ' ' && cell->grapheme_len <= 1)) {
                pen += (float)pos[i].x_advance / 64;
                continue;
            }
            float advance = 0;
            unsigned next_col = (unsigned)end, group_end = group_first;
            while (group_end < n && info[group_end].cluster == col) {
                advance += (float)pos[group_end].x_advance / 64;
                ++group_end;
            }
            if (!rtl && group_end < n)
                next_col = info[group_end].cluster;
            if (rtl && group_first > 0)
                next_col = info[group_first - 1].cluster;
            float available = (float)(next_col > col ? next_col - col : cell->width) * t->cw;
            /* Joining scripts need continuous HarfBuzz advances. Constrain
             * the complete RTL run to its written columns, preserving joins
             * instead of inserting grid padding between connected letters. */
            if (rtl) {
                advance = run_advance;
                available = (float)(end - start) * t->cw;
            }
            float factor = advance > available ? available / advance : 1;
            if (!esc_text_storage_reserve(storage, storage->count + 1u, limit))
                return false;
            esc_text_instance *out = &storage->data[storage->count++];
            memset(out, 0, sizeof *out);
            out->grid_x = rtl ? (float)start : (float)col;
            out->grid_y = (float)row;
            out->glyph_w = (float)g->w * factor;
            out->glyph_h = (float)g->h;
            out->bearing_x = (pen + (float)pos[i].x_offset / 64 + (float)g->left) * factor;
            out->bearing_y = t->fonts->baseline - (float)g->top - (float)pos[i].y_offset / 64;
            out->atlas_x = (float)g->x;
            out->atlas_y = (float)g->y;
            out->atlas_w = (float)g->w;
            out->atlas_h = (float)g->h;
            esc_text_color(cell->attrs.fg, out->fg);
            esc_text_color(cell->attrs.bg, out->bg);
            if (cell->attrs.flags & ESC_ATTR_REVERSE) {
                float temp[4];
                memcpy(temp, out->fg, sizeof temp);
                memcpy(out->fg, out->bg, sizeof temp);
                memcpy(out->bg, temp, sizeof temp);
            }
            if (cell->attrs.flags & ESC_ATTR_DIM)
                out->fg[3] *= 0.5f;
            pen += (float)pos[i].x_advance / 64;
        }
        start = end;
    }
#endif
    return true;
}
const esc_text_instance *esc_text_prepare(esc_text *t, const esc_cell_batch *b, float cw, float ch,
                                          size_t *count) {
    if (!count) return NULL;
    *count = 0;
    if (!t || !isfinite(cw) || !isfinite(ch) || cw <= 0.0f || ch <= 0.0f ||
        !esc_renderer_batch_valid(b, 1u, sizeof(esc_text_instance)))
        return NULL;
    if (b->fonts && b->fonts != t->fonts) {
        esc_font_set_destroy(t->fonts);
        t->fonts = esc_font_set_retain(b->fonts);
        esc_text_reset(t);
    }
    if (!t->fonts->count)
        return NULL;
    if (t->font_generation != t->fonts->generation || t->exhausted || t->cw != cw || t->ch != ch)
        esc_text_reset(t);
    if (t->previous_count == b->cell_count && t->cols == b->cols && t->rows == b->rows &&
        t->cw == cw && t->ch == ch &&
        !memcmp(t->previous, b->cells, b->cell_count * sizeof(esc_cell))) {
        *count = t->packed.count;
        return t->packed.data;
    }
    if (b->cell_count > SIZE_MAX / (16u * sizeof(esc_text_instance)))
        return NULL;
    const size_t limit = b->cell_count * 16u;
    if (b->cell_count > t->previous_capacity) {
        esc_cell *previous = realloc(t->previous, b->cell_count * sizeof *previous);
        if (!previous)
            return NULL;
        t->previous = previous;
        t->previous_capacity = b->cell_count;
    }
    bool all = t->previous_count != b->cell_count || t->cols != b->cols || t->rows != b->rows ||
               t->cw != cw || t->ch != ch;
    if ((size_t)b->rows != t->row_capacity || t->cols != b->cols) {
        esc_text_storage *rows = calloc((size_t)b->rows, sizeof *rows);
        if (!rows)
            return NULL;
        for (size_t r = 0; r < t->row_capacity; ++r)
            esc_text_storage_destroy(t->row_cache + r);
        free(t->row_cache);
        t->row_cache = rows;
        t->row_capacity = (size_t)b->rows;
        all = true;
    }
    /* Invalidate the published cache key before mutating any row. A failure
     * causes a complete retry rather than reusing partly replaced rows. */
    t->previous_count = 0;
    if (t->packed.capacity > limit)
        esc_text_storage_destroy(&t->packed);
    t->packed.count = 0;
    t->cw = cw;
    t->ch = ch;
    t->cols = b->cols;
    t->rows = b->rows;
    (void)esc_text_glyph(t, 0, 0);
    size_t total = 0;
    for (int r = 0; r < b->rows; ++r) {
        size_t offset = (size_t)r * (size_t)b->cols;
        esc_text_storage *row = t->row_cache + r;
        if (all || memcmp(t->previous + offset, b->cells + offset, (size_t)b->cols * sizeof(esc_cell))) {
            if (!esc_text_shape_row(t, b->cells + offset, r, b->cols, row))
                return NULL;
        }
        if (row->count > limit - total)
            return NULL;
        total += row->count;
    }
    /* A blank frame still returns a nonnull success pointer. */
    if (!esc_text_storage_reserve(&t->packed, total ? total : 1u, limit))
        return NULL;
    for (int r = 0; r < b->rows; ++r) {
        const esc_text_storage *row = t->row_cache + r;
        if (row->count)
            memcpy(t->packed.data + t->packed.count, row->data, row->count * sizeof *row->data);
        t->packed.count += row->count;
    }
    memcpy(t->previous, b->cells, b->cell_count * sizeof(esc_cell));
    t->previous_count = b->cell_count;
    *count = t->packed.count;
    return t->packed.data;
}
const uint8_t *esc_text_atlas(esc_text *t, int *w, int *h, int *first, int *rows) {
    *w = *h = (int)t->atlas_size;
    *first = t->dirty_first;
    *rows = t->dirty_last > t->dirty_first ? t->dirty_last - t->dirty_first : 0;
    t->dirty_first = (int)t->atlas_size;
    t->dirty_last = 0;
    return t->pixels;
}
uint64_t esc_text_shape_count(const esc_text *t) { return t ? t->shapes : 0; }
uint64_t esc_text_generation(const esc_text *t) { return t ? t->generation : 0; }
bool esc_text_exhausted(const esc_text *t) { return t && t->exhausted; }
