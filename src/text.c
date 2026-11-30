/* Shared CPU glyph preparation for GL 3.3 and WebGL2. Atlas cache lifetime is
 * independent of GL objects. Eviction happens only between complete frames. */
#include "font_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define ESC_GLYPH_CACHE_MAX 8192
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
    hb_buffer_t *hb;
    esc_text_instance *row_cache;
    size_t *row_counts;
    esc_cell *previous;
    size_t previous_count;
    esc_text_instance *instances;
    size_t capacity, count;
    float cw, ch;
    int cols, rows;
};
static void esc_text_reset(esc_text *t) {
    memset(t->pixels, 0, (size_t)t->atlas_size * t->atlas_size);
    t->x = t->y = t->shelf = 0;
    t->cached = 0;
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
    t->hb = hb_buffer_create();
    if (!t->fonts || !t->pixels || !hb_buffer_allocation_successful(t->hb)) {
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
    hb_buffer_destroy(t->hb);
    free(t->pixels);
    free(t->previous);
    free(t->instances);
    free(t->row_cache);
    free(t->row_counts);
    free(t);
}
static esc_cached_glyph *esc_text_glyph(esc_text *t, unsigned face, unsigned glyph) {
    for (unsigned i = 0; i < t->cached; ++i)
        if (t->cache[i].face == face && t->cache[i].glyph == glyph)
            return &t->cache[i];
    if (t->cached == ESC_GLYPH_CACHE_MAX) {
        t->exhausted = true;
        return t->cached ? &t->cache[0] : NULL;
    }
    FT_Face f = t->fonts->faces[face].face;
    if (FT_Load_Glyph(f, glyph, FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL) ||
        FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL))
        return NULL;
    FT_Bitmap *b = &f->glyph->bitmap;
    int w = (int)b->width, h = (int)b->rows, size = (int)t->atlas_size;
    if (t->x + w + 2 > size) {
        t->x = 0;
        t->y += t->shelf;
        t->shelf = 0;
    }
    if (w + 2 > size || t->y + h + 2 > size) {
        t->exhausted = true;
        return t->cached ? &t->cache[0] : NULL;
    }
    esc_cached_glyph *g = &t->cache[t->cached++];
    *g = (esc_cached_glyph){
        face, glyph, t->x + 1, t->y + 1, w, h, f->glyph->bitmap_left, f->glyph->bitmap_top};
    for (int y = 0; y < h; ++y) {
        const uint8_t *src = b->buffer + (b->pitch >= 0 ? y : (h - 1 - y)) * abs(b->pitch);
        for (int x = 0; x < w; ++x)
            t->pixels[(size_t)(g->y + y) * t->atlas_size + (size_t)(g->x + x)] =
                b->pixel_mode == FT_PIXEL_MODE_GRAY ? src[x]
                                                    : (src[x / 8] & (0x80 >> (x % 8)) ? 255 : 0);
    }
    if (g->y < t->dirty_first)
        t->dirty_first = g->y;
    if (g->y + h > t->dirty_last)
        t->dirty_last = g->y + h;
    t->x += w + 2;
    if (h + 2 > t->shelf)
        t->shelf = h + 2;
    return g;
}
static void esc_text_color(uint32_t c, float *out) {
    out[0] = (float)((c >> 24) & 255) / 255;
    out[1] = (float)((c >> 16) & 255) / 255;
    out[2] = (float)((c >> 8) & 255) / 255;
    out[3] = (float)(c & 255) / 255;
}
static void esc_text_shape_row(esc_text *t, const esc_cell *cells, int row, int cols) {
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
        unsigned n = 0;
        hb_glyph_info_t *info = hb_buffer_get_glyph_infos(t->hb, &n);
        hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(t->hb, NULL);
        float run_advance = 0;
        if (rtl)
            for (unsigned i = 0; i < n; ++i)
                run_advance += (float)pos[i].x_advance / 64;
        float pen = 0;
        unsigned last = UINT_MAX, group_first = 0;
        for (unsigned i = 0; i < n && t->count < t->capacity; ++i) {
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
            if (!g || !g->w || !g->h || (cell->attrs.flags & ESC_ATTR_HIDDEN) ||
                cell->codepoint == ' ') {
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
            esc_text_instance *out = &t->instances[t->count++];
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
}
const esc_text_instance *esc_text_prepare(esc_text *t, const esc_cell_batch *b, float cw, float ch,
                                          size_t *count) {
    *count = 0;
    if (!t || !b || !b->cells || b->cols <= 0 || b->rows <= 0 ||
        b->cell_count != (size_t)b->cols * (size_t)b->rows)
        return NULL;
    if (b->fonts && b->fonts != t->fonts) {
        esc_font_set_destroy(t->fonts);
        t->fonts = esc_font_set_retain(b->fonts);
        esc_text_reset(t);
    }
    if (!t->fonts->count)
        return NULL;
    if (t->font_generation != t->fonts->generation || t->exhausted)
        esc_text_reset(t);
    if (t->previous_count == b->cell_count && t->cols == b->cols && t->rows == b->rows &&
        t->cw == cw && t->ch == ch &&
        !memcmp(t->previous, b->cells, b->cell_count * sizeof(esc_cell))) {
        *count = t->count;
        return t->instances;
    }
    if (b->cell_count > SIZE_MAX / (16 * sizeof(esc_text_instance)))
        return NULL;
    size_t capacity = b->cell_count * 16;
    if (capacity > t->capacity) {
        esc_text_instance *out = realloc(t->instances, capacity * sizeof *out);
        if (!out)
            return NULL;
        t->instances = out;
        esc_text_instance *cache = realloc(t->row_cache, capacity * sizeof *cache);
        if (!cache)
            return NULL;
        t->row_cache = cache;
        t->capacity = capacity;
    }
    if (b->cell_count > t->previous_count) {
        esc_cell *previous = realloc(t->previous, b->cell_count * sizeof *previous);
        if (!previous)
            return NULL;
        t->previous = previous;
    }
    bool all = t->previous_count != b->cell_count || t->cols != b->cols || t->rows != b->rows ||
               t->cw != cw || t->ch != ch;
    if (all) {
        size_t *counts = realloc(t->row_counts, (size_t)b->rows * sizeof *counts);
        if (!counts)
            return NULL;
        t->row_counts = counts;
    }
    t->count = 0;
    t->cw = cw;
    t->ch = ch;
    t->cols = b->cols;
    t->rows = b->rows;
    /* Reserve a visible .notdef glyph before any other cache entry. */
    (void)esc_text_glyph(t, 0, 0);
    for (int r = 0; r < b->rows; ++r) {
        size_t offset = (size_t)r * (size_t)b->cols;
        if (all ||
            memcmp(t->previous + offset, b->cells + offset, (size_t)b->cols * sizeof(esc_cell))) {
            esc_text_instance *packed = t->instances;
            size_t used = t->count, capacity_saved = t->capacity;
            t->instances = t->row_cache + offset * 16;
            t->count = 0;
            t->capacity = (size_t)b->cols * 16;
            esc_text_shape_row(t, b->cells + offset, r, b->cols);
            t->row_counts[r] = t->count;
            t->instances = packed;
            t->count = used;
            t->capacity = capacity_saved;
        }
        memcpy(t->instances + t->count, t->row_cache + offset * 16,
               t->row_counts[r] * sizeof(esc_text_instance));
        t->count += t->row_counts[r];
    }
    memcpy(t->previous, b->cells, b->cell_count * sizeof(esc_cell));
    t->previous_count = b->cell_count;
    *count = t->count;
    return t->instances;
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
