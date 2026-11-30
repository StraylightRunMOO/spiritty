/*
 * selection.c — selection manager (C11 port).
 *
 * Tracks one rectangular/linear/word/line selection over the active screen
 * buffer. Word/line boundary expansion ports the legacy behaviour from
 * `src/selection_manager.cpp`. Clipboard I/O is intentionally deferred to
 * the host (browser DOM clipboard, ImGui demo, Embind layer).
 */
#define ESC_BUILDING 1

#include "internal.h"

#include <stdlib.h>
#include <string.h>

struct esc_selmgr {
    struct esc_terminal *owner;
    esc_selection sel;
};

/* ---- Helpers ----------------------------------------------------------- */

/* Order endpoints so start <= end in row-major order. */
static esc_selection esc_sel_normalized(const esc_selection *s) {
    esc_selection n = *s;
    bool swap = (n.start_row > n.end_row) || (n.start_row == n.end_row && n.start_col > n.end_col);
    if (swap) {
        int32_t tr = n.start_row, tc = n.start_col;
        n.start_row = n.end_row;
        n.start_col = n.end_col;
        n.end_row = tr;
        n.end_col = tc;
    }
    return n;
}

static void esc_word_boundaries(struct esc_terminal *t, int32_t row, int32_t col,
                                int32_t *out_start, int32_t *out_end) {
    const esc_line *ln = esc_buffer_view_line(t->buf, row);
    int32_t cols = esc_buffer_cols(t->buf);
    if (!ln || cols == 0 || col < 0 || col >= cols) {
        *out_start = col;
        *out_end = col;
        return;
    }
    /* Walk forward past non-word chars to find a word. */
    int32_t c = col;
    while (c < cols && !esc_codepoint_is_word(ln->cells[c].codepoint))
        c++;
    if (c >= cols) {
        *out_start = col;
        *out_end = col;
        return;
    }

    int32_t start = c, end = c;
    while (start > 0 && esc_codepoint_is_word(ln->cells[start - 1].codepoint))
        start--;
    while (end + 1 < cols && esc_codepoint_is_word(ln->cells[end + 1].codepoint))
        end++;
    *out_start = start;
    *out_end = end;
}

static void esc_apply_mode(struct esc_terminal *t, esc_selection *s) {
    if (s->mode == ESC_SEL_LINE) {
        int32_t cols = esc_buffer_cols(t->buf);
        s->start_col = 0;
        s->end_col = cols > 0 ? cols - 1 : 0;
    } else if (s->mode == ESC_SEL_WORD) {
        int32_t a, b;
        esc_word_boundaries(t, s->start_row, s->start_col, &a, &b);
        s->start_col = a;
        int32_t c, d;
        esc_word_boundaries(t, s->end_row, s->end_col, &c, &d);
        s->end_col = d;
    }
}

/* ---- Public API -------------------------------------------------------- */

esc_selmgr *esc_selmgr_create(struct esc_terminal *owner) {
    esc_selmgr *sm = (esc_selmgr *)calloc(1, sizeof *sm);
    if (!sm)
        return NULL;
    sm->owner = owner;
    return sm;
}

void esc_selmgr_destroy(esc_selmgr *sm) { free(sm); }

void esc_selmgr_begin(esc_selmgr *sm, int32_t row, int32_t col, esc_sel_mode mode) {
    if (!sm)
        return;
    row = esc_clamp_i32(row, 0, esc_buffer_rows(sm->owner->buf) - 1);
    col = esc_clamp_i32(col, 0, esc_buffer_cols(sm->owner->buf) - 1);
    sm->sel.active = mode != ESC_SEL_NONE;
    sm->sel.mode = mode;
    sm->sel.start_row = row;
    sm->sel.start_col = col;
    sm->sel.end_row = row;
    sm->sel.end_col = col;
    esc_apply_mode(sm->owner, &sm->sel);
}

void esc_selmgr_extend(esc_selmgr *sm, int32_t row, int32_t col) {
    if (!sm || !sm->sel.active)
        return;
    row = esc_clamp_i32(row, 0, esc_buffer_rows(sm->owner->buf) - 1);
    col = esc_clamp_i32(col, 0, esc_buffer_cols(sm->owner->buf) - 1);
    sm->sel.end_row = row;
    sm->sel.end_col = col;
    esc_apply_mode(sm->owner, &sm->sel);
}

void esc_selmgr_clear(esc_selmgr *sm) {
    if (!sm)
        return;
    memset(&sm->sel, 0, sizeof sm->sel);
}

bool esc_selmgr_active(const esc_selmgr *sm) { return sm && sm->sel.active; }

const esc_selection *esc_selmgr_selection(const esc_selmgr *sm) { return sm ? &sm->sel : NULL; }

/* ---- Text extraction --------------------------------------------------- */

char *esc_selmgr_text(const esc_selmgr *sm) {
    if (!sm || !sm->sel.active || !sm->owner || !sm->owner->buf) {
        char *empty = (char *)malloc(1);
        if (empty)
            empty[0] = '\0';
        return empty;
    }

    esc_selection n = esc_sel_normalized(&sm->sel);
    int32_t cols = esc_buffer_cols(sm->owner->buf);

    /* Concatenate per-line ranges with newlines between rows. */
    size_t cap = 256, len = 0;
    char *out = (char *)malloc(cap);
    if (!out)
        return NULL;
    out[0] = '\0';

    for (int32_t r = n.start_row; r <= n.end_row; ++r) {
        const esc_line *ln = esc_buffer_view_line(sm->owner->buf, r);
        if (!ln)
            continue;
        int32_t s = (r == n.start_row) ? n.start_col : 0;
        int32_t e = (r == n.end_row) ? n.end_col : cols - 1;
        /* esc_line_text_range is half-open [start, end); selection endpoints
         * are inclusive — bump end by one. */
        int32_t end = e + 1;
        if (r < n.end_row && ln->wrapped && ln->wrap_cols > 0 && end > ln->wrap_cols)
            end = ln->wrap_cols;
        char *part = esc_line_text_range(ln, s, end);
        if (!part)
            continue;
        size_t plen = strlen(part);
        size_t need = len + plen + 2;
        if (need > cap) {
            while (cap < need)
                cap *= 2;
            char *tmp = (char *)realloc(out, cap);
            if (!tmp) {
                free(part);
                free(out);
                return NULL;
            }
            out = tmp;
        }
        memcpy(out + len, part, plen);
        len += plen;
        if (r < n.end_row && !ln->wrapped)
            out[len++] = '\n';
        out[len] = '\0';
        free(part);
    }
    return out;
}
