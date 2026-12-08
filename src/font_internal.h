#ifndef ESC_FONT_INTERNAL_H
#define ESC_FONT_INTERNAL_H
#include "text.h"
#ifndef ESC_FONT_LITE
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>
#include <hb.h>
#endif
#ifdef ESC_FONT_LITE
#define ESC_FONT_FACES 4
#define ESC_LITE_GRID_GLYPHS 511u
#else
#define ESC_FONT_FACES 64
#endif
typedef struct {
    uint8_t *bytes;
    size_t len;
#ifdef ESC_FONT_LITE
    void *face;
#ifdef ESC_LITE_KB
    const uint8_t *trusted_bytes;
    void *kb;
    uint8_t *kb_bytes;
#endif
    uint16_t grid_glyphs[ESC_LITE_GRID_GLYPHS];
#else
    FT_Face face;
    hb_font_t *hb;
#endif
    esc_font_style style;
} esc_font_face;
struct esc_font_set {
    unsigned refs, count;
    uint64_t generation;
    float size, scale, width, height, baseline;
#ifndef ESC_FONT_LITE
    FT_Library library;
#endif
    esc_font_face faces[ESC_FONT_FACES];
};
#ifdef ESC_FONT_LITE
/* Private backend: only the built-in, trusted faces enter the stb parser. */
typedef struct { uint8_t *pixels; int w, h, left, top; } esc_lite_bitmap;
unsigned esc_lite_glyph(const esc_font_set *f, unsigned face, uint32_t cp);
bool esc_lite_raster(const esc_font_set *f, unsigned face, unsigned glyph, esc_lite_bitmap *out);
void esc_lite_bitmap_free(esc_lite_bitmap *bitmap);
#ifdef ESC_LITE_KB
/* Isolated owner shaping. Positions in pixels, positive y up. No cross-cell
 * context; on failure caller uses direct-grid replacement. */
typedef struct {unsigned glyph;float x,y,advance;} esc_lite_shaped;
bool esc_lite_shape(esc_font_set *f,unsigned face,const esc_cell *cell,
                    esc_lite_shaped out[16],unsigned *count);
void esc_lite_kb_destroy(esc_font_face *face);
float esc_lite_em_scale(const esc_font_set *f,unsigned face);
#endif
#endif
unsigned esc_font_choose(esc_font_set *f, const esc_cell *cell);
#endif
