/* SPDX-License-Identifier: MIT */
#ifndef ESC_CHX_FONT_H
#define ESC_CHX_FONT_H
#include "escapade_chx_atlas.h"
#include "escapade_font.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Optional font-enabled core adapter. Retains fonts (NULL selects the
 * default), owns an isolated esc_text cache and normalized mask scratch.
 * The source callback may allocate inside the existing shaping engine.
 * Single-threaded; no reentry. The mask remains valid until next source call.
 * The caller resets the owner atlas and invalidates the retained plan after
 * font generation changes. Recreate the provider when cell dimensions change.
 * Shapes one grapheme in isolation, not a complete joining-script run. */
typedef struct esc_chx_font esc_chx_font;
ESC_API esc_chx_font *esc_chx_font_create(esc_font_set *fonts,uint16_t cell_w,
    uint16_t cell_h,unsigned tight_atlas_size);
ESC_API void esc_chx_font_destroy(esc_chx_font *font);
ESC_API uint64_t esc_chx_font_generation(const esc_chx_font *font);
/* Suitable as esc_chx_atlas_config.source. Rejects malformed UTF-8 and
 * graphemes exceeding ESCapade's 16-scalar cell capacity; no truncation. */
ESC_API bool esc_chx_font_mask(void *ctx,const char *text,size_t len,
    uint8_t columns,uint16_t flags,esc_chx_mask *out);
#ifdef __cplusplus
}
#endif
#endif
