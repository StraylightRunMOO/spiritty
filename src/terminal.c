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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef ESC_VERSION_STRING
#define ESC_VERSION_STRING "1.0.0-rc3"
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

/* xterm/ANSI 256-color palette, same math as parser.c's old static table.
 * Populated once at create, then mutated via OSC 4 / esc_terminal_set_palette_*. */
static uint32_t esc_palette_default_entry(int idx) {
    static const uint32_t base16[16] = {
        0x000000FFu, 0xCD0000FFu, 0x00CD00FFu, 0xCDCD00FFu, 0x0000EEFFu, 0xCD00CDFFu,
        0x00CDCDFFu, 0xE5E5E5FFu, 0x7F7F7FFFu, 0xFF0000FFu, 0x00FF00FFu, 0xFFFF00FFu,
        0x5C5CFFFFu, 0xFF00FFFFu, 0x00FFFFFFu, 0xFFFFFFFFu,
    };
    if (idx < 0 || idx > 255)
        return 0xFFFFFFFFu;
    if (idx < 16)
        return base16[idx];
    if (idx < 232) {
        int i = idx - 16;
        int r = (i / 36) % 6;
        int g = (i / 6) % 6;
        int b = i % 6;
        uint32_t rv = r ? (uint32_t)(55 + 40 * r) : 0u;
        uint32_t gv = g ? (uint32_t)(55 + 40 * g) : 0u;
        uint32_t bv = b ? (uint32_t)(55 + 40 * b) : 0u;
        return (rv << 24) | (gv << 16) | (bv << 8) | 0xFFu;
    }
    uint32_t v = (uint32_t)(8 + 10 * (idx - 232));
    return (v << 24) | (v << 16) | (v << 8) | 0xFFu;
}

uint32_t esc_terminal_palette_entry(const esc_terminal *t, int idx) {
    return t && idx >= 0 && idx < 256 ? t->palette[idx] : 0xffffffffu;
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

    for (int i = 0; i < 256; ++i)
        t->palette[i] = esc_palette_default_entry(i);
    t->mouse.last_button = t->mouse.last_row = t->mouse.last_col = -1;
    if (t->opts.palette && t->opts.palette_len) {
        if (t->opts.palette_len > 256)
            t->opts.palette_len = 256;
        memcpy(t->palette, t->opts.palette, t->opts.palette_len * sizeof(uint32_t));
        t->opts.palette = t->palette;
    }
    t->opts.palette = t->palette;
    t->opts.palette_len = 256;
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
    esc_buffer_clear(t->buf, t->default_attrs);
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
    for (int i = 0; i < ESC_URI_CAP; ++i)
        esc_memory_free(t->memory, t->uri_table.uris[i]);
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
    if (cols == esc_buffer_cols(t->buf) && rows == esc_buffer_rows(t->buf))
        return;
    if (t->alternate_screen) {
        if (!esc_buffer_resize(t->buf, rows, cols, t->default_attrs))
            return;
        t->wrap_pending = false;
    } else if (!esc_buffer_reflow(t->buf, rows, cols, esc_default_attrs_from_opts(&t->opts), &t->cursor,
                                  &t->wrap_pending, &t->saved_cursor))
        return;
    esc_parser_cursor_changed(t->parser);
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
    t->bracketed_paste = false;
    t->current_uri_id = 0;
    memset(&t->mouse, 0, sizeof t->mouse);
    t->mouse.last_button = t->mouse.last_row = t->mouse.last_col = -1;
    esc_buffer_set_scroll_region(t->buf, 0, esc_terminal_rows(t) - 1);
    esc_buffer_scroll_reset(t->buf);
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

    if ((size_t)rows > SIZE_MAX / (size_t)cols / sizeof(esc_cell))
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
        const esc_line *ln = esc_buffer_view_line(t->buf, r);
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
            if (t->cursor_visible && t->cursor.visible && !esc_buffer_scroll_offset(t->buf) &&
                r == t->cursor.row && c == t->cursor.col) {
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

    /* Prepare before clearing the retained target or consuming damage. */
    size_t n = v->draw_cells ? esc_terminal_flatten_active(t) : 0;
    if (v->draw_cells && !n)
        return;
    if (v->begin_frame)
        v->begin_frame(t->renderer->self);

    if (v->draw_cells) {
        esc_cell_batch batch = {
            .fonts = t->fonts,
            .cells = t->render_scratch,
            .cell_count = n,
            .cols = esc_buffer_cols(t->buf),
            .rows = esc_buffer_rows(t->buf),
            .cursor_row = t->cursor.row + (int32_t)esc_buffer_scroll_offset(t->buf),
            .cursor_col = t->cursor.col,
            .cursor_visible =
                t->cursor_visible && t->cursor.visible && !esc_buffer_scroll_offset(t->buf),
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

static int esc_mouse_build_cb(int button, int mods, bool motion, bool released_x10) {
    int cb;
    if (button >= 64) {
        cb = button; /* wheel codes include the 64/65 already */
    } else if (button == 3) {
        cb = 3; /* motion no-button; X10 treats as release */
    } else {
        cb = released_x10 ? 3 : (button & 0x03);
    }
    if (mods & 1)
        cb |= 4;
    if (mods & 2)
        cb |= 8;
    if (mods & 4)
        cb |= 16;
    if (motion)
        cb |= 32;
    return cb;
}

/* X10 fallback (CSI M <Cb+32> <Cx+32> <Cy+32>). Column + row are clamped to
 * the legacy 8-bit range (223), beyond which X10 simply cannot encode. */
static int esc_mouse_encode_x10(int cb, int col1, int row1, char out[8]) {
    if (col1 > 223)
        col1 = 223;
    if (row1 > 223)
        row1 = 223;
    out[0] = 0x1B;
    out[1] = '[';
    out[2] = 'M';
    out[3] = (char)(cb + 32);
    out[4] = (char)(col1 + 32);
    out[5] = (char)(row1 + 32);
    return 6;
}

void esc_terminal_send_mouse(esc_terminal *t, int32_t row, int32_t col, int32_t button,
                             bool pressed) {
    if (!t)
        return;
    if (button != 0 && button != 1 && button != 2 && button != 3 && button != 64 && button != 65)
        return;
    esc_mouse_state *m = &t->mouse;

    /* Nothing listening → nothing to send. */
    if (!(m->x10 || m->button_event || m->button_motion || m->any_motion))
        return;

    /* Clamp to visible grid; terminals number cells 1-based. */
    int32_t rows = esc_buffer_rows(t->buf);
    int32_t cols = esc_buffer_cols(t->buf);
    if (rows <= 0 || cols <= 0)
        return;
    if (row < 0)
        row = 0;
    else if (row >= rows)
        row = rows - 1;
    if (col < 0)
        col = 0;
    else if (col >= cols)
        col = cols - 1;

    /* Motion: button == 3 is the "motion over no button" marker; otherwise
     * `pressed` tells us press vs release. */
    bool motion = (button == 3);
    bool is_wheel = (button == 64 || button == 65);

    /* Which mode flags gate what gets sent: */
    if (!motion) {
        if (!(m->button_event || m->button_motion || m->any_motion) && !m->x10)
            return;
        /* X10 is press-only. */
        if (m->x10 && !m->button_event && !m->button_motion && !m->any_motion && !pressed)
            return;
    } else {
        /* Motion events only if 1002 (while held) or 1003 (always). */
        if (!m->button_motion && !m->any_motion)
            return;
        if (m->button_motion && !m->any_motion) {
            /* only report motion while a button is held */
            if (m->last_button < 0 || m->last_button == 3)
                return;
        }
    }

    /* De-dup motion to the same cell so dragging doesn't drown the host. */
    if (motion && row == m->last_row && col == m->last_col)
        return;

    int cb;
    if (motion) {
        int held = (m->last_button >= 0 && m->last_button != 3) ? m->last_button : 3;
        cb = esc_mouse_build_cb(held, 0, true, false);
    } else {
        cb = esc_mouse_build_cb(button, 0, false, !pressed && !is_wheel);
    }

    char buf[32];
    int n = 0;
    if (m->encode_sgr) {
        /* CSI < Cb ; Cx ; Cy  M (press/motion) or m (release). */
        char final = (!motion && !pressed && !is_wheel) ? 'm' : 'M';
        int raw_b = cb;
        if (!motion && !pressed && !is_wheel)
            raw_b = button & 3; /* strip the X10 release marker */
        n = snprintf(buf, sizeof buf, "\x1b[<%d;%d;%d%c", raw_b, col + 1, row + 1, final);
    } else if (m->encode_urxvt) {
        /* CSI Cb+32 ; Cx ; Cy M */
        n = snprintf(buf, sizeof buf, "\x1b[%d;%d;%dM", cb + 32, col + 1, row + 1);
    } else {
        n = esc_mouse_encode_x10(cb, col + 1, row + 1, buf);
    }
    if (n > 0 && n < (int)sizeof buf) {
        esc_event ev = {
            .kind = ESC_EV_DATA,
            .as.data.bytes = (const uint8_t *)buf,
            .as.data.len = (size_t)n,
        };
        esc_terminal_emit(t, &ev);
    }

    /* Remember state for motion fill-in. */
    if (!motion) {
        if (pressed && !is_wheel)
            m->last_button = button;
        else if (!pressed && !is_wheel)
            m->last_button = -1;
    }
    m->last_row = row;
    m->last_col = col;
}

/* ---- OSC 8 URI intern table ------------------------------------------- */

uint16_t esc_terminal_uri_intern(esc_terminal *t, const char *s, size_t n) {
    if (!t || !s || n == 0)
        return 0;
    /* Dedup: linear scan — 256 cap keeps it cheap and the common case
     * (same URI tagged on many cells) wins hugely. */
    for (int i = 0; i < ESC_URI_CAP; i++) {
        const char *u = t->uri_table.uris[i];
        if (u && strlen(u) == n && memcmp(u, s, n) == 0) {
            return (uint16_t)(i + 1);
        }
    }
    /* Never recycle a live id: old cells must not gain a different target. */
    int slot = t->uri_table.next % ESC_URI_CAP;
    if (t->uri_table.count == ESC_URI_CAP || n == SIZE_MAX)
        return 0;
    char *copy = esc_memory_alloc(t->memory, n + 1);
    if (!copy)
        return 0;
    memcpy(copy, s, n);
    copy[n] = '\0';
    esc_memory_free(t->memory, t->uri_table.uris[slot]);
    t->uri_table.uris[slot] = copy;
    t->uri_table.next = (uint16_t)((t->uri_table.next + 1) % ESC_URI_CAP);
    if (t->uri_table.count < ESC_URI_CAP)
        t->uri_table.count++;
    return (uint16_t)(slot + 1);
}

const char *esc_terminal_uri_lookup(const esc_terminal *t, uint16_t id) {
    if (!t || id == 0 || id > ESC_URI_CAP)
        return NULL;
    return t->uri_table.uris[id - 1];
}

/* Public hit-test. Row/col are viewport coordinates; scroll_offset is
 * applied here so a hit on row 0 while scrolled up reports from the
 * scrolled-in historical line (which currently has no URI tags → NULL). */
const char *esc_terminal_hit_test_uri(const esc_terminal *t, int32_t row, int32_t col) {
    if (!t || row < 0 || row >= esc_terminal_rows(t) || col < 0 || col >= esc_terminal_cols(t))
        return NULL;
    size_t off = esc_buffer_scroll_offset(t->buf);
    if ((size_t)row < off) {
        /* Historical row: scrollback doesn't carry URIs in v1. */
        return NULL;
    }
    int32_t active_row = row - (int32_t)off;
    const esc_cell *cell = esc_buffer_cell_const(t->buf, active_row, col);
    uint16_t id = cell ? cell->uri_id : 0;
    return esc_terminal_uri_lookup(t, id);
}

void esc_terminal_set_mouse_mode(esc_terminal *t, int mode, bool set) {
    if (!t)
        return;
    switch (mode) {
    case 9:
        t->mouse.x10 = set;
        break;
    case 1000:
        t->mouse.button_event = set;
        break;
    case 1002:
        t->mouse.button_motion = set;
        break;
    case 1003:
        t->mouse.any_motion = set;
        break;
    case 1006:
        t->mouse.encode_sgr = set;
        break;
    case 1015:
        t->mouse.encode_urxvt = set;
        break;
    default:
        break;
    }
    if (!set) {
        /* Any disable wipes remembered state so a later enable starts fresh. */
        t->mouse.last_button = -1;
    }
}

int esc_terminal_mouse_mode(const esc_terminal *t) {
    if (!t)
        return 0;
    int bits = 0;
    if (t->mouse.x10)
        bits |= 1 << 0;
    if (t->mouse.button_event)
        bits |= 1 << 1;
    if (t->mouse.button_motion)
        bits |= 1 << 2;
    if (t->mouse.any_motion)
        bits |= 1 << 3;
    if (t->mouse.encode_sgr)
        bits |= 1 << 4;
    if (t->mouse.encode_urxvt)
        bits |= 1 << 5;
    return bits;
}

/* ---- Paste (bracketed if DECSET 2004 set) ----------------------------- */

void esc_terminal_send_paste(esc_terminal *t, const char *utf8, size_t len) {
    if (!t || !utf8 || len == 0)
        return;
    /* Strip embedded ESC from the paste body to avoid injected sequences
     * running when bracketed paste isn't active — xterm does this
     * unconditionally. Build the payload into a transient buffer. */
    if (len > SIZE_MAX - 16)
        return;
    size_t cap = len + 16; /* room for 200~/201~ wrap */
    char *buf = esc_memory_alloc(t->memory, cap);
    if (!buf)
        return;
    size_t off = 0;
    if (t->bracketed_paste) {
        static const uint8_t lead[6] = {0x1b, '[', '2', '0', '0', '~'};
        memcpy(buf + off, lead, 6);
        off += 6;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char b = (unsigned char)utf8[i];
        if (b == 0x1B)
            continue; /* drop ESC */
        buf[off++] = (char)b;
    }
    if (t->bracketed_paste) {
        static const uint8_t trail[6] = {0x1b, '[', '2', '0', '1', '~'};
        memcpy(buf + off, trail, 6);
        off += 6;
    }
    esc_event ev = {
        .kind = ESC_EV_DATA,
        .as.data.bytes = (const uint8_t *)buf,
        .as.data.len = off,
    };
    esc_terminal_emit(t, &ev);
    esc_memory_free(t->memory, buf);
}

/* ---- Scrollback viewport ----------------------------------------------- */

size_t esc_terminal_scroll_offset(const esc_terminal *t) {
    return t ? esc_buffer_scroll_offset(t->buf) : 0;
}
size_t esc_terminal_scroll_max(const esc_terminal *t) {
    return t ? esc_buffer_scroll_max(t->buf) : 0;
}
void esc_terminal_scroll_to(esc_terminal *t, size_t offset) {
    if (t) {
        esc_selmgr_clear(t->selmgr);
        esc_buffer_scroll_to(t->buf, offset);
    }
}
void esc_terminal_scroll_by(esc_terminal *t, int64_t delta) {
    if (t) {
        esc_selmgr_clear(t->selmgr);
        esc_buffer_scroll_by(t->buf, delta);
    }
}
void esc_terminal_scroll_reset(esc_terminal *t) {
    if (t)
        esc_buffer_scroll_reset(t->buf);
}

/* ---- Palette & color ------------------------------------------------- */

void esc_terminal_set_palette_entry(esc_terminal *t, int idx, uint32_t rgba) {
    if (!t || idx < 0 || idx > 255)
        return;
    t->palette[idx] = rgba;
    esc_buffer_mark_all_dirty(t->buf);
}

uint32_t esc_terminal_get_palette_entry(const esc_terminal *t, int idx) {
    return esc_terminal_palette_entry(t, idx);
}

void esc_terminal_reset_palette_entry(esc_terminal *t, int idx) {
    if (!t || idx < 0 || idx > 255)
        return;
    t->palette[idx] = esc_palette_default_entry(idx);
    esc_buffer_mark_all_dirty(t->buf);
}

void esc_terminal_set_color(esc_terminal *t, int role, uint32_t rgba) {
    if (!t)
        return;
    switch (role) {
    case ESC_COLOR_FG:
        t->opts.color_fg = rgba;
        break;
    case ESC_COLOR_BG:
        t->opts.color_bg = rgba;
        break;
    case ESC_COLOR_CURSOR:
        t->opts.color_cursor = rgba;
        break;
    case ESC_COLOR_SELECTION:
        t->opts.color_selection = rgba;
        break;
    default:
        return;
    }
    /* Also refresh the default rendition the parser is emitting so new
     * writes pick up the new fg/bg immediately. */
    if (role == ESC_COLOR_FG)
        t->default_attrs.fg = rgba;
    if (role == ESC_COLOR_BG)
        t->default_attrs.bg = rgba;
    esc_parser_set_default_color(t->parser, role, rgba);
    esc_buffer_mark_all_dirty(t->buf);
}

uint32_t esc_terminal_get_color(const esc_terminal *t, int role) {
    if (!t)
        return 0;
    switch (role) {
    case ESC_COLOR_FG:
        return t->opts.color_fg;
    case ESC_COLOR_BG:
        return t->opts.color_bg;
    case ESC_COLOR_CURSOR:
        return t->opts.color_cursor;
    case ESC_COLOR_SELECTION:
        return t->opts.color_selection;
    default:
        return 0;
    }
}

void esc_terminal_reset_color(esc_terminal *t, int role) {
    /* Without a remembered original we just revert to the hard defaults —
     * the same values esc_options_default sets. Matches OSC 110/111/112
     * semantics closely enough for v1. */
    uint32_t v = 0;
    switch (role) {
    case ESC_COLOR_FG:
        v = 0xFFFFFFFFu;
        break;
    case ESC_COLOR_BG:
        v = 0x000000FFu;
        break;
    case ESC_COLOR_CURSOR:
        v = 0xFFFFFFFFu;
        break;
    case ESC_COLOR_SELECTION:
        v = 0x80808080u;
        break;
    default:
        return;
    }
    esc_terminal_set_color(t, role, v);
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
        esc_buffer_clear(alt, t->default_attrs);
        t->primary_buf = t->buf;
        t->primary_cursor = t->cursor;
        t->primary_wrap_pending = t->wrap_pending;
        t->buf = alt;
        t->cursor.row = t->cursor.col = 0;
    } else {
        esc_buffer_destroy(t->buf);
        t->buf = t->primary_buf;
        t->primary_buf = NULL;
        (void)esc_buffer_reflow(t->buf, t->opts.rows, t->opts.cols, esc_default_attrs_from_opts(&t->opts),
                                &t->primary_cursor, &t->primary_wrap_pending, &t->saved_cursor);
        t->opts.rows = esc_buffer_rows(t->buf);
        t->opts.cols = esc_buffer_cols(t->buf);
        t->cursor = t->primary_cursor;
    }
    t->alternate_screen = enable;
    t->wrap_pending = enable ? false : t->primary_wrap_pending;
    esc_parser_cursor_changed(t->parser);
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
