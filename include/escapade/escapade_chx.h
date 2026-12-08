/* SPDX-License-Identifier: MIT
 * Optional CHARADE-X frame source. No dependency on the ANSI terminal core.
 * All functions are single-threaded, non-reentrant; the host serializes feed,
 * render and destruction. The transport must negotiate/authenticate first. */
#ifndef ESC_CHX_H
#define ESC_CHX_H
#include "escapade.h"
#ifdef __cplusplus
extern "C" {
#endif
#define ESC_CHX_HELLO_BYTES 32u
enum {
    ESC_CHX_GRADIENT=1u, ESC_CHX_EFFECT=2u, ESC_CHX_TRANSFORM=4u,
    ESC_CHX_ANIMATION=8u, ESC_CHX_RLE=16u, ESC_CHX_DCS=32u,
    ESC_CHX_BINARY=64u, ESC_CHX_CSI=128u, ESC_CHX_ASCII=256u, ESC_CHX_RECT=512u,
    ESC_CHX_P5=1023u
};
typedef enum { ESC_CHX_OK, ESC_CHX_INVALID, ESC_CHX_CAPACITY, ESC_CHX_STATE,
               ESC_CHX_UNSUPPORTED, ESC_CHX_PROTOCOL, ESC_CHX_MEMORY, ESC_CHX_GLYPH } esc_chx_status;
typedef enum { ESC_CHX_MODE_BINARY=1, ESC_CHX_MODE_DCS=2 } esc_chx_mode;
typedef struct esc_chx esc_chx;
typedef struct {
    uint32_t features, max_cells, max_frame;
    uint16_t max_styles, max_glyphs, max_paints, max_record, max_width, max_height;
    uint8_t glyph_bytes;
    /* Host-only hard caps; not sent to peer. Zero disables software rendering. */
    size_t max_pixels, max_scratch_words;
} esc_chx_config;
typedef struct {
    uint32_t epoch, sequence;
    uint16_t cols, rows, cursor_col, cursor_row;
    uint8_t cursor_visible, cursor_shape;
    bool failed, finished;
} esc_chx_frame;
typedef struct { uint32_t x,y,w,h; } esc_chx_rect;
typedef struct {
    const uint8_t *data;
    uint32_t w,h;
    size_t stride,cap;
} esc_chx_mask;
/* Full logical glyph-box mask including whitespace. Borrowed UTF-8 text and
 * result are valid only during this call / until next invocation respectively.
 * Return false on provider failure. Empty zero mask represents no ink.
 * flags use ESC_ATTR_*; provider normally needs only BOLD and ITALIC. */
typedef bool (*esc_chx_glyph_fn)(void *ctx, const char *utf8, size_t len,
                                 uint8_t columns, uint16_t flags, esc_chx_mask *out);
typedef struct {
    uint16_t cell_w,cell_h;
    uint8_t fg[3],bg[3]; /* default opaque sRGB colors */
    esc_chx_glyph_fn glyph;
    void *ctx;
    uint64_t font_generation; /* bump on any mask-provider/font change */
} esc_chx_paint_config;
/* Encode local bounded offer. out points to exactly 32 writable bytes. */
ESC_API esc_chx_status esc_chx_offer(const esc_chx_config *cfg, uint8_t out[ESC_CHX_HELLO_BYTES]);
/* Allocate session and all internal buffers once, using negotiated minima for
 * protocol resources and host-only raster caps. On failure *out is NULL.
 * peer is the authenticated peer's 32-byte offer. No I/O; mode is explicit.
 * Host chooses reasonable caps before calling; no untrusted allocation sizes.
 * Session owns all allocations; release with esc_chx_destroy. */
ESC_API esc_chx_status esc_chx_create(const esc_chx_config *cfg,
    const uint8_t peer[ESC_CHX_HELLO_BYTES], esc_chx_mode mode, esc_chx **out);
ESC_API void esc_chx_destroy(esc_chx *s);
/* Incremental feed. consumed includes offending byte on parse failure.
 * No allocation, no partial publication; earlier committed frames survive.
 * After failure or EOF, destroy/recreate to reconnect; never feed ANSI here. */
ESC_API esc_chx_status esc_chx_feed(esc_chx *s,const void *bytes,size_t len,size_t *consumed);
ESC_API esc_chx_status esc_chx_finish(esc_chx *s);
/* No frame before first commit. Returns last committed metadata even after
 * failure or EOF. No borrowed pointers escape this API. */
ESC_API esc_chx_status esc_chx_frame_info(const esc_chx *s,esc_chx_frame *out);
/* Copy logical grid as ordinary ESCapade cells, dropping rich effects and
 * unsupported base attrs. Built-in xterm palette for indexed colors.
 * Caller owns aligned array of at least cols*rows cells, disjoint from s.
 * This is a compatibility/accessibility view, NOT the native GPU fast path.
 * Cursor is separate; legacy terminal selection/history are not modified. */
ESC_API esc_chx_status esc_chx_copy_cells(const esc_chx *s,esc_cell *dst,size_t cap,
    const uint8_t fg[3],const uint8_t bg[3]);
/* Render retained reference pixels into caller-owned RGBA8 straight sRGB,
 * top-left origin. stride and cap are BYTES, width/height derive from frame
 * and cell metrics. No allocation internally. Export only changed rectangle;
 * destination must retain prior contents; pass force for external changes.
 * Time is elapsed ms since first committed frame of current epoch. Cursor is
 * not composited here; host draws it separately. On failure output untouched;
 * dirty is set only on success. All input/output storage must be disjoint.
 * Callback must not reenter; host owns callback context and destination. */
ESC_API esc_chx_status esc_chx_render(esc_chx *s,const esc_chx_paint_config *cfg,
    uint64_t elapsed_ms,bool reduced_motion,bool force,uint8_t *rgba,size_t stride,
    size_t cap,esc_chx_rect *dirty);
#ifdef __cplusplus
}
#endif
#endif
