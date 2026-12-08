#ifndef ESC_FONT_H
#define ESC_FONT_H
#include "escapade.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct esc_font_set esc_font_set;
typedef enum {
    ESC_FONT_REGULAR = 0,
    ESC_FONT_BOLD = 1,
    ESC_FONT_ITALIC = 2,
    ESC_FONT_BOLD_ITALIC = 3
} esc_font_style;
/* FULL font sets own copied bytes; LITE references immutable embedded faces.
 * Each set and its users stay on their creating
 * thread. Retain when sharing; renderers and terminals retain their own refs.
 * Add faces in priority order per style; missing style falls back to Regular. */
ESC_API esc_font_set *esc_font_set_create(float size, float device_scale);
ESC_API esc_font_set *esc_font_set_default(float size, float device_scale);
ESC_API esc_font_set *esc_font_set_retain(esc_font_set *fonts);
ESC_API void esc_font_set_destroy(esc_font_set *fonts);
/* FULL: parse and copy caller-supplied font bytes. LITE: returns false
 * without parsing external bytes; only esc_font_set_default() loads fonts.
 * This is deliberate: the stb parser does not accept untrusted input. */
ESC_API bool esc_font_set_add(esc_font_set *fonts, const uint8_t *bytes, size_t len,
                              esc_font_style style);
ESC_API bool esc_font_set_size(esc_font_set *fonts, float size, float device_scale);
ESC_API uint64_t esc_font_set_generation(const esc_font_set *fonts);
ESC_API void esc_font_set_metrics(const esc_font_set *fonts, float *width, float *height,
                                  float *baseline);
ESC_API void esc_terminal_set_fonts(esc_terminal *terminal, esc_font_set *fonts);
#ifdef __cplusplus
}
#endif
#endif
