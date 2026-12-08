/* SPDX-License-Identifier: MIT */
#ifndef ESC_GRID_GLYPH_H
#define ESC_GRID_GLYPH_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
/* Integer pixel dimensions, 1..1024. R8 row-major coverage, caller-owned.
 * stride and capacity are bytes; no allocation or font lookup. */
bool esc_grid_glyph_supported(uint32_t cp);
bool esc_grid_glyph_raster(uint32_t cp, unsigned w, unsigned h,
                           uint8_t *dst, size_t stride, size_t cap);
#endif
