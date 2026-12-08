/* SPDX-License-Identifier: MIT
 * Experimental GL3.3 / WebGL2 instanced CHARADE-X subset. All buffers and
 * atlas storage are host-owned, naturally aligned and non-overlapping.
 * No allocation or GL context dependency in the packet builder. */
#ifndef ESC_CHX_GPU_H
#define ESC_CHX_GPU_H
#include "escapade_chx.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Exactly eleven vec4 attributes at locations 0..10. Not a wire format. */
typedef struct {
    float geom[4], transform[4], brush_box[4], brush_info[4], positions[4];
    float stops[4][4], meta[4], atlas[4];
} esc_chx_gpu_instance;
ESC_STATIC_ASSERT(sizeof(esc_chx_gpu_instance)==176,"CHX GPU packet layout");
typedef struct { uint32_t x,y,w,h; } esc_chx_atlas_ref;
/* Host maps a full normalized logical glyph-box coverage mask into an R8
 * atlas, with row zero corresponding to the top. Ref remains stable through
 * draw completion. Empty ref means no ink. No reentry. */
typedef bool (*esc_chx_atlas_fn)(void *ctx,const char *text,size_t len,
    uint8_t columns,uint16_t flags,esc_chx_atlas_ref *out);
typedef struct {
    uint16_t cell_w,cell_h;
    uint8_t fg[3],bg[3];
    uint32_t atlas_w,atlas_h;
    esc_chx_atlas_fn atlas;
    void *ctx;
} esc_chx_gpu_config;
typedef struct { size_t backgrounds,ink; uint32_t w,h; float clear[4]; } esc_chx_gpu_batch;
/* Fill background and ink packets in the exact oracle order (all backgrounds
 * first, then row-major glyph owners). Draw with premultiplied source-over,
 * linear framebuffer, culling disabled; draw cursor separately. Atlas must
 * use nearest R8 coverage and no mipmaps. Unsupported blend/glow/decoration
 * returns UNSUPPORTED before invoking the provider or writing packets;
 * use the complete software renderer for that frame. Other errors may leave
 * scratch packets partially written, batch unchanged; discard on error.
 * Capacities count instances. All pointers borrowed; single-threaded. */
ESC_API esc_chx_status esc_chx_gpu_build(const esc_chx *s,const esc_chx_gpu_config *cfg,
    uint64_t elapsed_ms,bool reduced_motion,esc_chx_gpu_instance *background,size_t bg_cap,
    esc_chx_gpu_instance *ink,size_t ink_cap,esc_chx_gpu_batch *batch);
#ifdef __cplusplus
}
#endif
#endif
