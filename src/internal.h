/*
 * internal.h — types shared across core translation units.
 *
 * NOT installed. Public API lives under include/escapade/.
 */
#ifndef ESC_INTERNAL_H
#define ESC_INTERNAL_H

#include "escapade/escapade.h"
#include "escapade/escapade_renderer.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Explicit owner heap. No allocator is selected through TLS. */
typedef struct esc_memory esc_memory;
esc_memory *esc_memory_create(void);
void esc_memory_destroy(esc_memory *m);
void *esc_memory_alloc(esc_memory *m, size_t n);
void esc_memory_free(esc_memory *m, void *p);
void esc_memory_fail_after(esc_memory *m, size_t n);
size_t esc_memory_allocations(const esc_memory *m);
void *esc_memory_native(esc_memory *m);

/* ---- Cursor / saved cursor state -------------------------------------- */

typedef struct {
    int32_t row, col;
    bool visible;
    bool blink_state;
    esc_cell_attrs attrs;
} esc_cursor;

/* ---- Selection -------------------------------------------------------- */

typedef struct {
    bool active;
    esc_sel_mode mode;
    int32_t start_row, start_col;
    int32_t end_row, end_col;
} esc_selection;

/* ---- Line ------------------------------------------------------------- */

typedef struct {
    esc_memory *memory;
    bool owns_memory;
    bool wrapped;
    int32_t wrap_cols; /* used prefix before a soft wrap (excludes wide-glyph padding) */
    esc_cell *cells; /* alignas(64) row buffer */
    int32_t cols;
    bool dirty;
} esc_line;

/* Per-line ops */
void esc_line_init(esc_line *ln, int32_t cols);
void esc_line_free(esc_line *ln);
void esc_line_resize(esc_line *ln, int32_t cols, esc_cell_attrs default_attrs);
void esc_line_clear(esc_line *ln, esc_cell_attrs default_attrs);
void esc_line_clear_range(esc_line *ln, int32_t start, int32_t end, esc_cell_attrs default_attrs);
/* UTF-8 text of the line (caller frees with esc_string_free). */
char *esc_line_text(const esc_line *ln);
char *esc_line_text_range(const esc_line *ln, int32_t start, int32_t end);
bool esc_codepoint_is_word(uint32_t cp);
int esc_unicode_width(uint32_t cp);
bool esc_unicode_break(uint32_t before, uint32_t after, int32_t *state);

typedef struct esc_history_record esc_history_record;
esc_history_record *esc_history_record_create(esc_memory *m, const esc_line *line);
void esc_history_record_destroy(esc_memory *m, esc_history_record *h);
bool esc_history_record_read(const esc_history_record *h, esc_line *line);
bool esc_history_record_update(esc_history_record *h, const esc_line *line);
int32_t esc_history_record_cols(const esc_history_record *h);

/* ---- Buffer (active screen + scrollback) ------------------------------ */

typedef struct esc_buffer esc_buffer;

esc_buffer *esc_buffer_create(int32_t rows, int32_t cols, int32_t scrollback_max);
void esc_buffer_destroy(esc_buffer *b);

int32_t esc_buffer_rows(const esc_buffer *b);
int32_t esc_buffer_cols(const esc_buffer *b);

esc_line *esc_buffer_line(esc_buffer *b, int32_t row);
const esc_line *esc_buffer_line_const(const esc_buffer *b, int32_t row);
esc_cell *esc_buffer_cell(esc_buffer *b, int32_t row, int32_t col);
const esc_cell *esc_buffer_cell_const(const esc_buffer *b, int32_t row, int32_t col);

bool esc_buffer_resize(esc_buffer *b, int32_t rows, int32_t cols, esc_cell_attrs default_attrs);
/* Transactional main-screen reflow, including history and cursor anchors. */
bool esc_buffer_reflow(esc_buffer *b, int32_t rows, int32_t cols, esc_cell_attrs def,
                       esc_cursor *cursor, bool *pending, esc_cursor *saved);
void esc_buffer_clear(esc_buffer *b, esc_cell_attrs default_attrs);
void esc_buffer_clear_line(esc_buffer *b, int32_t row, esc_cell_attrs def);
void esc_buffer_clear_range(esc_buffer *b, int32_t start_row, int32_t start_col, int32_t end_row,
                            int32_t end_col, esc_cell_attrs def);

/* Scroll the active region up by `count` lines; lines that fall off the
 * top get pushed into scrollback. New lines at the bottom are blank. */
void esc_buffer_scroll_up(esc_buffer *b, int32_t count, esc_cell_attrs def);
void esc_buffer_scroll_down(esc_buffer *b, int32_t count, esc_cell_attrs def);

void esc_buffer_insert_lines(esc_buffer *b, int32_t row, int32_t count, esc_cell_attrs def);
void esc_buffer_delete_lines(esc_buffer *b, int32_t row, int32_t count, esc_cell_attrs def);
void esc_buffer_insert_chars(esc_buffer *b, int32_t row, int32_t col, int32_t count,
                             esc_cell_attrs def);
void esc_buffer_delete_chars(esc_buffer *b, int32_t row, int32_t col, int32_t count,
                             esc_cell_attrs def);

/* Write a single codepoint at (row,col); does not advance. */
void esc_buffer_write_cp(esc_buffer *b, int32_t row, int32_t col, uint32_t cp,
                         esc_cell_attrs attrs);

size_t esc_buffer_scrollback_size(const esc_buffer *b);
size_t esc_buffer_scrollback_max(const esc_buffer *b);
const esc_line *esc_buffer_scrollback_at(const esc_buffer *b, size_t idx);

/* Mark all visible rows dirty. */
void esc_buffer_mark_all_dirty(esc_buffer *b);
void esc_buffer_clear_dirty(esc_buffer *b);

/* Concatenated UTF-8 text of the visible screen (caller frees). */
char *esc_buffer_text(const esc_buffer *b);

size_t esc_buffer_allocations(const esc_buffer *b);
void esc_buffer_set_memory_failure(esc_buffer *b, size_t n);
void esc_terminal_alternate(esc_terminal *t, bool enable);

int32_t esc_buffer_scroll_top(const esc_buffer *b);
int32_t esc_buffer_scroll_bot(const esc_buffer *b);
void esc_buffer_set_scroll_region(esc_buffer *b, int32_t top, int32_t bot);
size_t esc_buffer_scroll_offset(const esc_buffer *b);
size_t esc_buffer_scroll_max(const esc_buffer *b);
void esc_buffer_scroll_to(esc_buffer *b, size_t offset);
void esc_buffer_scroll_by(esc_buffer *b, int64_t delta);
void esc_buffer_scroll_reset(esc_buffer *b);
const esc_line *esc_buffer_view_line(const esc_buffer *b, int32_t row);
uint16_t esc_terminal_uri_intern(esc_terminal *t, const char *text, size_t len);
const char *esc_terminal_uri_lookup(const esc_terminal *t, uint16_t id);
void esc_terminal_set_mouse_mode(esc_terminal *t, int mode, bool set);
uint32_t esc_terminal_palette_entry(const esc_terminal *t, int idx);

/* ---- Parser ----------------------------------------------------------- */

typedef struct esc_parser esc_parser;

esc_parser *esc_parser_create(struct esc_terminal *owner);
void esc_parser_destroy(esc_parser *p);
void esc_parser_set_default_color(esc_parser *p, int role, uint32_t rgba);
void esc_parser_cursor_changed(esc_parser *p);
void esc_parser_reset(esc_parser *p);
void esc_parser_feed(esc_parser *p, const uint8_t *data, size_t len);

/* ---- Selection manager ------------------------------------------------ */

typedef struct esc_selmgr esc_selmgr;

esc_selmgr *esc_selmgr_create(struct esc_terminal *owner);
void esc_selmgr_destroy(esc_selmgr *sm);
void esc_selmgr_begin(esc_selmgr *sm, int32_t row, int32_t col, esc_sel_mode m);
void esc_selmgr_extend(esc_selmgr *sm, int32_t row, int32_t col);
void esc_selmgr_clear(esc_selmgr *sm);
bool esc_selmgr_active(const esc_selmgr *sm);
char *esc_selmgr_text(const esc_selmgr *sm);
const esc_selection *esc_selmgr_selection(const esc_selmgr *sm);

/* ---- Terminal internals (visible to parser/selmgr) -------------------- */

/* Mouse-reporting mode flags; each flipped by DECSET/DECRST private 1000
 * family. `encode_sgr` wins over `encode_urxvt` wins over the X10 fallback. */
typedef struct {
    bool x10;            /* DECSET 9  — press-only legacy X10 */
    bool button_event;   /* DECSET 1000 — press + release */
    bool button_motion;  /* DECSET 1002 — press/release + motion while held */
    bool any_motion;     /* DECSET 1003 — press/release + any motion */
    bool encode_sgr;     /* DECSET 1006 — CSI < Cb;Cx;Cy M/m */
    bool encode_urxvt;   /* DECSET 1015 — CSI Cb;Cx;Cy M */
    int32_t last_button; /* last pressed button, for motion fill-in */
    int32_t last_row, last_col;
} esc_mouse_state;

/* Bounded OSC 8 URI table. When full, new links have no tag; existing
 * cells cannot silently change their targets through intern-slot reuse. */
#define ESC_URI_CAP 256
typedef struct {
    char *uris[ESC_URI_CAP]; /* malloc'd NUL-terminated; NULL when empty */
    uint16_t count;          /* total unique uris ever interned (saturates) */
    uint16_t next;           /* next slot index for LRU replacement */
} esc_uri_table;

struct esc_terminal {
    esc_memory *memory;
    esc_buffer *primary_buf;
    esc_cursor primary_cursor;
    bool primary_wrap_pending;
    bool alternate_screen;
    bool wrap_pending;
    bool bracketed_paste;
    esc_mouse_state mouse;
    esc_uri_table uri_table;
    uint16_t current_uri_id;
    uint32_t palette[256];
    esc_font_set *fonts;
    esc_options opts;
    esc_renderer *renderer;
    esc_event_cb event_cb;
    void *event_user;

    esc_buffer *buf;
    esc_parser *parser;
    esc_selmgr *selmgr;

    esc_cursor cursor;
    esc_cursor saved_cursor;

    esc_cell_attrs default_attrs; /* SGR rendition the parser is currently emitting */
    bool insert_mode;
    bool auto_wrap;
    bool origin_mode;
    bool cursor_visible;

    char window_title[256];

    /* Render scratch — flattened active screen rebuilt each render call. */
    esc_cell *render_scratch;
    size_t render_scratch_capacity;

    /* Wall-clock seconds since terminal creation, advanced by the host
     * via esc_terminal_set_time(). Forwarded to the renderer for iTime. */
    float time_seconds;
};

/* Clamp helper used by parser/selmgr/terminal. */
static inline int32_t esc_clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void esc_terminal_emit(struct esc_terminal *t, const esc_event *ev) {
    if (t && t->event_cb)
        t->event_cb(ev, t->event_user);
}

#ifdef __cplusplus
}
#endif

#endif /* ESC_INTERNAL_H */
