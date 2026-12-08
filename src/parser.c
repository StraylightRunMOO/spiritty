/*
 * parser.c — VT100/ANSI escape sequence FSM (C11 port).
 *
 * Ported from the legacy `src/ansi_parser.cpp`. The state-machine topology
 * follows Paul Williams' VT500 dispatch model; only the transitions and
 * dispatch *we actually use* are wired up here. Bytes that don't match a
 * known dispatch return to GROUND and are dropped silently — that is the
 * correct behaviour per the spec.
 *
 * Hot path: `process_byte()` is called once per input byte. The branches
 * are arranged so that the GROUND/PRINT path (the common case for plain
 * text) is the shortest.
 */
#define ESC_BUILDING 1

#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Constants ---------------------------------------------------------- */

#define ESC_MAX_PARAMS 16
#define ESC_OSC_BUF_MAX 4096
#define ESC_INTERMEDIATE_MAX 4

/* xterm/ANSI 256-color palette (compressed from the legacy init_color_palette).
 * Index 0..15 = system colors, 16..231 = 6×6×6 cube, 232..255 = grayscale. */
static uint32_t esc_palette_default(int idx) {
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
    /* Grayscale */
    uint32_t v = (uint32_t)(8 + 10 * (idx - 232));
    return (v << 24) | (v << 16) | (v << 8) | 0xFFu;
}

/* ---- States ------------------------------------------------------------- */

typedef enum {
    ESC_PS_GROUND = 0,
    ESC_PS_ESCAPE,
    ESC_PS_ESCAPE_INTERMEDIATE,
    ESC_PS_CSI_ENTRY,
    ESC_PS_CSI_PARAM,
    ESC_PS_CSI_INTERMEDIATE,
    ESC_PS_CSI_IGNORE,
    ESC_PS_OSC_STRING,
    ESC_PS_DCS_ENTRY,
    ESC_PS_DCS_PARAM,
    ESC_PS_DCS_INTERMEDIATE,
    ESC_PS_DCS_IGNORE,
    ESC_PS_DCS_PASSTHROUGH,
    ESC_PS_SOS_PM_APC
} esc_pstate;

/* ---- Parser handle ----------------------------------------------------- */

struct esc_parser {
    struct esc_terminal *owner;

    esc_pstate state;
    int32_t params[ESC_MAX_PARAMS];
    int32_t nparams;
    bool param_started; /* did we see at least one digit since last CLEAR? */
    bool private_csi;   /* '?' prefix */
    char intermediates[ESC_INTERMEDIATE_MAX + 1];
    int32_t nintermediates;
    char osc_buf[ESC_OSC_BUF_MAX];
    int32_t osc_len;
    bool osc_saw_esc;

    /* UTF-8 reassembly */
    uint32_t utf8_min;
    uint32_t last_cp;
    int32_t grapheme_state;
    int32_t cluster_row, cluster_col;
    bool has_cluster;
    uint32_t utf8_cp;
    int32_t utf8_remaining;

    /* SGR state mirrored from legacy GraphicsRendition */
    esc_cell_attrs gr;
};

static uint32_t esc_palette(const esc_parser *p, int idx) {
    if (idx >= 0 && (size_t)idx < p->owner->opts.palette_len && p->owner->opts.palette)
        return p->owner->opts.palette[idx];
    return esc_palette_default(idx);
}

/* ---- Helpers ----------------------------------------------------------- */

static void esc_parser_clear_pi(esc_parser *p) {
    p->nparams = 0;
    p->param_started = false;
    p->private_csi = false;
    p->nintermediates = 0;
    p->intermediates[0] = '\0';
}

static int32_t esc_parser_param(const esc_parser *p, int32_t idx, int32_t dflt) {
    if (idx >= p->nparams)
        return dflt;
    int32_t v = p->params[idx];
    return v <= 0 ? dflt : v;
}

static void esc_parser_add_param_digit(esc_parser *p, char c) {
    if (!p->param_started) {
        if (p->nparams >= ESC_MAX_PARAMS)
            return;
        p->params[p->nparams++] = 0;
        p->param_started = true;
    }
    int32_t *slot = &p->params[p->nparams - 1];
    if (*slot < 100000)
        *slot = (*slot * 10) + (c - '0');
}

static void esc_parser_param_sep(esc_parser *p) {
    /* If we never saw a digit between separators (e.g. ";;"), record an
     * implicit zero. Otherwise just close the current param so the next
     * digit opens a fresh slot via esc_parser_add_param_digit. */
    if (!p->param_started && p->nparams < ESC_MAX_PARAMS) {
        p->params[p->nparams++] = 0;
    }
    p->param_started = false;
}

static void esc_parser_add_intermediate(esc_parser *p, char c) {
    if (p->nintermediates < ESC_INTERMEDIATE_MAX) {
        p->intermediates[p->nintermediates++] = c;
        p->intermediates[p->nintermediates] = '\0';
    }
}

/* ---- Cursor / scroll plumbing ------------------------------------------ */

static int32_t esc_clamp_row(struct esc_terminal *t, int32_t row) {
    return esc_clamp_i32(row, t->origin_mode ? esc_buffer_scroll_top(t->buf) : 0,
                         t->origin_mode ? esc_buffer_scroll_bot(t->buf)
                                        : esc_buffer_rows(t->buf) - 1);
}
static int32_t esc_clamp_col(struct esc_terminal *t, int32_t col) {
    return esc_clamp_i32(col, 0, esc_buffer_cols(t->buf) - 1);
}

static void esc_cursor_set(struct esc_terminal *t, int32_t row, int32_t col) {
    t->wrap_pending = false;
    t->cursor.row = esc_clamp_row(t, row);
    t->cursor.col = esc_clamp_col(t, col);
}

static void esc_newline(struct esc_terminal *t) {
    if (t->cursor.row == esc_buffer_scroll_bot(t->buf))
        esc_buffer_scroll_up(t->buf, 1, t->default_attrs);
    else if (t->cursor.row + 1 < esc_buffer_rows(t->buf))
        ++t->cursor.row;
}

/* ---- Print handler ----------------------------------------------------- */

static void esc_handle_print_cp(esc_parser *p, uint32_t cp) {
    esc_terminal *t = p->owner;
    if (!t || !t->buf)
        return;
    bool boundary = !p->has_cluster ||
                    (cp >= 0x20 && cp < 0x7f && p->last_cp >= 0x20 && p->last_cp < 0x7f) ||
                    esc_unicode_break(p->last_cp, cp, &p->grapheme_state);
    if (!boundary) {
        esc_cell *cell = esc_buffer_cell(t->buf, p->cluster_row, p->cluster_col);
        if (cell && cell->width && cell->grapheme_len) {
            if (cell->grapheme_len < 16)
                cell->combining[cell->grapheme_len++ - 1] = cp;
            else
                cell->combining[14] = 0xfffd;
            esc_buffer_line(t->buf, p->cluster_row)->dirty = true;
            p->last_cp = cp;
            return;
        }
    }
    int width = cp < 0x7f ? 1 : esc_unicode_width(cp);
    if (width < 1)
        width = 1;
    int32_t cols = esc_buffer_cols(t->buf);
    if (width == 2 && cols < 2) {
        cp = 0xfffd;
        width = 1;
    }
    if (t->wrap_pending || (width == 2 && t->cursor.col == cols - 1)) {
        if (t->auto_wrap) {
            esc_line *previous = esc_buffer_line(t->buf, t->cursor.row);
            previous->wrapped = true;
            previous->wrap_cols = t->wrap_pending ? cols : t->cursor.col;
            t->cursor.col = 0;
            esc_newline(t);
        }
        t->wrap_pending = false;
    }
    if (t->insert_mode)
        esc_buffer_insert_chars(t->buf, t->cursor.row, t->cursor.col, width, p->gr);
    esc_buffer_write_cp(t->buf, t->cursor.row, t->cursor.col, cp, p->gr);
    esc_buffer_cell(t->buf, t->cursor.row, t->cursor.col)->uri_id = t->current_uri_id;
    if (width == 2)
        esc_buffer_cell(t->buf, t->cursor.row, t->cursor.col + 1)->uri_id = t->current_uri_id;
    p->cluster_row = t->cursor.row;
    p->cluster_col = t->cursor.col;
    p->last_cp = cp;
    p->has_cluster = true;
    if (t->cursor.col + width >= cols) {
        t->cursor.col = cols - 1;
        t->wrap_pending = t->auto_wrap;
    } else
        t->cursor.col += width;
}

static void esc_handle_print(esc_parser *p, uint8_t byte) {
    if (p->utf8_remaining) {
        if ((byte & 0xc0) == 0x80) {
            p->utf8_cp = (p->utf8_cp << 6) | (byte & 0x3f);
            if (!--p->utf8_remaining) {
                uint32_t cp = p->utf8_cp;
                if (cp < p->utf8_min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
                    cp = 0xfffd;
                esc_handle_print_cp(p, cp);
            }
            return;
        }
        p->utf8_remaining = 0;
        esc_handle_print_cp(p, 0xfffd);
    }
    if (byte < 0x80)
        esc_handle_print_cp(p, byte);
    else if (byte >= 0xc2 && byte <= 0xdf) {
        p->utf8_cp = byte & 31;
        p->utf8_remaining = 1;
        p->utf8_min = 0x80;
    } else if (byte >= 0xe0 && byte <= 0xef) {
        p->utf8_cp = byte & 15;
        p->utf8_remaining = 2;
        p->utf8_min = 0x800;
    } else if (byte >= 0xf0 && byte <= 0xf4) {
        p->utf8_cp = byte & 7;
        p->utf8_remaining = 3;
        p->utf8_min = 0x10000;
    } else
        esc_handle_print_cp(p, 0xfffd);
}

/* ---- C0 handlers ------------------------------------------------------- */

static void esc_handle_c0(esc_parser *p, uint8_t b) {
    struct esc_terminal *t = p->owner;
    if (b != 0x07) {
        t->wrap_pending = false;
        p->has_cluster = false;
    }
    switch (b) {
    case 0x07: /* BEL */ {
        esc_event ev = {.kind = ESC_EV_BELL};
        esc_terminal_emit(t, &ev);
        break;
    }
    case 0x08: /* BS */
        if (t->cursor.col > 0)
            t->cursor.col--;
        if (esc_buffer_cell(t->buf, t->cursor.row, t->cursor.col)->width == 0 && t->cursor.col > 0)
            --t->cursor.col;
        break;
    case 0x09: /* HT */ {
        int32_t cols = esc_buffer_cols(t->buf);
        int32_t next = (t->cursor.col / 8 + 1) * 8;
        t->cursor.col = next < cols ? next : cols - 1;
        break;
    }
    case 0x0A: /* LF */
    case 0x0B: /* VT */
    case 0x0C: /* FF */
        esc_newline(t);
        break;
    case 0x0D: /* CR */
        t->cursor.col = 0;
        break;
    default:
        /* Drop silently — NUL, SO/SI charset shifts, etc. */
        break;
    }
}

/* ---- SGR --------------------------------------------------------------- */

static void esc_apply_sgr(esc_parser *p) {
    if (p->nparams == 0) {
        /* Bare CSI m == reset */
        p->gr = (esc_cell_attrs){
            .fg = p->owner->opts.color_fg,
            .bg = p->owner->opts.color_bg,
            .flags = 0,
            .underline_style = 0,
            ._pad = 0,
        };
        return;
    }
    for (int32_t i = 0; i < p->nparams; ++i) {
        int32_t pv = p->params[i];
        if (pv == 0) {
            p->gr = (esc_cell_attrs){
                .fg = p->owner->opts.color_fg,
                .bg = p->owner->opts.color_bg,
                .flags = 0,
                .underline_style = 0,
                ._pad = 0,
            };
        } else if (pv == 1) {
            p->gr.flags |= ESC_ATTR_BOLD;
        } else if (pv == 2) {
            p->gr.flags |= ESC_ATTR_DIM;
        } else if (pv == 3) {
            p->gr.flags |= ESC_ATTR_ITALIC;
        } else if (pv == 4) {
            p->gr.flags |= ESC_ATTR_UNDERLINE;
            p->gr.underline_style = 1;
        } else if (pv == 5) {
            p->gr.flags |= ESC_ATTR_BLINK;
        } else if (pv == 7) {
            p->gr.flags |= ESC_ATTR_REVERSE;
        } else if (pv == 8) {
            p->gr.flags |= ESC_ATTR_HIDDEN;
        } else if (pv == 9) {
            p->gr.flags |= ESC_ATTR_STRIKETHROUGH;
        } else if (pv == 21) {
            p->gr.underline_style = 2; /* double underline */
            p->gr.flags |= ESC_ATTR_UNDERLINE;
        } else if (pv == 22) {
            p->gr.flags &= (uint16_t)~(ESC_ATTR_BOLD | ESC_ATTR_DIM);
        } else if (pv == 23) {
            p->gr.flags &= (uint16_t)~ESC_ATTR_ITALIC;
        } else if (pv == 24) {
            p->gr.flags &= (uint16_t)~ESC_ATTR_UNDERLINE;
            p->gr.underline_style = 0;
        } else if (pv == 25) {
            p->gr.flags &= (uint16_t)~ESC_ATTR_BLINK;
        } else if (pv == 27) {
            p->gr.flags &= (uint16_t)~ESC_ATTR_REVERSE;
        } else if (pv == 28) {
            p->gr.flags &= (uint16_t)~ESC_ATTR_HIDDEN;
        } else if (pv == 29) {
            p->gr.flags &= (uint16_t)~ESC_ATTR_STRIKETHROUGH;
        } else if (pv >= 30 && pv <= 37) {
            p->gr.fg = esc_palette(p, pv - 30);
        } else if (pv == 38) {
            /* 38;5;N or 38;2;R;G;B */
            if (i + 2 < p->nparams && p->params[i + 1] == 5) {
                p->gr.fg = esc_palette(p, p->params[i + 2]);
                i += 2;
            } else if (i + 4 < p->nparams && p->params[i + 1] == 2) {
                uint32_t r = (uint32_t)(p->params[i + 2] & 0xFF);
                uint32_t g = (uint32_t)(p->params[i + 3] & 0xFF);
                uint32_t b = (uint32_t)(p->params[i + 4] & 0xFF);
                p->gr.fg = (r << 24) | (g << 16) | (b << 8) | 0xFFu;
                i += 4;
            }
        } else if (pv == 39) {
            p->gr.fg = p->owner->opts.color_fg;
        } else if (pv >= 40 && pv <= 47) {
            p->gr.bg = esc_palette(p, pv - 40);
        } else if (pv == 48) {
            if (i + 2 < p->nparams && p->params[i + 1] == 5) {
                p->gr.bg = esc_palette(p, p->params[i + 2]);
                i += 2;
            } else if (i + 4 < p->nparams && p->params[i + 1] == 2) {
                uint32_t r = (uint32_t)(p->params[i + 2] & 0xFF);
                uint32_t g = (uint32_t)(p->params[i + 3] & 0xFF);
                uint32_t b = (uint32_t)(p->params[i + 4] & 0xFF);
                p->gr.bg = (r << 24) | (g << 16) | (b << 8) | 0xFFu;
                i += 4;
            }
        } else if (pv == 49) {
            p->gr.bg = p->owner->opts.color_bg;
        } else if (pv >= 90 && pv <= 97) {
            p->gr.fg = esc_palette(p, pv - 90 + 8);
        } else if (pv >= 100 && pv <= 107) {
            p->gr.bg = esc_palette(p, pv - 100 + 8);
        }
        /* unknown SGR params: ignore */
    }
}

/* ---- CSI dispatch ------------------------------------------------------ */

static void esc_csi_dispatch(esc_parser *p, uint8_t final_byte) {
    struct esc_terminal *t = p->owner;
    if (!t || !t->buf)
        return;

    int32_t rows = esc_buffer_rows(t->buf);
    int32_t cols = esc_buffer_cols(t->buf);

    switch (final_byte) {
    case 'A': { /* CUU */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row - n, t->cursor.col);
        break;
    }
    case 'B': { /* CUD */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row + n, t->cursor.col);
        break;
    }
    case 'C': { /* CUF */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row, t->cursor.col + n);
        break;
    }
    case 'D': { /* CUB */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row, t->cursor.col - n);
        break;
    }
    case 'E': { /* CNL */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row + n, 0);
        break;
    }
    case 'F': { /* CPL */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row - n, 0);
        break;
    }
    case 'G': { /* CHA */
        int32_t c = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, t->cursor.row, c - 1);
        break;
    }
    case 'H': /* CUP */
    case 'f': /* HVP */ {
        int32_t r = esc_parser_param(p, 0, 1);
        int32_t c = esc_parser_param(p, 1, 1);
        esc_cursor_set(t, r - 1 + (t->origin_mode ? esc_buffer_scroll_top(t->buf) : 0), c - 1);
        break;
    }
    case 'J': { /* ED */
        int32_t mode = (p->nparams == 0) ? 0 : p->params[0];
        if (mode == 0) {
            esc_buffer_clear_range(t->buf, t->cursor.row, t->cursor.col, rows - 1, cols - 1,
                                   t->default_attrs);
        } else if (mode == 1) {
            esc_buffer_clear_range(t->buf, 0, 0, t->cursor.row, t->cursor.col, t->default_attrs);
        } else if (mode == 2 || mode == 3) {
            esc_buffer_clear(t->buf, t->default_attrs);
        }
        break;
    }
    case 'K': { /* EL */
        int32_t mode = (p->nparams == 0) ? 0 : p->params[0];
        esc_line *ln = esc_buffer_line(t->buf, t->cursor.row);
        if (!ln)
            break;
        /* esc_line_clear_range is half-open [start, end). */
        if (mode == 0) {
            esc_line_clear_range(ln, t->cursor.col, cols, t->default_attrs);
        } else if (mode == 1) {
            esc_line_clear_range(ln, 0, t->cursor.col + 1, t->default_attrs);
        } else if (mode == 2) {
            esc_line_clear(ln, t->default_attrs);
        }
        break;
    }
    case 'L': { /* IL */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_buffer_insert_lines(t->buf, t->cursor.row, n, t->default_attrs);
        break;
    }
    case 'M': { /* DL */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_buffer_delete_lines(t->buf, t->cursor.row, n, t->default_attrs);
        break;
    }
    case 'P': { /* DCH */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_buffer_delete_chars(t->buf, t->cursor.row, t->cursor.col, n, t->default_attrs);
        break;
    }
    case 'X': { /* ECH — erase n chars at cursor without moving */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_line *ln = esc_buffer_line(t->buf, t->cursor.row);
        if (ln) {
            int32_t end = t->cursor.col + n; /* half-open */
            if (end > cols)
                end = cols;
            esc_line_clear_range(ln, t->cursor.col, end, t->default_attrs);
        }
        break;
    }
    case '@': { /* ICH */
        int32_t n = esc_parser_param(p, 0, 1);
        esc_buffer_insert_chars(t->buf, t->cursor.row, t->cursor.col, n, t->default_attrs);
        break;
    }
    case 'd': { /* VPA */
        int32_t r = esc_parser_param(p, 0, 1);
        esc_cursor_set(t, r - 1, t->cursor.col);
        break;
    }
    case 'h': /* SM / DECSET */
    case 'l': /* RM / DECRST */ {
        bool set = (final_byte == 'h');
        for (int32_t i = 0; i < p->nparams; ++i) {
            int32_t v = p->params[i];
            if (p->private_csi) {
                switch (v) {
                case 47:
                case 1047:
                case 1049:
                    esc_terminal_alternate(t, set);
                    p->has_cluster = false;
                    break;
                case 1048:
                    if (set) {
                        t->saved_cursor = t->cursor;
                        t->saved_cursor.attrs = p->gr;
                    } else {
                        t->cursor = t->saved_cursor;
                        p->gr = t->saved_cursor.attrs;
                        t->default_attrs = p->gr;
                    }
                    break;
                case 2004:
                    t->bracketed_paste = set;
                    break;
                case 9:
                case 1000:
                case 1002:
                case 1003:
                case 1006:
                case 1015:
                    esc_terminal_set_mouse_mode(t, v, set);
                    break;
                case 7:
                    t->auto_wrap = set;
                    break;
                case 25:
                    t->cursor_visible = set;
                    t->cursor.visible = set;
                    break;
                case 6:
                    t->origin_mode = set;
                    esc_cursor_set(t, set ? esc_buffer_scroll_top(t->buf) : 0, 0);
                    break;
                default:
                    break;
                }
            } else {
                switch (v) {
                case 4:
                    t->insert_mode = set;
                    break;
                default:
                    break;
                }
            }
        }
        break;
    }
    case 'm': /* SGR */
        esc_apply_sgr(p);
        t->default_attrs = p->gr;
        break;
    case 'r': {
        esc_buffer_set_scroll_region(t->buf, esc_parser_param(p, 0, 1) - 1,
                                     esc_parser_param(p, 1, rows) - 1);
        esc_cursor_set(t, t->origin_mode ? esc_buffer_scroll_top(t->buf) : 0, 0);
        break;
    }
    case 's':
        t->saved_cursor = t->cursor;
        break;
    case 'u': /* restore cursor (ANSI.SYS) */
        t->cursor = t->saved_cursor;
        p->gr = t->saved_cursor.attrs;
        t->default_attrs = p->gr;
        break;
    case 'n': { /* DSR */
        if (p->nparams > 0 && p->params[0] == 6) {
            /* CPR — Cursor Position Report */
            char rpt[32];
            const int row = t->cursor.row + 1;
            const int col = t->cursor.col + 1;
            /* First-row CPRs at columns 2..8 collide with modified F3
             * encodings (CSI 1;modifier R). BusyBox read_key can swallow
             * following keystrokes while parsing such prefixes. ECMA-48
             * permits insignificant leading zeroes in numeric parameters.
             * Pad only the ambiguous row parameter; preserve all other
             * reports and never change the actual cursor coordinates. */
            int len = row == 1 && col >= 2 && col <= 8
                          ? snprintf(rpt, sizeof rpt, "\x1b[01;%dR", col)
                          : snprintf(rpt, sizeof rpt, "\x1b[%d;%dR", row, col);
            if (len > 0 && (size_t)len < sizeof rpt) {
                esc_event ev = {
                    .kind = ESC_EV_DATA,
                    .as.data.bytes = (const uint8_t *)rpt,
                    .as.data.len = (size_t)len,
                };
                esc_terminal_emit(t, &ev);
            }
        }
        break;
    }
    default:
        /* Unhandled CSI final byte — drop. */
        break;
    }
}

/* ---- ESC dispatch ------------------------------------------------------ */

static void esc_esc_dispatch(esc_parser *p, uint8_t b) {
    struct esc_terminal *t = p->owner;
    switch (b) {
    case '7': /* DECSC — save cursor */
        t->saved_cursor = t->cursor;
        t->saved_cursor.attrs = p->gr;
        break;
    case '8': /* DECRC — restore cursor */
        t->cursor = t->saved_cursor;
        p->gr = t->saved_cursor.attrs;
        t->default_attrs = p->gr;
        break;
    case 'D': /* IND — index */
        esc_newline(t);
        break;
    case 'E': /* NEL — next line */
        t->cursor.col = 0;
        esc_newline(t);
        break;
    case 'M': /* RI — reverse index */
        if (t->cursor.row == esc_buffer_scroll_top(t->buf))
            esc_buffer_scroll_down(t->buf, 1, t->default_attrs);
        else if (t->cursor.row > 0)
            --t->cursor.row;
        break;
    case 'c': /* RIS */
        esc_terminal_reset(t);
        break;
    default:
        break;
    }
}

/* ---- OSC dispatch ------------------------------------------------------ */

/* Parse a single hex nibble, -1 on failure. */
static int esc_hex_nib(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

/* Parse "#RRGGBB", "#RGB", or xterm "rgb:RR/GG/BB" / "rgb:RRRR/GGGG/BBBB"
 * into a 0xRRGGBBAA uint32, alpha always 0xFF. Returns false on any error.
 * The input buffer need not be NUL-terminated past `len`. */
static bool esc_parse_color(const char *s, size_t len, uint32_t *out) {
    if (!s || len == 0)
        return false;
    if (s[0] == '#') {
        if (len == 7) { /* #RRGGBB */
            int r1 = esc_hex_nib(s[1]), r2 = esc_hex_nib(s[2]);
            int g1 = esc_hex_nib(s[3]), g2 = esc_hex_nib(s[4]);
            int b1 = esc_hex_nib(s[5]), b2 = esc_hex_nib(s[6]);
            if ((r1 | r2 | g1 | g2 | b1 | b2) < 0)
                return false;
            uint32_t r = (uint32_t)((r1 << 4) | r2);
            uint32_t g = (uint32_t)((g1 << 4) | g2);
            uint32_t b = (uint32_t)((b1 << 4) | b2);
            *out = (r << 24) | (g << 16) | (b << 8) | 0xFFu;
            return true;
        }
        if (len == 4) { /* #RGB */
            int r = esc_hex_nib(s[1]), g = esc_hex_nib(s[2]), b = esc_hex_nib(s[3]);
            if ((r | g | b) < 0)
                return false;
            uint32_t rr = (uint32_t)((r << 4) | r);
            uint32_t gg = (uint32_t)((g << 4) | g);
            uint32_t bb = (uint32_t)((b << 4) | b);
            *out = (rr << 24) | (gg << 16) | (bb << 8) | 0xFFu;
            return true;
        }
        return false;
    }
    /* rgb:RR/GG/BB or rgb:RRRR/GGGG/BBBB */
    if (len >= 4 && (s[0] == 'r' || s[0] == 'R') && (s[1] == 'g' || s[1] == 'G') &&
        (s[2] == 'b' || s[2] == 'B') && s[3] == ':') {
        const char *p = s + 4;
        size_t remain = len - 4;
        uint32_t ch[3] = {0, 0, 0};
        for (int k = 0; k < 3; ++k) {
            size_t j = 0;
            uint32_t v = 0;
            while (j < remain && p[j] != '/' && j < 4) {
                int n = esc_hex_nib(p[j]);
                if (n < 0)
                    return false;
                v = (v << 4) | (uint32_t)n;
                j++;
            }
            if (j == 0)
                return false;
            /* Scale down to 8-bit depending on width (xterm style). */
            if (j == 4)
                v >>= 8;
            else if (j == 3)
                v >>= 4;
            else if (j == 1)
                v = v * 0x11;
            /* j == 2: already 8-bit, no scale. */
            ch[k] = v & 0xFFu;
            if (k < 2) {
                if (j >= remain || p[j] != '/')
                    return false;
                p += j + 1;
                remain -= j + 1;
            } else {
                p += j;
                remain -= j;
            }
        }
        *out = (ch[0] << 24) | (ch[1] << 16) | (ch[2] << 8) | 0xFFu;
        return true;
    }
    return false;
}

static void esc_osc_set_color_pair(struct esc_terminal *t, int role, const char *s, size_t len) {
    /* xterm "?" queries return the current color; we don't echo — no-op. */
    if (len > 0 && s[0] == '?')
        return;
    uint32_t v = 0;
    if (esc_parse_color(s, len, &v))
        esc_terminal_set_color(t, role, v);
}

static void esc_osc_dispatch(esc_parser *p) {
    struct esc_terminal *t = p->owner;
    /* Format: <Ps>;<Pt> */
    if (p->osc_len <= 0 || p->osc_len >= ESC_OSC_BUF_MAX)
        return;
    /* Trim trailing ESC if present (we got ST as ESC \). */
    int32_t end = p->osc_len;
    if (end > 0 && (uint8_t)p->osc_buf[end - 1] == 0x1B)
        end--;
    p->osc_buf[end] = '\0';

    /* Parse Ps */
    int32_t ps = 0;
    int32_t i = 0;
    while (i < end && p->osc_buf[i] >= '0' && p->osc_buf[i] <= '9') {
        if (ps > 100000)
            return;
        ps = ps * 10 + (p->osc_buf[i] - '0');
        i++;
    }
    if (i < end && p->osc_buf[i] == ';')
        i++;

    const char *body = p->osc_buf + i;
    size_t body_len = (size_t)(end - i);

    switch (ps) {
    case 0:
    case 1:
    case 2: {
        size_t n = body_len;
        if (n >= sizeof(t->window_title))
            n = sizeof(t->window_title) - 1;
        memcpy(t->window_title, body, n);
        t->window_title[n] = '\0';
        esc_event ev = {
            .kind = ESC_EV_TITLE,
            .as.title.text = t->window_title,
        };
        esc_terminal_emit(t, &ev);
        break;
    }
    case 4: {
        /* OSC 4;<idx>;<spec>[;<idx>;<spec>...]. Walk the pairs. */
        size_t pos = 0;
        while (pos < body_len) {
            int idx = 0;
            size_t ns = pos;
            while (pos < body_len && body[pos] >= '0' && body[pos] <= '9') {
                if (idx > 100000)
                    return;
                idx = idx * 10 + (body[pos] - '0');
                pos++;
            }
            if (ns == pos || pos >= body_len || body[pos] != ';')
                break;
            pos++;
            size_t vs = pos;
            while (pos < body_len && body[pos] != ';')
                pos++;
            size_t vlen = pos - vs;
            /* "?" queries return the current color; we don't echo back. */
            if (vlen > 0 && body[vs] != '?' && idx >= 0 && idx <= 255) {
                uint32_t v = 0;
                if (esc_parse_color(body + vs, vlen, &v))
                    esc_terminal_set_palette_entry(t, idx, v);
            }
            if (pos < body_len && body[pos] == ';')
                pos++;
        }
        break;
    }
    case 8: {
        /* OSC 8 ; params ; URI  — begin hyperlink (empty URI closes it).
         * `params` is semicolon-less (comma-separated key=value pairs); we
         * don't surface those to the host yet, just skip past. */
        size_t pos = 0;
        /* Skip params up to the next ';'. */
        while (pos < body_len && body[pos] != ';')
            pos++;
        if (pos < body_len)
            pos++; /* step over the ';' */
        const char *uri = body + pos;
        size_t ulen = body_len - pos;
        /* Trim trailing whitespace (xterm tolerates \r / spaces). */
        while (ulen > 0 && (uri[ulen - 1] == ' ' || uri[ulen - 1] == '\r' ||
                            uri[ulen - 1] == '\n' || uri[ulen - 1] == '\t'))
            ulen--;
        /* Reject control chars anywhere in the URI — defends against
         * injected ESC inside the hyperlink payload (xterm does the same). */
        bool safe = true;
        for (size_t k = 0; k < ulen; k++) {
            unsigned char ch = (unsigned char)uri[k];
            if (ch < 0x20 || ch == 0x7F) {
                safe = false;
                break;
            }
        }
        if (!safe || ulen == 0) {
            t->current_uri_id = 0; /* close any active link */
        } else {
            t->current_uri_id = esc_terminal_uri_intern(t, uri, ulen);
        }
        break;
    }
    case 10:
        esc_osc_set_color_pair(t, ESC_COLOR_FG, body, body_len);
        p->gr.fg = t->default_attrs.fg;
        break;
    case 11:
        esc_osc_set_color_pair(t, ESC_COLOR_BG, body, body_len);
        p->gr.bg = t->default_attrs.bg;
        break;
    case 12:
        esc_osc_set_color_pair(t, ESC_COLOR_CURSOR, body, body_len);
        break;
    case 104: {
        /* No args resets the entire 256-color palette. Else reset each
         * named index. */
        if (body_len == 0) {
            for (int k = 0; k < 256; ++k)
                esc_terminal_reset_palette_entry(t, k);
        } else {
            size_t pos = 0;
            while (pos < body_len) {
                int idx = 0;
                size_t ns = pos;
                while (pos < body_len && body[pos] >= '0' && body[pos] <= '9') {
                    if (idx > 100000)
                        return;
                    idx = idx * 10 + (body[pos] - '0');
                    pos++;
                }
                if (ns != pos && idx >= 0 && idx <= 255)
                    esc_terminal_reset_palette_entry(t, idx);
                if (pos < body_len && body[pos] == ';')
                    pos++;
                else
                    break;
            }
        }
        break;
    }
    case 110:
        esc_terminal_reset_color(t, ESC_COLOR_FG);
        break;
    case 111:
        esc_terminal_reset_color(t, ESC_COLOR_BG);
        break;
    case 112:
        esc_terminal_reset_color(t, ESC_COLOR_CURSOR);
        break;
    case 52: {
        /* OSC 52 ; Pc ; Pd ST — set clipboard. Pc is a target list
         * (c=CLIPBOARD, p=PRIMARY, s=SELECTION, 0-7=xterm cut-buffers,
         * empty = c+s0). Pd is base64, or "?" for a query. Queries
         * aren't honored: echoing clipboard contents back to the TTY
         * is the attack vector OSC 52 is most known for, and the host
         * can't read the system clipboard in a trusted way anyway. */
        size_t pos = 0;
        size_t targets_s = pos;
        while (pos < body_len && body[pos] != ';')
            pos++;
        size_t targets_e = pos;
        if (pos < body_len)
            pos++; /* skip ';' */
        const char *payload = body + pos;
        size_t plen = body_len - pos;
        /* Query form — drop silently. */
        if (plen == 1 && payload[0] == '?')
            break;
        /* RFC 4648 base64 decode, inline. Reject any byte outside the
         * alphabet so a malformed payload never writes the clipboard. */
        size_t effective = plen;
        while (effective > 0 && payload[effective - 1] == '=')
            effective--;
        /* The enclosing OSC buffer further bounds this decoded payload. */
        if (effective > 1u << 20)
            break;
        size_t out_cap = (effective / 4) * 3 + 3;
        if (out_cap >= ESC_OSC_BUF_MAX)
            break;
        char decoded[ESC_OSC_BUF_MAX];
        size_t out_len = 0;
        uint32_t acc = 0;
        int bits = 0;
        bool bad = false;
        for (size_t k = 0; k < effective; k++) {
            unsigned char c = (unsigned char)payload[k];
            if (c == '\r' || c == '\n' || c == ' ')
                continue;
            int v = -1;
            if (c >= 'A' && c <= 'Z')
                v = c - 'A';
            else if (c >= 'a' && c <= 'z')
                v = 26 + (c - 'a');
            else if (c >= '0' && c <= '9')
                v = 52 + (c - '0');
            else if (c == '+')
                v = 62;
            else if (c == '/')
                v = 63;
            if (v < 0) {
                bad = true;
                break;
            }
            acc = (acc << 6) | (uint32_t)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                decoded[out_len++] = (char)((acc >> bits) & 0xFF);
            }
        }
        if (bad || bits >= 6)
            break;
        decoded[out_len] = '\0';
        /* Build a NUL-terminated targets string on the stack. */
        char targets[16];
        size_t tn = targets_e - targets_s;
        if (tn >= sizeof(targets))
            tn = sizeof(targets) - 1;
        memcpy(targets, body + targets_s, tn);
        targets[tn] = '\0';
        esc_event ev = {
            .kind = ESC_EV_CLIPBOARD,
            .as.clipboard = {.text = decoded, .len = out_len, .targets = targets},
        };
        esc_terminal_emit(t, &ev);

        break;
    }
    default:
        break;
    }
}

/* ---- State machine ----------------------------------------------------- */

static void esc_transition(esc_parser *p, esc_pstate s) { p->state = s; }

static void esc_process_byte(esc_parser *p, uint8_t b) {
    if (b == 0x18 || b == 0x1a) {
        p->state = ESC_PS_GROUND;
        p->has_cluster = false;
        p->utf8_remaining = 0;
        return;
    }
    if (p->state == ESC_PS_GROUND && b < 0x20 && p->utf8_remaining) {
        p->utf8_remaining = 0;
        esc_handle_print_cp(p, 0xfffd);
    }
    if (b == 0x1b && p->state != ESC_PS_OSC_STRING && p->state != ESC_PS_DCS_ENTRY &&
        p->state != ESC_PS_DCS_PASSTHROUGH && p->state != ESC_PS_SOS_PM_APC) {
        p->has_cluster = false;
        esc_parser_clear_pi(p);
        p->state = ESC_PS_ESCAPE;
        return;
    }
    /* GROUND has its own fast path (most bytes are printable) */
    if (p->state == ESC_PS_GROUND) {
        if (b >= 0x20 && b != 0x7F) {
            esc_handle_print(p, b);
            return;
        }
        if (b == 0x1B) {
            esc_parser_clear_pi(p);
            esc_transition(p, ESC_PS_ESCAPE);
            return;
        }
        if (b <= 0x1F) {
            esc_handle_c0(p, b);
            return;
        }
        return; /* DEL */
    }

    switch (p->state) {
    case ESC_PS_ESCAPE:
        if (b == 0x5B) {
            esc_parser_clear_pi(p);
            esc_transition(p, ESC_PS_CSI_ENTRY);
        } else if (b == 0x5D) {
            p->osc_len = 0;
            p->osc_saw_esc = false;
            esc_transition(p, ESC_PS_OSC_STRING);
        } else if (b == 0x50) {
            esc_parser_clear_pi(p);
            esc_transition(p, ESC_PS_DCS_ENTRY);
        } else if (b >= 0x58 && b <= 0x5E) {
            esc_transition(p, ESC_PS_SOS_PM_APC);
        } else if (b >= 0x30 && b <= 0x7E) {
            esc_esc_dispatch(p, b);
            esc_transition(p, ESC_PS_GROUND);
        } else if (b >= 0x20 && b <= 0x2F) {
            esc_parser_add_intermediate(p, (char)b);
            esc_transition(p, ESC_PS_ESCAPE_INTERMEDIATE);
        } else {
            esc_transition(p, ESC_PS_GROUND);
        }
        break;

    case ESC_PS_ESCAPE_INTERMEDIATE:
        if (b >= 0x40 && b <= 0x5F) {
            esc_esc_dispatch(p, b);
            esc_transition(p, ESC_PS_GROUND);
        } else if (b >= 0x30 && b <= 0x3F) {
            esc_parser_add_intermediate(p, (char)b);
        } else {
            esc_transition(p, ESC_PS_GROUND);
        }
        break;

    case ESC_PS_CSI_ENTRY:
        if (b >= 0x40 && b <= 0x7E) {
            esc_csi_dispatch(p, b);
            esc_transition(p, ESC_PS_GROUND);
        } else if (b == 0x3F) {
            p->private_csi = true;
            esc_transition(p, ESC_PS_CSI_PARAM);
        } else if (b >= 0x30 && b <= 0x39) {
            esc_parser_add_param_digit(p, (char)b);
            esc_transition(p, ESC_PS_CSI_PARAM);
        } else if (b == 0x3B) {
            esc_parser_param_sep(p);
            esc_transition(p, ESC_PS_CSI_PARAM);
        } else if (b >= 0x20 && b <= 0x2F) {
            esc_parser_add_intermediate(p, (char)b);
            esc_transition(p, ESC_PS_CSI_INTERMEDIATE);
        } else if (b == 0x3A) {
            esc_transition(p, ESC_PS_CSI_IGNORE);
        } else {
            esc_transition(p, ESC_PS_GROUND);
        }
        break;

    case ESC_PS_CSI_PARAM:
        if (b >= 0x40 && b <= 0x7E) {
            esc_csi_dispatch(p, b);
            esc_transition(p, ESC_PS_GROUND);
        } else if (b >= 0x30 && b <= 0x39) {
            esc_parser_add_param_digit(p, (char)b);
        } else if (b == 0x3B) {
            esc_parser_param_sep(p);
        } else if (b >= 0x20 && b <= 0x2F) {
            esc_parser_add_intermediate(p, (char)b);
            esc_transition(p, ESC_PS_CSI_INTERMEDIATE);
        } else if (b == 0x3A) {
            esc_transition(p, ESC_PS_CSI_IGNORE);
        } else {
            esc_transition(p, ESC_PS_GROUND);
        }
        break;

    case ESC_PS_CSI_INTERMEDIATE:
        if (b >= 0x40 && b <= 0x7E) {
            esc_csi_dispatch(p, b);
            esc_transition(p, ESC_PS_GROUND);
        } else if (b >= 0x20 && b <= 0x2F) {
            esc_parser_add_intermediate(p, (char)b);
        } else {
            esc_transition(p, ESC_PS_GROUND);
        }
        break;

    case ESC_PS_CSI_IGNORE:
        if (b >= 0x40 && b <= 0x7E)
            esc_transition(p, ESC_PS_GROUND);
        break;

    case ESC_PS_OSC_STRING:
        if (b == 0x07) { /* BEL terminator */
            esc_osc_dispatch(p);
            esc_transition(p, ESC_PS_GROUND);
        } else if (p->osc_saw_esc) {
            if (b == 0x5C) { /* ST = ESC \\ */
                esc_osc_dispatch(p);
            } /* else: malformed */
            esc_transition(p, ESC_PS_GROUND);
        } else if (b == 0x1B) {
            p->osc_saw_esc = true;
        } else if (p->osc_len < ESC_OSC_BUF_MAX - 1) {
            p->osc_buf[p->osc_len++] = (char)b;
        }
        break;

    case ESC_PS_DCS_ENTRY:
    case ESC_PS_DCS_PARAM:
    case ESC_PS_DCS_INTERMEDIATE:
    case ESC_PS_DCS_IGNORE:
    case ESC_PS_DCS_PASSTHROUGH:
    case ESC_PS_SOS_PM_APC:
        /* We don't act on DCS/SOS/PM/APC sequences yet — just consume
         * until ESC (which abandons), letting the ground-state ESC handler
         * pick up the next sequence. */
        if (b == 0x1B) {
            esc_parser_clear_pi(p);
            esc_transition(p, ESC_PS_ESCAPE);
        }
        break;

    case ESC_PS_GROUND:
        /* unreachable — handled at top */
        break;
    }
}

/* ---- Public API -------------------------------------------------------- */

esc_parser *esc_parser_create(struct esc_terminal *owner) {
    esc_parser *p = esc_memory_alloc(owner->memory, sizeof *p);
    if (!p)
        return NULL;
    p->owner = owner;
    p->state = ESC_PS_GROUND;
    p->gr = (esc_cell_attrs){
        .fg = owner ? owner->opts.color_fg : 0xFFFFFFFFu,
        .bg = owner ? owner->opts.color_bg : 0x000000FFu,
        .flags = 0,
        .underline_style = 0,
        ._pad = 0,
    };
    return p;
}

void esc_parser_destroy(esc_parser *p) {
    if (p)
        esc_memory_free(p->owner->memory, p);
}

void esc_parser_reset(esc_parser *p) {
    if (!p)
        return;
    p->state = ESC_PS_GROUND;
    esc_parser_clear_pi(p);
    p->osc_len = 0;
    p->osc_saw_esc = false;
    p->utf8_cp = 0;
    p->utf8_remaining = 0;
    p->has_cluster = false;
    p->grapheme_state = 0;
    p->gr = (esc_cell_attrs){
        .fg = p->owner ? p->owner->opts.color_fg : 0xFFFFFFFFu,
        .bg = p->owner ? p->owner->opts.color_bg : 0x000000FFu,
        .flags = 0,
        .underline_style = 0,
        ._pad = 0,
    };
}

void esc_parser_feed(esc_parser *p, const uint8_t *data, size_t len) {
    if (!p || !data)
        return;
    for (size_t i = 0; i < len;) {
        esc_terminal *t = p->owner;
        if (p->state == ESC_PS_GROUND && !p->utf8_remaining && !t->wrap_pending &&
            !t->insert_mode && (!p->has_cluster || (p->last_cp >= 0x20 && p->last_cp < 0x7f))) {
            esc_line *line = esc_buffer_line(t->buf, t->cursor.row);
            int32_t available = line->cols - t->cursor.col;
            size_t n = 0;
            while (n < (size_t)available && i + n < len && data[i + n] >= 0x20 &&
                   data[i + n] < 0x7f && line->cells[t->cursor.col + (int32_t)n].width == 1) {
                esc_cell *cell = &line->cells[t->cursor.col + (int32_t)n];
                cell->uri_id = t->current_uri_id;
                cell->codepoint = data[i + n];
                cell->grapheme_len = 1;
                cell->attrs = p->gr;
                ++n;
            }
            if (n) {
                line->dirty = true;
                p->has_cluster = true;
                p->grapheme_state = 0;
                p->last_cp = data[i + n - 1];
                p->cluster_row = t->cursor.row;
                p->cluster_col = t->cursor.col + (int32_t)n - 1;
                if (n == (size_t)available) {
                    t->cursor.col = line->cols - 1;
                    t->wrap_pending = t->auto_wrap;
                } else
                    t->cursor.col += (int32_t)n;
                i += n;
                continue;
            }
        }
        esc_process_byte(p, data[i++]);
    }
}

void esc_parser_cursor_changed(esc_parser *p) {
    if (p) {
        p->has_cluster = false;
        p->grapheme_state = 0;
    }
}

void esc_parser_set_default_color(esc_parser *p, int role, uint32_t rgba) {
    if (!p)
        return;
    if (role == ESC_COLOR_FG)
        p->gr.fg = rgba;
    if (role == ESC_COLOR_BG)
        p->gr.bg = rgba;
}
