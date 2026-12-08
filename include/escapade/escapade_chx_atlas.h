/* SPDX-License-Identifier: MIT */
#ifndef ESC_CHX_ATLAS_H
#define ESC_CHX_ATLAS_H
#include "escapade_chx_gpu.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Append-only owner-box R8 atlas. All allocations occur at creation. The
 * source returns a normalized mask (cell_w*columns by cell_h) or zero mask.
 * Source may allocate; atlas callbacks do not. All operations serialized on
 * one thread, no reentry. Source/context borrowed for atlas lifetime. Only
 * BOLD and ITALIC are part of shaping identity; other attrs are paint-only.
 * References remain valid until reset/destroy; no eviction mid-frame. */
typedef struct esc_chx_atlas esc_chx_atlas;
typedef struct {
    uint16_t width,height,cell_w,cell_h;
    uint32_t entries;
    uint8_t max_key_bytes;
    esc_chx_glyph_fn source;
    void *ctx;
} esc_chx_atlas_config;
typedef struct {
    const uint8_t *pixels; /* borrowed until reset/destroy; row stride width */
    uint32_t width,height,first_row,row_count;
    uint64_t generation;
} esc_chx_atlas_view;
typedef struct {
    uint64_t hits,misses,probes;
    uint32_t entries;
    size_t storage_bytes;
} esc_chx_atlas_stats;
ESC_API esc_chx_atlas *esc_chx_atlas_create(const esc_chx_atlas_config *cfg);
ESC_API void esc_chx_atlas_destroy(esc_chx_atlas *a);
/* Explicit invalidation at a frame boundary (also after font changes).
 * Clears all refs; host must invalidate retained plans and upload full atlas.
 * Returns false at generation exhaustion, leaving previous contents intact. */
ESC_API bool esc_chx_atlas_reset(esc_chx_atlas *a);
ESC_API uint64_t esc_chx_atlas_generation(const esc_chx_atlas *a);
/* Both are directly usable as CHX callbacks. On false, *out unchanged.
 * Capacity exhaustion is explicit; reset/retry at a frame boundary, or use
 * another backend. Source failure never consumes an entry or atlas space. */
ESC_API bool esc_chx_atlas_lookup(void *ctx,const char *text,size_t len,
    uint8_t columns,uint16_t flags,esc_chx_atlas_ref *out);
ESC_API bool esc_chx_atlas_mask(void *ctx,const char *text,size_t len,
    uint8_t columns,uint16_t flags,esc_chx_mask *out);
/* Peek dirty rows, then ack only after successful upload, with no intervening
 * mutation between peek and ack. On upload failure retain dirty rows. */
ESC_API bool esc_chx_atlas_peek(const esc_chx_atlas *a,esc_chx_atlas_view *out);
ESC_API void esc_chx_atlas_ack(esc_chx_atlas *a);
ESC_API bool esc_chx_atlas_get_stats(const esc_chx_atlas *a,esc_chx_atlas_stats *out);
#ifdef __cplusplus
}
#endif
#endif
