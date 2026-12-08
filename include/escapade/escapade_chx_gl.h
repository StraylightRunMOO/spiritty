/* SPDX-License-Identifier: MIT */
#ifndef ESC_CHX_GL_H
#define ESC_CHX_GL_H
#include "escapade_chx_atlas.h"
#include "escapade_chx_retained.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Context-affine GL 3.3 / GLES 3.0 presenter. The host supplies a current
 * context and loader, and owns the framebuffer, session and atlas. Only one
 * presenter may consume an atlas's dirty-row notifications. Session/atlas
 * must outlive the presenter. Cell metrics must match the atlas. Font changes
 * require an atlas reset before drawing; metric changes require recreation.
 * All calls serialized on the context thread. No reentry. */
typedef struct esc_chx_gl esc_chx_gl;
typedef struct {
    size_t instance_bytes, style_bytes, paint_bytes, atlas_bytes;
    size_t instance_uploads;
    bool full;
} esc_chx_gl_stats;
/* Loader returns GL entry addresses, as in esc_renderer_opts.gl_loader.
 * gles selects GLSL ES 300 rather than GLSL 330 core. Requires a clean GL
 * error state. On failure returns NULL, releases all resources it acquired.
 * Optional log buffer is caller-owned, NUL-terminated when capacity > 0. */
ESC_API esc_chx_gl *esc_chx_gl_create(const esc_chx *session,esc_chx_atlas *atlas,
    uint16_t cell_w,uint16_t cell_h,void *(*loader)(const char *),bool gles,
    char *log,size_t log_capacity);
/* Delete resources with the original context current. On context loss call
 * abandon instead, then create a new presenter once the context is restored. */
ESC_API void esc_chx_gl_destroy(esc_chx_gl *p);
ESC_API void esc_chx_gl_abandon(esc_chx_gl *p);
/* Force complete resubmission after external invalidation. Does not reset
 * CPU atlas or require a current GL context. */
ESC_API void esc_chx_gl_invalidate(esc_chx_gl *p);
/* Draw to the currently bound complete LINEAR color framebuffer of exactly
 * cols*cell_w by rows*cell_h pixels. Clears it, then draws backgrounds and
 * ink, premultiplied linear source-over. No cursor, postprocess or selection.
 * Sets viewport, program, VAO, buffers, texture units 0..2, pixel-unpack and
 * blend/raster state; does not restore them. Host must establish any other
 * needed state (e.g. clip distances, sample masks) and rebind its resources.
 * Does not change FBO binding. No GL calls on unsupported frame; other GL
 * failures return ESC_CHX_STATE, invalidate resources, and may leave partial
 * pixels after drawing begins. Host must not present a failed frame. On
 * failure stats unchanged. No internal allocation on draw except driver
 * storage and the atlas's source callback. */
ESC_API esc_chx_status esc_chx_gl_draw(esc_chx_gl *p,const uint8_t fg[3],
    const uint8_t bg[3],uint64_t elapsed_ms,bool reduced_motion,esc_chx_gl_stats *stats);
#ifdef __cplusplus
}
#endif
#endif
