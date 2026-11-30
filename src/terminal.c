/*
 * terminal.c — ESCapade terminal core composition.
 *
 * Owns the buffer, parser, and selection manager. Public API surface lives
 * in `include/escapade/escapade.h`; internal state lives in `internal.h`.
 */
#define ESC_BUILDING 1

#include "internal.h"
#ifdef ESC_HAVE_FONTS
#include "escapade/escapade_font.h"
#endif

#include <stdlib.h>
#include <string.h>

#ifndef ESC_VERSION_STRING
#define ESC_VERSION_STRING "1.0.0-rc.1"
#endif

/* ---- Defaults ---------------------------------------------------------- */

void esc_options_default(esc_options *out) {
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->cols = 80;
    out->rows = 24;
    out->scrollback_lines = 10000;
    out->font_size = 14;
    out->color_fg = 0xFFFFFFFFu;
    out->color_bg = 0x000000FFu;
    out->color_cursor = 0xFFFFFFFFu;
    out->color_selection = 0x80808080u;
    out->palette = NULL;
    out->palette_len = 0;
    out->gpu_acceleration = true;
    out->cursor_blink = true;
    out->cursor_style = 0;
}

static esc_cell_attrs esc_default_attrs_from_opts(const esc_options *o) {
    esc_cell_attrs a = {
        .fg = o->color_fg,
        .bg = o->color_bg,
        .flags = 0,
        .underline_style = 0,
        ._pad = 0,
    };
    return a;
}

/* ---- Lifecycle --------------------------------------------------------- */

esc_terminal *esc_terminal_create(const esc_options *opts) {
    esc_terminal *t = (esc_terminal *)calloc(1, sizeof *t);
    if (!t)
        return NULL;
    t->memory = esc_memory_create();
    if (!t->memory) {
        free(t);
        return NULL;
    }
    if (opts) {
        t->opts = *opts;
    } else {
        esc_options_default(&t->opts);
    }
    if (t->opts.cols <= 0)
        t->opts.cols = 80;
    if (t->opts.rows <= 0)
        t->opts.rows = 24;
    if (t->opts.scrollback_lines < 0)
        t->opts.scrollback_lines = 0;

    if (t->opts.palette && t->opts.palette_len) {
        if (t->opts.palette_len > 256)
            t->opts.palette_len = 256;
        memcpy(t->palette, t->opts.palette, t->opts.palette_len * sizeof(uint32_t));
        t->opts.palette = t->palette;
    }
    t->default_attrs = esc_default_attrs_from_opts(&t->opts);
    t->cursor.row = 0;
    t->cursor.col = 0;
    t->cursor.visible = true;
    t->cursor.blink_state = false;
    t->cursor.attrs = t->default_attrs;
    t->saved_cursor = t->cursor;
    t->insert_mode = false;
    t->auto_wrap = true;
    t->origin_mode = false;
    t->cursor_visible = true;

    t->buf = esc_buffer_create(t->opts.rows, t->opts.cols, t->opts.scrollback_lines);
    if (!t->buf) {
        esc_memory_destroy(t->memory);
        free(t);
        return NULL;
    }
    t->parser = esc_parser_create(t);
    if (!t->parser) {
        esc_buffer_destroy(t->buf);
        esc_memory_destroy(t->memory);
        free(t);
        return NULL;
    }
    t->selmgr = esc_selmgr_create(t);
    if (!t->selmgr) {
        esc_parser_destroy(t->parser);
        esc_buffer_destroy(t->buf);
        esc_memory_destroy(t->memory);
        free(t);
        return NULL;
    }
    return t;
}

void esc_terminal_destroy(esc_terminal *t) {
    if (!t)
        return;
#ifdef ESC_HAVE_FONTS
    esc_font_set_destroy(t->fonts);
#endif
    esc_selmgr_destroy(t->selmgr);
    esc_parser_destroy(t->parser);
    esc_buffer_destroy(t->buf);
    esc_buffer_destroy(t->primary_buf);
    esc_memory_destroy(t->memory);
    free(t->render_scratch);
    free(t);
}

void esc_terminal_attach_renderer(esc_terminal *t, esc_renderer *r) {
    if (t)
        t->renderer = r;
}

void esc_terminal_set_event_cb(esc_terminal *t, esc_event_cb cb, void *user) {
    if (!t)
        return;
    t->event_cb = cb;
    t->event_user = user;
}

/* ---- I/O & state ------------------------------------------------------- */

void esc_terminal_write(esc_terminal *ESC_RESTRICT t, const uint8_t *ESC_RESTRICT data,
                        size_t len) {
    if (!t || !data || len == 0)
        return;
    esc_parser_feed(t->parser, data, len);
}

void esc_terminal_resize(esc_terminal *t, int32_t cols, int32_t rows) {
    if (!t || cols <= 0 || rows <= 0)
        return;
    if (!esc_buffer_resize(t->buf, rows, cols, t->default_attrs))
        return;
    t->wrap_pending = false;
    esc_selmgr_clear(t->selmgr);
    t->opts.cols = cols;
    t->opts.rows = rows;
    if (t->cursor.row >= rows)
        t->cursor.row = rows - 1;
    if (t->cursor.col >= cols)
        t->cursor.col = cols - 1;
    esc_event ev = {
        .kind = ESC_EV_RESIZE,
        .as.resize.cols = cols,
        .as.resize.rows = rows,
    };
    esc_terminal_emit(t, &ev);
}

void esc_terminal_clear(esc_terminal *t) {
    if (!t)
        return;
    t->wrap_pending = false;
    esc_parser_cursor_changed(t->parser);
    esc_selmgr_clear(t->selmgr);
    esc_buffer_clear(t->buf, t->default_attrs);
    t->cursor.row = 0;
    t->cursor.col = 0;
}

void esc_terminal_reset(esc_terminal *t) {
    if (!t)
        return;
    esc_terminal_alternate(t, false);
    t->wrap_pending = false;
    t->default_attrs = esc_default_attrs_from_opts(&t->opts);
    t->cursor_visible = true;
    esc_parser_reset(t->parser);
    esc_selmgr_clear(t->selmgr);
    esc_buffer_clear(t->buf, t->default_attrs);
    t->cursor.row = 0;
    t->cursor.col = 0;
    t->cursor.visible = true;
    t->saved_cursor = t->cursor;
    t->insert_mode = false;
    t->auto_wrap = true;
    t->origin_mode = false;
    t->default_attrs = esc_default_attrs_from_opts(&t->opts);
}

/* Flatten the active screen into t->render_scratch in row-major order.
 * Returns the cell count (cols * rows) on success, 0 on allocation
 * failure. The returned pointer is owned by the terminal and stays
 * valid until the next render call or destroy. */
static size_t esc_terminal_flatten_active(esc_terminal *t) {
    int32_t cols = esc_buffer_cols(t->buf);
    int32_t rows = esc_buffer_rows(t->buf);
    if (cols <= 0 || rows <= 0)
        return 0;

    size_t needed = (size_t)cols * (size_t)rows;
    if (needed > t->render_scratch_capacity) {
        esc_cell *p = (esc_cell *)realloc(t->render_scratch, needed * sizeof(esc_cell));
        if (!p)
            return 0;
        t->render_scratch = p;
        t->render_scratch_capacity = needed;
    }
    for (int32_t r = 0; r < rows; ++r) {
        const esc_line *ln = esc_buffer_line_const(t->buf, r);
        esc_cell *dst = t->render_scratch + (size_t)r * (size_t)cols;
        if (ln && ln->cells && ln->cols >= cols) {
            memcpy(dst, ln->cells, (size_t)cols * sizeof(esc_cell));
        } else if (ln && ln->cells && ln->cols > 0) {
            memcpy(dst, ln->cells, (size_t)ln->cols * sizeof(esc_cell));
            memset(dst + ln->cols, 0, (size_t)(cols - ln->cols) * sizeof(esc_cell));
        } else {
            memset(dst, 0, (size_t)cols * sizeof(esc_cell));
        }
    }
    const esc_selection *selection = esc_selmgr_selection(t->selmgr);
    int32_t sr = 0, sc = 0, er = 0, ec = 0;
    if (selection && selection->active) {
        sr = selection->start_row;
        sc = selection->start_col;
        er = selection->end_row;
        ec = selection->end_col;
        if (sr > er || (sr == er && sc > ec)) {
            int32_t v = sr;
            sr = er;
            er = v;
            v = sc;
            sc = ec;
            ec = v;
        }
    }
    for (int32_t r = 0; r < rows; ++r)
        for (int32_t c = 0; c < cols; ++c) {
            esc_cell *cell = &t->render_scratch[(size_t)r * (size_t)cols + (size_t)c];
            if (cell->attrs.flags & ESC_ATTR_REVERSE) {
                uint32_t color = cell->attrs.fg;
                cell->attrs.fg = cell->attrs.bg;
                cell->attrs.bg = color;
                cell->attrs.flags &= (uint16_t)~ESC_ATTR_REVERSE;
            }
            if (selection && selection->active && (r > sr || (r == sr && c >= sc)) &&
                (r < er || (r == er && c <= ec)))
                cell->attrs.bg = t->opts.color_selection;
            if (t->cursor_visible && t->cursor.visible && r == t->cursor.row &&
                c == t->cursor.col) {
                cell->attrs.bg = t->opts.color_cursor;
                cell->attrs.fg = t->opts.color_bg;
            }
        }
    return needed;
}

void esc_terminal_render(esc_terminal *t) {
    if (!t || !t->renderer || !t->renderer->vt)
        return;
    const esc_renderer_vtbl *v = t->renderer->vt;

    if (v->begin_frame)
        v->begin_frame(t->renderer->self);

    if (v->draw_cells) {
        size_t n = esc_terminal_flatten_active(t);
        esc_cell_batch batch = {
            .fonts = t->fonts,
            .cells = t->render_scratch,
            .cell_count = n,
            .cols = esc_buffer_cols(t->buf),
            .rows = esc_buffer_rows(t->buf),
            .cursor_row = t->cursor.row,
            .cursor_col = t->cursor.col,
            .cursor_visible = t->cursor_visible && t->cursor.visible,
            .time_seconds = t->time_seconds,
        };
        v->draw_cells(t->renderer->self, &batch);
    }

    if (v->end_frame)
        v->end_frame(t->renderer->self);
    esc_buffer_clear_dirty(t->buf);
}

void esc_terminal_set_time(esc_terminal *t, float seconds) {
    if (t)
        t->time_seconds = seconds;
}

int32_t esc_terminal_cols(const esc_terminal *t) { return t ? esc_buffer_cols(t->buf) : 0; }
int32_t esc_terminal_rows(const esc_terminal *t) { return t ? esc_buffer_rows(t->buf) : 0; }

/* ---- Cursor ------------------------------------------------------------ */

void esc_terminal_move_cursor(esc_terminal *t, int32_t row, int32_t col) {
    if (!t)
        return;
    int32_t rows = esc_buffer_rows(t->buf);
    int32_t cols = esc_buffer_cols(t->buf);
    t->wrap_pending = false;
    esc_parser_cursor_changed(t->parser);
    t->cursor.row = esc_clamp_i32(row, 0, rows ? rows - 1 : 0);
    t->cursor.col = esc_clamp_i32(col, 0, cols ? cols - 1 : 0);
}

void esc_terminal_get_cursor(const esc_terminal *t, int32_t *row, int32_t *col) {
    if (row)
        *row = t ? t->cursor.row : 0;
    if (col)
        *col = t ? t->cursor.col : 0;
}

/* ---- Cell access ------------------------------------------------------- */

const esc_cell *esc_terminal_cell_at(const esc_terminal *t, int32_t row, int32_t col) {
    if (!t)
        return NULL;
    return esc_buffer_cell_const(t->buf, row, col);
}

/* ---- Selection --------------------------------------------------------- */

void esc_terminal_selection_begin(esc_terminal *t, int32_t row, int32_t col, esc_sel_mode mode) {
    if (t)
        esc_selmgr_begin(t->selmgr, row, col, mode);
}
void esc_terminal_selection_extend(esc_terminal *t, int32_t row, int32_t col) {
    if (t)
        esc_selmgr_extend(t->selmgr, row, col);
}
void esc_terminal_selection_clear(esc_terminal *t) {
    if (t)
        esc_selmgr_clear(t->selmgr);
}
char *esc_terminal_selection_text(const esc_terminal *t) {
    if (!t) {
        char *s = (char *)malloc(1);
        if (s)
            s[0] = '\0';
        return s;
    }
    return esc_selmgr_text(t->selmgr);
}
void esc_string_free(char *s) { free(s); }

/* ---- Input forwarding -------------------------------------------------- */

void esc_terminal_send_key(esc_terminal *t, const char *utf8, size_t len) {
    if (!t || !utf8 || len == 0)
        return;
    /* Forward upstream as data event — the host (telnet/PTY) decides what
     * to do with it. This matches xterm's "the program reads from stdin"
     * model: keystrokes echo only when the program echoes them back. */
    esc_event ev = {
        .kind = ESC_EV_DATA,
        .as.data.bytes = (const uint8_t *)utf8,
        .as.data.len = len,
    };
    esc_terminal_emit(t, &ev);
}

void esc_terminal_send_mouse(esc_terminal *t, int32_t row, int32_t col, int32_t button,
                             bool pressed) {
    (void)t;
    (void)row;
    (void)col;
    (void)button;
    (void)pressed;
    /* Mouse-reporting (X10/SGR) lives behind DECSET 1000/1006; we'll wire
     * the encoder up when those modes flip on. For now: drop. */
}

bool esc_terminal_set_custom_shader(esc_terminal *t, const char *glsl_source) {
    if (!t || !t->renderer || !t->renderer->vt || !t->renderer->vt->set_custom_shader)
        return false;
    return t->renderer->vt->set_custom_shader(t->renderer->self, glsl_source);
}

const char *esc_version(void) { return ESC_VERSION_STRING; }

void esc_terminal_alternate(esc_terminal *t, bool enable) {
    if (!t || t->alternate_screen == enable)
        return;
    if (enable) {
        esc_buffer *alt = esc_buffer_create(t->opts.rows, t->opts.cols, 0);
        if (!alt)
            return;
        t->primary_buf = t->buf;
        t->primary_cursor = t->cursor;
        t->buf = alt;
        t->cursor.row = t->cursor.col = 0;
    } else {
        esc_buffer_destroy(t->buf);
        t->buf = t->primary_buf;
        t->primary_buf = NULL;
        (void)esc_buffer_resize(t->buf, t->opts.rows, t->opts.cols, t->default_attrs);
        t->opts.rows = esc_buffer_rows(t->buf);
        t->opts.cols = esc_buffer_cols(t->buf);
        t->cursor = t->primary_cursor;
        esc_terminal_move_cursor(t, t->cursor.row, t->cursor.col);
    }
    t->alternate_screen = enable;
    t->wrap_pending = false;
    esc_selmgr_clear(t->selmgr);
    esc_buffer_mark_all_dirty(t->buf);
}

#ifdef ESC_HAVE_FONTS
void esc_terminal_set_fonts(esc_terminal *t, esc_font_set *fonts) {
    if (!t || t->fonts == fonts)
        return;
    esc_font_set *retained = esc_font_set_retain(fonts);
    esc_font_set_destroy(t->fonts);
    t->fonts = retained;
    esc_buffer_mark_all_dirty(t->buf);
}
#endif
