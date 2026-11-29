/*
 * buffer.c — active screen + scrollback.
 *
 * Active screen: 2-D grid of `esc_cell`. Each row's cell array is allocated
 * with 64-byte alignment so SIMD scans (e.g. parser fast paths in Phase 6)
 * can use aligned loads.
 *
 * Scrollback: ring of `esc_line` structs (NOT a rope yet; rope integration
 * is intentionally deferred to Phase 6 — Halyard is byte-oriented and the
 * byte->cell encoding belongs in a separate layer to avoid losing per-cell
 * SGR attributes).
 */
#define ESC_BUILDING 1
/* posix_memalign() and aligned_alloc() require feature-test macros on glibc. */
#ifndef _POSIX_C_SOURCE
#  define _POSIX_C_SOURCE 200112L
#endif

#include "internal.h"

#include <stdalign.h>
#include <stdlib.h>
#include <string.h>

/* ===========================================================================
 *  UTF-8 encoding helper
 * ========================================================================= */

static size_t esc_utf8_encode(uint32_t cp, char out[4]) {
    if (cp < 0x80u) {
        out[0] = (char)cp;
        return 1;
    } else if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    } else if (cp < 0x10000u) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    } else if (cp < 0x110000u) {
        out[0] = (char)(0xF0u | (cp >> 18));
        out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        return 4;
    }
    out[0] = '?';
    return 1;
}

bool esc_codepoint_is_word(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return true;
    if (cp >= 'A' && cp <= 'Z') return true;
    if (cp >= '0' && cp <= '9') return true;
    if (cp == '_') return true;
    /* Common non-ASCII letters (Latin extended). Good enough for a v1; we
     * can swap in proper Unicode word-char tables when needed. */
    if (cp >= 0xC0 && cp != 0xD7 && cp != 0xF7) return true;
    return false;
}

/* ===========================================================================
 *  64-byte aligned cell-row allocation
 * ========================================================================= */

#define ESC_LINE_ALIGN 64

static esc_cell* esc_alloc_cells(int32_t cols) {
    if (cols <= 0) return NULL;

    size_t bytes = (size_t)cols * sizeof(esc_cell);
    /* Round up to alignment. */
    size_t rounded = (bytes + (ESC_LINE_ALIGN - 1)) & ~(size_t)(ESC_LINE_ALIGN - 1);
    void* p = NULL;
#if defined(_MSC_VER)
    p = _aligned_malloc(rounded, ESC_LINE_ALIGN);
#else
    if (posix_memalign(&p, ESC_LINE_ALIGN, rounded) != 0) p = NULL;
#endif
    if (!p) return NULL;
    memset(p, 0, rounded);
    return (esc_cell*)p;
}

static void esc_free_cells(esc_cell* cells) {
    if (!cells) return;

#if defined(_MSC_VER)
    _aligned_free(cells);
#else
    free(cells);
#endif
}

/* ===========================================================================
 *  Line
 * ========================================================================= */

void esc_line_init(esc_line* ln, int32_t cols) {
    ln->cells = esc_alloc_cells(cols);
    ln->cols  = ln->cells ? cols : 0;
    ln->dirty = true;
    /* default cell: blank, width=1 */
    for (int32_t i = 0; i < ln->cols; ++i) {
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width     = 1;
    }
}

void esc_line_free(esc_line* ln) {
    if (!ln) return;
    esc_free_cells(ln->cells);
    ln->cells = NULL;
    ln->cols  = 0;
}

void esc_line_resize(esc_line* ln, int32_t cols, esc_cell_attrs def) {
    if (cols == ln->cols) return;
    esc_cell* nc = esc_alloc_cells(cols);
    if (!nc) return;
    int32_t copy = cols < ln->cols ? cols : ln->cols;
    for (int32_t i = 0; i < copy; ++i) nc[i] = ln->cells[i];
    for (int32_t i = copy; i < cols; ++i) {
        nc[i].codepoint = ' ';
        nc[i].width     = 1;
        nc[i].attrs     = def;
    }
    esc_free_cells(ln->cells);
    ln->cells = nc;
    ln->cols  = cols;
    ln->dirty = true;
}

void esc_line_clear(esc_line* ln, esc_cell_attrs def) {
    for (int32_t i = 0; i < ln->cols; ++i) {
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width     = 1;
        ln->cells[i]._pad[0] = ln->cells[i]._pad[1] = ln->cells[i]._pad[2] = 0;
        ln->cells[i].attrs     = def;
    }
    ln->dirty = true;
}

void esc_line_clear_range(esc_line* ln, int32_t start, int32_t end,
                         esc_cell_attrs def) {
    if (start < 0)        start = 0;
    if (end   > ln->cols) end   = ln->cols;
    for (int32_t i = start; i < end; ++i) {
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width     = 1;
        ln->cells[i].attrs     = def;
    }
    ln->dirty = true;
}

char* esc_line_text(const esc_line* ln) {
    return esc_line_text_range(ln, 0, ln->cols);
}

char* esc_line_text_range(const esc_line* ln, int32_t start, int32_t end) {
    if (start < 0)        start = 0;
    if (end   > ln->cols) end   = ln->cols;
    /* Worst-case 4 UTF-8 bytes per cell + NUL. */
    size_t cap = (size_t)(end - start) * 4 + 1;
    if (cap < 1) cap = 1;
    char* out = (char*)malloc(cap);
    if (!out) return NULL;
    size_t off = 0;
    for (int32_t i = start; i < end; ++i) {
        uint32_t cp = ln->cells[i].codepoint;
        if (cp == 0) cp = ' ';
        char b[4];
        size_t n = esc_utf8_encode(cp, b);
        memcpy(out + off, b, n);
        off += n;
    }
    out[off] = '\0';
    return out;
}

/* ===========================================================================
 *  Scrollback ring
 * ========================================================================= */

typedef struct {
    esc_line* lines;     /* ring of `cap` slots */
    size_t   cap;
    size_t   head;      /* index of oldest valid slot */
    size_t   size;      /* number of valid lines */
} esc_scrollback;

static void sb_init(esc_scrollback* s, size_t cap) {
    s->cap   = cap;
    s->head  = 0;
    s->size  = 0;
    s->lines = cap ? (esc_line*)calloc(cap, sizeof(esc_line)) : NULL;
}

static void sb_free(esc_scrollback* s) {
    if (!s->lines) return;
    for (size_t i = 0; i < s->size; ++i) {
        size_t idx = (s->head + i) % s->cap;
        esc_line_free(&s->lines[idx]);
    }
    free(s->lines);
    s->lines = NULL;
    s->cap = s->head = s->size = 0;
}

static void sb_push(esc_scrollback* s, esc_line line) {
    if (s->cap == 0) {
        esc_line_free(&line);
        return;
    }
    if (s->size == s->cap) {
        /* Drop oldest. */
        esc_line_free(&s->lines[s->head]);
        s->lines[s->head] = line;
        s->head = (s->head + 1) % s->cap;
    } else {
        size_t idx = (s->head + s->size) % s->cap;
        s->lines[idx] = line;
        s->size++;
    }
}

static const esc_line* sb_at(const esc_scrollback* s, size_t i) {
    if (i >= s->size) return NULL;
    return &s->lines[(s->head + i) % s->cap];
}

/* ===========================================================================
 *  Buffer
 * ========================================================================= */

struct esc_buffer {
    int32_t       rows, cols;
    esc_line*      visible;        /* rows-long array of lines */
    esc_scrollback sb;
};

esc_buffer* esc_buffer_create(int32_t rows, int32_t cols, int32_t sb_max) {
    if (rows <= 0 || cols <= 0) return NULL;
    esc_buffer* b = (esc_buffer*)calloc(1, sizeof *b);
    if (!b) return NULL;
    b->rows = rows;
    b->cols = cols;
    b->visible = (esc_line*)calloc((size_t)rows, sizeof(esc_line));
    if (!b->visible) { free(b); return NULL; }

    for (int32_t i = 0; i < rows; ++i) {
        esc_line_init(&b->visible[i], cols);
    }

    sb_init(&b->sb, (size_t)(sb_max < 0 ? 0 : sb_max));
    return b;
}

void esc_buffer_destroy(esc_buffer* b) {
    if (!b) return;
    if (b->visible) {
        for (int32_t i = 0; i < b->rows; ++i) esc_line_free(&b->visible[i]);
        free(b->visible);
    }
    sb_free(&b->sb);
    free(b);
}

int32_t esc_buffer_rows(const esc_buffer* b) { return b ? b->rows : 0; }
int32_t esc_buffer_cols(const esc_buffer* b) { return b ? b->cols : 0; }

esc_line* esc_buffer_line(esc_buffer* b, int32_t row) {
    if (!b || row < 0 || row >= b->rows) return NULL;
    return &b->visible[row];
}
const esc_line* esc_buffer_line_const(const esc_buffer* b, int32_t row) {
    if (!b || row < 0 || row >= b->rows) return NULL;
    return &b->visible[row];
}
esc_cell* esc_buffer_cell(esc_buffer* b, int32_t row, int32_t col) {
    esc_line* ln = esc_buffer_line(b, row);
    if (!ln || col < 0 || col >= ln->cols) return NULL;
    return &ln->cells[col];
}
const esc_cell* esc_buffer_cell_const(const esc_buffer* b, int32_t row, int32_t col) {
    const esc_line* ln = esc_buffer_line_const(b, row);
    if (!ln || col < 0 || col >= ln->cols) return NULL;
    return &ln->cells[col];
}

void esc_buffer_resize(esc_buffer* b, int32_t rows, int32_t cols, esc_cell_attrs def) {
    if (!b || rows <= 0 || cols <= 0) return;


    /* Column changes invalidate every pooled row — drain before resizing. */
    if (cols != b->cols) {
        for (int32_t i = 0; i < b->rows; ++i) {
            esc_line_resize(&b->visible[i], cols, def);
        }
        b->cols = cols;
    }


    if (rows == b->rows) return;

    if (rows < b->rows) {
        /* Lose lines off the bottom (don't push to scrollback — these are
         * in-progress prompt rows; matches xterm behaviour). */
        for (int32_t i = rows; i < b->rows; ++i) esc_line_free(&b->visible[i]);
        esc_line* nv = (esc_line*)realloc(b->visible, (size_t)rows * sizeof(esc_line));
        if (nv) b->visible = nv;
    } else {
        esc_line* nv = (esc_line*)realloc(b->visible, (size_t)rows * sizeof(esc_line));
        if (!nv) return;
        b->visible = nv;
        for (int32_t i = b->rows; i < rows; ++i) {
            esc_line_init(&b->visible[i], cols);
        }
    }
    b->rows = rows;
}

void esc_buffer_clear(esc_buffer* b, esc_cell_attrs def) {
    if (!b) return;
    for (int32_t i = 0; i < b->rows; ++i) esc_line_clear(&b->visible[i], def);
}

void esc_buffer_clear_line(esc_buffer* b, int32_t row, esc_cell_attrs def) {
    esc_line* ln = esc_buffer_line(b, row);
    if (ln) esc_line_clear(ln, def);
}

void esc_buffer_clear_range(esc_buffer* b,
                           int32_t r0, int32_t c0,
                           int32_t r1, int32_t c1,
                           esc_cell_attrs def) {
    if (!b) return;
    if (r0 > r1 || (r0 == r1 && c0 > c1)) {
        int32_t tr = r0; r0 = r1; r1 = tr;
        int32_t tc = c0; c0 = c1; c1 = tc;
    }
    for (int32_t r = r0; r <= r1 && r < b->rows; ++r) {
        esc_line* ln = &b->visible[r];
        int32_t s = (r == r0) ? c0 : 0;
        int32_t e = (r == r1) ? c1 + 1 : ln->cols;
        esc_line_clear_range(ln, s, e, def);
    }
}

void esc_buffer_scroll_up(esc_buffer* b, int32_t count, esc_cell_attrs def) {
    if (!b || count <= 0) return;
    if (count > b->rows) count = b->rows;
    for (int32_t i = 0; i < count; ++i) {
        /* Push topmost line to scrollback (transfer ownership). */
        esc_line out = b->visible[0];
        sb_push(&b->sb, out);
        /* Shift remaining rows up. */
        for (int32_t r = 1; r < b->rows; ++r) {
            b->visible[r - 1] = b->visible[r];
        }
        /* New blank at the bottom. */
        esc_line nl;
        esc_line_init(&nl, b->cols);
        for (int32_t c = 0; c < b->cols; ++c) nl.cells[c].attrs = def;
        b->visible[b->rows - 1] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_scroll_down(esc_buffer* b, int32_t count, esc_cell_attrs def) {
    if (!b || count <= 0) return;
    if (count > b->rows) count = b->rows;
    for (int32_t i = 0; i < count; ++i) {
        esc_line_free(&b->visible[b->rows - 1]);
        for (int32_t r = b->rows - 1; r > 0; --r) {
            b->visible[r] = b->visible[r - 1];
        }
        esc_line nl;
        esc_line_init(&nl, b->cols);
        for (int32_t c = 0; c < b->cols; ++c) nl.cells[c].attrs = def;
        b->visible[0] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_insert_lines(esc_buffer* b, int32_t row, int32_t count,
                            esc_cell_attrs def) {
    if (!b || row < 0 || row >= b->rows || count <= 0) return;
    if (count > b->rows - row) count = b->rows - row;
    for (int32_t i = 0; i < count; ++i) {
        esc_line_free(&b->visible[b->rows - 1]);
        for (int32_t r = b->rows - 1; r > row; --r) {
            b->visible[r] = b->visible[r - 1];
        }
        esc_line nl;
        esc_line_init(&nl, b->cols);
        for (int32_t c = 0; c < b->cols; ++c) nl.cells[c].attrs = def;
        b->visible[row] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_delete_lines(esc_buffer* b, int32_t row, int32_t count,
                            esc_cell_attrs def) {
    if (!b || row < 0 || row >= b->rows || count <= 0) return;
    if (count > b->rows - row) count = b->rows - row;
    for (int32_t i = 0; i < count; ++i) {
        esc_line_free(&b->visible[row]);
        for (int32_t r = row; r < b->rows - 1; ++r) {
            b->visible[r] = b->visible[r + 1];
        }
        esc_line nl;
        esc_line_init(&nl, b->cols);
        for (int32_t c = 0; c < b->cols; ++c) nl.cells[c].attrs = def;
        b->visible[b->rows - 1] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_insert_chars(esc_buffer* b, int32_t row, int32_t col,
                            int32_t count, esc_cell_attrs def) {
    esc_line* ln = esc_buffer_line(b, row);
    if (!ln || col < 0 || col >= ln->cols || count <= 0) return;
    if (count > ln->cols - col) count = ln->cols - col;
    /* Shift right. */
    for (int32_t i = ln->cols - 1; i >= col + count; --i) {
        ln->cells[i] = ln->cells[i - count];
    }
    /* Blank inserted region. */
    for (int32_t i = col; i < col + count; ++i) {
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width     = 1;
        ln->cells[i].attrs     = def;
    }
    ln->dirty = true;
}

void esc_buffer_delete_chars(esc_buffer* b, int32_t row, int32_t col,
                            int32_t count, esc_cell_attrs def) {
    esc_line* ln = esc_buffer_line(b, row);
    if (!ln || col < 0 || col >= ln->cols || count <= 0) return;
    if (count > ln->cols - col) count = ln->cols - col;
    /* Shift left. */
    for (int32_t i = col; i < ln->cols - count; ++i) {
        ln->cells[i] = ln->cells[i + count];
    }
    /* Blank trailing region. */
    for (int32_t i = ln->cols - count; i < ln->cols; ++i) {
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width     = 1;
        ln->cells[i].attrs     = def;
    }
    ln->dirty = true;
}

void esc_buffer_write_cp(esc_buffer* b, int32_t row, int32_t col,
                        uint32_t cp, esc_cell_attrs attrs) {
    esc_cell* c = esc_buffer_cell(b, row, col);
    if (!c) return;
    c->codepoint = cp;
    c->width     = 1;
    c->attrs     = attrs;
    if (row >= 0 && row < b->rows) b->visible[row].dirty = true;
}

size_t esc_buffer_scrollback_size(const esc_buffer* b) {
    return b ? b->sb.size : 0;
}
size_t esc_buffer_scrollback_max(const esc_buffer* b) {
    return b ? b->sb.cap : 0;
}
const esc_line* esc_buffer_scrollback_at(const esc_buffer* b, size_t idx) {
    if (!b) return NULL;
    return sb_at(&b->sb, idx);
}

void esc_buffer_mark_all_dirty(esc_buffer* b) {
    if (!b) return;
    for (int32_t i = 0; i < b->rows; ++i) b->visible[i].dirty = true;
}
void esc_buffer_clear_dirty(esc_buffer* b) {
    if (!b) return;
    for (int32_t i = 0; i < b->rows; ++i) b->visible[i].dirty = false;
}

char* esc_buffer_text(const esc_buffer* b) {
    if (!b) {
        char* z = (char*)malloc(1);
        if (z) z[0] = '\0';
        return z;
    }
    /* Worst case: rows * (cols * 4 + 1 newline) + NUL */
    size_t cap = (size_t)b->rows * ((size_t)b->cols * 4 + 1) + 1;
    char* out = (char*)malloc(cap);
    if (!out) return NULL;
    size_t off = 0;
    for (int32_t r = 0; r < b->rows; ++r) {
        const esc_line* ln = &b->visible[r];
        for (int32_t i = 0; i < ln->cols; ++i) {
            uint32_t cp = ln->cells[i].codepoint;
            if (cp == 0) cp = ' ';
            char tmp[4];
            size_t n = esc_utf8_encode(cp, tmp);
            memcpy(out + off, tmp, n);
            off += n;
        }
        if (r < b->rows - 1) out[off++] = '\n';
    }
    out[off] = '\0';
    return out;
}
