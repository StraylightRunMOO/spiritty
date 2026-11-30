#ifndef ESC_FONT_INTERNAL_H
#define ESC_FONT_INTERNAL_H
#include "text.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>
#include <hb.h>
#define ESC_FONT_FACES 64
typedef struct {
    uint8_t *bytes;
    size_t len;
    FT_Face face;
    hb_font_t *hb;
    esc_font_style style;
} esc_font_face;
struct esc_font_set {
    unsigned refs, count;
    uint64_t generation;
    float size, scale, width, height, baseline;
    FT_Library library;
    esc_font_face faces[ESC_FONT_FACES];
};
unsigned esc_font_choose(esc_font_set *f, const esc_cell *cell);
#endif
