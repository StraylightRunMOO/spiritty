#ifndef ESC_TEXT_H
#define ESC_TEXT_H
#include "escapade/escapade_font.h"
#include "escapade/escapade_renderer.h"
typedef struct esc_text esc_text;
typedef struct {
    float grid_x, grid_y, glyph_w, glyph_h, bearing_x, bearing_y;
    float atlas_x, atlas_y, atlas_w, atlas_h;
    float fg[4], bg[4];
    uint32_t flags;
} esc_text_instance;
esc_text *esc_text_create(esc_font_set *fonts, unsigned atlas_size);
void esc_text_destroy(esc_text *text);
const esc_text_instance *esc_text_prepare(esc_text *text, const esc_cell_batch *batch, float cw,
                                          float ch, size_t *count);
const uint8_t *esc_text_atlas(esc_text *text, int *width, int *height, int *first_row,
                              int *row_count);
uint64_t esc_text_shape_count(const esc_text *text);
uint64_t esc_text_generation(const esc_text *text);
bool esc_text_exhausted(const esc_text *text);
#endif
