/* SPDX-License-Identifier: MIT */
#ifndef ESC_CHX_RETAINED_H
#define ESC_CHX_RETAINED_H
#include "escapade_chx_gpu.h"
#ifdef __cplusplus
extern "C" {
#endif
/* One slot per logical cell, shared by background and ink passes. Integer
 * vertex attribute uvec4; not a wire format. owner: style in bits 0..15,
 * owner width in bits 16..17, continuation in bit 18. Atlas fields pack
 * two unsigned 16-bit coordinates each; zero size means no ink. */
typedef struct { uint32_t index,owner,atlas_xy,atlas_wh; } esc_chx_instance16;
ESC_STATIC_ASSERT(sizeof(esc_chx_instance16)==16,"CHX retained instance ABI");
/* RGBA32F textures: one row per style/paint, 5/8 texels per row. */
typedef struct { float v[5][4]; } esc_chx_gpu_style;
typedef struct { float v[8][4]; } esc_chx_gpu_paint;
ESC_STATIC_ASSERT(sizeof(esc_chx_gpu_style)==80,"CHX style texture row");
ESC_STATIC_ASSERT(sizeof(esc_chx_gpu_paint)==128,"CHX paint texture row");
typedef struct { uint32_t first,count; } esc_chx_gpu_range;
typedef struct esc_chx_retained esc_chx_retained;
typedef struct {
    const esc_chx_instance16 *instances;
    const esc_chx_gpu_style *styles;
    const esc_chx_gpu_paint *paints;
    const esc_chx_gpu_range *ranges;
    size_t cells,style_count,paint_count,range_count;
    size_t style_first,paint_first; /* upload suffix starting here */
    uint32_t cols,rows,w,h;
    float clear[4];
    bool full; /* replace all GPU buffers, including resource textures */
} esc_chx_retained_batch;
/* Allocates bounded workspace from negotiated session limits. Borrows s,
 * which must outlive the plan. No concurrent access or callback reentry.
 * Returns NULL on invalid session or allocation failure. */
ESC_API esc_chx_retained *esc_chx_retained_create(const esc_chx *s);
ESC_API void esc_chx_retained_destroy(esc_chx_retained *p);
/* Call after GPU upload failure/context loss; next prepare requests full upload. */
ESC_API void esc_chx_retained_invalidate(esc_chx_retained *p);
/* Prepare after a commit or config change. Same sequence + config + atlas
 * generation is O(1), with no callbacks or uploads. Atlas provider must
 * preserve returned refs until generation changes; no eviction during call.
 * On error discard batch, previous GPU state remains host-owned; next call
 * performs full rebuild. Returned arrays valid until next prepare/destroy.
 * Upload all reported ranges/suffixes before drawing; invalidate if upload
 * fails. Unsupported rich effects require whole-frame software fallback.
 * The host sets u_clock = low/high 32 bits of elapsed epoch ms, u_reduced,
 * u_ink, u_cols, u_cell, u_viewport; draw cells slots twice in order.
 * Texture size/format limits checked by host; allocate at least one dummy
 * paint row if paint_count is zero. All hot paths allocation-free. */
ESC_API esc_chx_status esc_chx_retained_prepare(esc_chx_retained *p,
    const esc_chx_gpu_config *cfg,uint64_t atlas_generation,
    esc_chx_retained_batch *out);
#ifdef __cplusplus
}
#endif
#endif
