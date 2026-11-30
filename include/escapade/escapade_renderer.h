/*
 * escapade_renderer.h — pluggable renderer vtable.
 *
 * Two backends ship with the project today:
 *   - renderer_gl.c     (OpenGL 3.3 core, native)
 *   - renderer_webgl.c  (WebGL2, compiled under EMSCRIPTEN)
 *
 * Both consume the same GLSL sources from the src/shaders directory.
 */
#ifndef ESC_RENDERER_H
#define ESC_RENDERER_H

#include "escapade.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    esc_font_set *fonts; /* retained by renderer; NULL uses bundled ObelMono */
    int32_t framebuffer_width;
    int32_t framebuffer_height;
    float device_pixel_ratio;
    uint32_t atlas_size; /* 0 → backend default */
    bool premultiplied_alpha;
    bool antialias; /* grayscale glyph coverage; false thresholds the mask (no MSAA) */

    /* Specialization knobs. Backends compile distinct program variants
     * for each combination; these freeze at init() and cannot change
     * without a shutdown/init cycle. */
    bool use_linear_blending;
    bool use_linear_correction; /* requires use_linear_blending */
    bool use_display_p3;        /* requires use_linear_blending */
    bool use_msdf;         /* unsupported in v1; GPU init returns false */
    bool has_color_glyphs; /* unsupported in v1; GPU init returns false */

    /* Cell metrics (px). Required by the GL backend for vertex transform.
     * Both zero → backend picks a sensible default (8x16). */
    float cell_width_px;
    float cell_height_px;

    /* GL function loader. Pass glfwGetProcAddress / emscripten_webgl_get_proc_address.
     * Optional for backends that don't need it (null renderer ignores). */
    void *(*gl_loader)(const char *name);
} esc_renderer_opts;

/* A glyph the core asks the renderer to upload into its atlas. */
typedef struct {
    uint32_t codepoint;
    uint16_t width_px;
    uint16_t height_px;
    int16_t bearing_x;
    int16_t bearing_y;
    float advance;
    const uint8_t *pixels; /* R8 grayscale, width_px * height_px */
} esc_glyph;

/* A batched draw call worth of cells. The renderer is free to copy or
 * keep the pointer alive only for the duration of draw_cells(). */
typedef struct {
    esc_font_set *fonts;
    const esc_cell *ESC_RESTRICT cells;
    size_t cell_count;
    int32_t cols;
    int32_t rows;
    int32_t cursor_row;
    int32_t cursor_col;
    bool cursor_visible;
    float time_seconds; /* for shader iTime */
} esc_cell_batch;

typedef struct esc_renderer_vtbl {
    bool (*init)(void *self, const esc_renderer_opts *opts);
    void (*shutdown)(void *self);
    void (*resize)(void *self, int32_t fb_w, int32_t fb_h);
    void (*begin_frame)(void *self);
    void (*draw_cells)(void *self, const esc_cell_batch *batch);
    void (*end_frame)(void *self);
    bool (*set_custom_shader)(void *self, const char *glsl_source);
    void (*upload_glyph)(void *self, const esc_glyph *glyph);
} esc_renderer_vtbl;

struct esc_renderer {
    const esc_renderer_vtbl *vt;
    void *self;
};

ESC_STATIC_ASSERT(offsetof(esc_renderer_opts, fonts) == 0, "renderer options prefix drift");
ESC_STATIC_ASSERT(offsetof(esc_glyph, codepoint) == 0, "glyph prefix drift");
ESC_STATIC_ASSERT(offsetof(esc_cell_batch, fonts) == 0, "cell batch prefix drift");
ESC_STATIC_ASSERT(offsetof(esc_renderer_vtbl, init) == 0, "renderer vtable prefix drift");
ESC_STATIC_ASSERT(offsetof(esc_renderer, vt) == 0, "renderer prefix drift");

/* Concrete backend factories. Each lives in its own translation unit and
 * is only linked when the corresponding option is enabled. */

/* Null renderer — always available. Records vtable activity for tests
 * and serves as a reference implementation of the contract. */
ESC_API esc_renderer *esc_renderer_null_create(void);
ESC_API void esc_renderer_null_destroy(esc_renderer *r);
ESC_API bool esc_renderer_null_initialized(const esc_renderer *r);
ESC_API uint64_t esc_renderer_null_begin_frames(const esc_renderer *r);
ESC_API uint64_t esc_renderer_null_end_frames(const esc_renderer *r);
ESC_API uint64_t esc_renderer_null_draw_calls(const esc_renderer *r);
ESC_API uint64_t esc_renderer_null_glyph_uploads(const esc_renderer *r);
ESC_API uint64_t esc_renderer_null_resizes(const esc_renderer *r);
ESC_API uint64_t esc_renderer_null_misordered_draws(const esc_renderer *r);
ESC_API size_t esc_renderer_null_last_cell_count(const esc_renderer *r);
ESC_API const char *esc_renderer_null_last_custom_shader(const esc_renderer *r);
ESC_API void esc_renderer_null_capture_cells(esc_renderer *r, bool enable);
ESC_API const esc_cell *esc_renderer_null_captured_cells(const esc_renderer *r);

#if defined(ESC_HAVE_GL)
ESC_API esc_renderer *esc_renderer_gl_create(void);
ESC_API void esc_renderer_gl_destroy(esc_renderer *r);
#endif

#if defined(ESC_HAVE_WEBGL) || defined(__EMSCRIPTEN__)
ESC_API esc_renderer *esc_renderer_webgl_create(void);
ESC_API void esc_renderer_webgl_destroy(esc_renderer *r);
#endif

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* ESC_RENDERER_H */
