/*
 * buffer.c — active screen + scrollback.
 *
 * Active screen: 2-D grid of `esc_cell`. Each row's cell array is allocated
 * with 64-byte alignment so SIMD scans (e.g. parser fast paths in Phase 6)
 * can use aligned loads.
 *
 * Scrollback: bounded ring of Halyard immutable binary cell records, preserving
 * attributes, grapheme scalars and soft-wrap metadata in owned Memento arenas.
 */
#define ESC_BUILDING 1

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
    if (cp >= 'a' && cp <= 'z')
        return true;
    if (cp >= 'A' && cp <= 'Z')
        return true;
    if (cp >= '0' && cp <= '9')
        return true;
    if (cp == '_')
        return true;
    /* Common non-ASCII letters (Latin extended). Good enough for a v1; we
     * can swap in proper Unicode word-char tables when needed. */
    if (cp >= 0xC0 && cp != 0xD7 && cp != 0xF7)
        return true;
    return false;
}

/* ===========================================================================
 *  64-byte aligned cell-row allocation
 * ========================================================================= */

#define ESC_LINE_ALIGN 64

static esc_cell *esc_alloc_cells(esc_memory *memory, int32_t cols) {
    if (cols <= 0 || (size_t)cols > SIZE_MAX / sizeof(esc_cell))
        return NULL;
    return esc_memory_alloc(memory, (size_t)cols * sizeof(esc_cell));
}

/* ===========================================================================
 *  Line
 * ========================================================================= */

static bool esc_line_init_owned(esc_line *ln, int32_t cols, esc_memory *memory) {
    memset(ln, 0, sizeof *ln);
    ln->memory = memory;
    ln->cells = esc_alloc_cells(memory, cols);
    ln->cols = ln->cells ? cols : 0;
    ln->dirty = true;
    for (int32_t i = 0; i < ln->cols; ++i) {
        ln->cells[i].uri_id = 0;
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width = 1;
    }
    return ln->cells != NULL;
}
void esc_line_init(esc_line *ln, int32_t cols) {
    esc_memory *memory = esc_memory_create();
    esc_line_init_owned(ln, cols, memory);
    ln->owns_memory = true;
}
void esc_line_free(esc_line *ln) {
    if (!ln)
        return;
    esc_memory_free(ln->memory, ln->cells);
    if (ln->owns_memory)
        esc_memory_destroy(ln->memory);
    memset(ln, 0, sizeof *ln);
}

void esc_line_resize(esc_line *ln, int32_t cols, esc_cell_attrs def) {
    if (cols == ln->cols)
        return;
    esc_cell *nc = esc_alloc_cells(ln->memory, cols);
    if (!nc)
        return;
    int32_t copy = cols < ln->cols ? cols : ln->cols;
    for (int32_t i = 0; i < copy; ++i)
        nc[i] = ln->cells[i];
    for (int32_t i = copy; i < cols; ++i) {
        nc[i].codepoint = ' ';
        nc[i].width = 1;
        nc[i].attrs = def;
    }
    esc_memory_free(ln->memory, ln->cells);
    ln->cells = nc;
    ln->cols = cols;
    ln->dirty = true;
}

void esc_line_clear(esc_line *ln, esc_cell_attrs def) {
    for (int32_t i = 0; i < ln->cols; ++i) {
        ln->cells[i].uri_id = 0;
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width = 1;
        ln->cells[i].grapheme_len = 0;
        memset(ln->cells[i].combining, 0, sizeof ln->cells[i].combining);
        ln->cells[i].attrs = def;
    }
    ln->wrapped = false;
    ln->wrap_cols = 0;
    ln->dirty = true;
}

void esc_line_clear_range(esc_line *ln, int32_t start, int32_t end, esc_cell_attrs def) {
    if (start < 0)
        start = 0;
    if (end > ln->cols)
        end = ln->cols;
    if (start < ln->cols && start >= 0 && !ln->cells[start].width && start > 0)
        --start;
    if (end > 0 && end <= ln->cols && ln->cells[end - 1].width == 2 && end < ln->cols)
        ++end;
    for (int32_t i = start; i < end; ++i) {
        memset(&ln->cells[i], 0, sizeof ln->cells[i]);
        ln->cells[i].uri_id = 0;
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width = 1;
        ln->cells[i].attrs = def;
    }
    ln->dirty = true;
}

char *esc_line_text(const esc_line *ln) { return esc_line_text_range(ln, 0, ln->cols); }

char *esc_line_text_range(const esc_line *ln, int32_t start, int32_t end) {
    if (start < 0)
        start = 0;
    if (end > ln->cols)
        end = ln->cols;
    if (!ln || !ln->cells)
        return NULL;
    if (start > ln->cols)
        start = ln->cols;
    if (end < start)
        end = start;
    if (start < ln->cols && ln->cells[start].width == 0 && start > 0)
        --start;
    /* Include all logical scalars and omit wide continuation cells. */
    size_t cap = (size_t)(end - start) * 64 + 1;
    if (cap < 1)
        cap = 1;
    char *out = (char *)malloc(cap);
    if (!out)
        return NULL;
    size_t off = 0;
    for (int32_t i = start; i < end; ++i) {
        if (!ln->cells[i].width)
            continue;
        uint32_t cp = ln->cells[i].codepoint;
        if (cp == 0)
            cp = ' ';
        char b[4];
        size_t n = esc_utf8_encode(cp, b);
        memcpy(out + off, b, n);
        off += n;
        for (unsigned j = 1; j < ln->cells[i].grapheme_len; ++j) {
            n = esc_utf8_encode(ln->cells[i].combining[j - 1], b);
            memcpy(out + off, b, n);
            off += n;
        }
    }
    out[off] = '\0';
    return out;
}

/* ===========================================================================
 *  Scrollback ring
 * ========================================================================= */

typedef struct {
    esc_history_record **records;
    esc_memory *memory;
    size_t cap, head, size;
    esc_line view;
} esc_scrollback;
static bool sb_init(esc_scrollback *s, size_t cap, esc_memory *memory) {
    s->memory = memory;
    /* The ring holds pointers, not the history records themselves. */
    const size_t slot_size = sizeof *s->records; /* NOLINT(bugprone-sizeof-expression) */
    if (cap > SIZE_MAX / slot_size)
        return false;
    s->records = cap ? (esc_history_record **)esc_memory_alloc(memory, cap * slot_size) : NULL;
    s->cap = s->records ? cap : 0;
    return !cap || s->records;
}
static void sb_free(esc_scrollback *s) {
    for (size_t i = 0; s->records && i < s->size; ++i)
        esc_history_record_destroy(s->memory, s->records[(s->head + i) % s->cap]);
    esc_memory_free(s->memory, (void *)s->records);
    esc_line_free(&s->view);
    memset(s, 0, sizeof *s);
}
static void sb_push(esc_scrollback *s, const esc_line *line) {
    if (!s->cap)
        return;
    if (s->size == s->cap) {
        esc_history_record *oldest = s->records[s->head];
        if (esc_history_record_cols(oldest) >= line->cols &&
            esc_history_record_update(oldest, line)) {
            s->head = (s->head + 1) % s->cap;
            return;
        }
    }
    esc_history_record *h = esc_history_record_create(s->memory, line);
    if (!h)
        return; /* output stays usable when history allocation fails */
    size_t idx = (s->head + s->size) % s->cap;
    if (s->size == s->cap) {
        esc_history_record_destroy(s->memory, s->records[idx]);
        s->head = (s->head + 1) % s->cap;
    } else
        ++s->size;
    s->records[idx] = h;
}
static const esc_line *sb_at(esc_scrollback *s, size_t i) {
    if (i >= s->size)
        return NULL;
    esc_history_record *h = s->records[(s->head + i) % s->cap];
    int32_t cols = esc_history_record_cols(h);
    if (s->view.cols != cols) {
        esc_line_free(&s->view);
        if (!esc_line_init_owned(&s->view, cols, s->memory))
            return NULL;
    }
    return esc_history_record_read(h, &s->view) ? &s->view : NULL;
}

/* ===========================================================================
 *  Buffer
 * ========================================================================= */

struct esc_buffer {
    esc_memory *memory;
    int32_t rows, cols;
    int32_t scroll_top, scroll_bot;
    size_t scroll_offset;
    esc_line *visible; /* rows-long array of lines */
    esc_scrollback sb;
};

esc_buffer *esc_buffer_create(int32_t rows, int32_t cols, int32_t sb_max) {
    if (rows <= 0 || cols <= 0 || rows > 16384 || cols > 65536 ||
        (size_t)rows * (size_t)cols > (size_t)4 * 1024 * 1024 || sb_max > 1000000)
        return NULL;
    esc_memory *memory = esc_memory_create();
    esc_buffer *b = esc_memory_alloc(memory, sizeof *b);
    if (!b) {
        esc_memory_destroy(memory);
        return NULL;
    }
    b->memory = memory;
    b->rows = rows;
    b->cols = cols;
    b->scroll_top = 0;
    b->scroll_bot = rows - 1;
    b->visible = esc_memory_alloc(memory, (size_t)rows * sizeof(esc_line));
    if (!b->visible) {
        esc_buffer_destroy(b);
        return NULL;
    }
    for (int32_t i = 0; i < rows; ++i) {
        if (!esc_line_init_owned(&b->visible[i], cols, memory)) {
            esc_buffer_destroy(b);
            return NULL;
        }
    }
    if (!sb_init(&b->sb, (size_t)(sb_max < 0 ? 0 : sb_max), memory)) {
        esc_buffer_destroy(b);
        return NULL;
    }
    return b;
}
void esc_buffer_destroy(esc_buffer *b) {
    if (!b)
        return;
    esc_memory *memory = b->memory;
    if (b->visible) {
        for (int32_t i = 0; i < b->rows; ++i)
            esc_line_free(&b->visible[i]);
        esc_memory_free(memory, b->visible);
    }
    sb_free(&b->sb);
    esc_memory_free(memory, b);
    esc_memory_destroy(memory);
}
void esc_buffer_set_memory_failure(esc_buffer *b, size_t n) {
    if (b)
        esc_memory_fail_after(b->memory, n);
}

int32_t esc_buffer_rows(const esc_buffer *b) { return b ? b->rows : 0; }
int32_t esc_buffer_cols(const esc_buffer *b) { return b ? b->cols : 0; }

esc_line *esc_buffer_line(esc_buffer *b, int32_t row) {
    if (!b || row < 0 || row >= b->rows)
        return NULL;
    return &b->visible[row];
}
const esc_line *esc_buffer_line_const(const esc_buffer *b, int32_t row) {
    if (!b || row < 0 || row >= b->rows)
        return NULL;
    return &b->visible[row];
}
esc_cell *esc_buffer_cell(esc_buffer *b, int32_t row, int32_t col) {
    esc_line *ln = esc_buffer_line(b, row);
    if (!ln || col < 0 || col >= ln->cols)
        return NULL;
    return &ln->cells[col];
}
const esc_cell *esc_buffer_cell_const(const esc_buffer *b, int32_t row, int32_t col) {
    const esc_line *ln = esc_buffer_line_const(b, row);
    if (!ln || col < 0 || col >= ln->cols)
        return NULL;
    return &ln->cells[col];
}

bool esc_buffer_resize(esc_buffer *b, int32_t rows, int32_t cols, esc_cell_attrs def) {
    if (!b || rows <= 0 || cols <= 0 || rows > 16384 || cols > 65536 ||
        (size_t)rows * (size_t)cols > (size_t)4 * 1024 * 1024)
        return false;
    if (b->rows == rows && b->cols == cols)
        return true;
    esc_line *visible = esc_memory_alloc(b->memory, (size_t)rows * sizeof *visible);
    if (!visible)
        return false;
    for (int32_t r = 0; r < rows; ++r) {
        if (!esc_line_init_owned(&visible[r], cols, b->memory)) {
            for (int32_t i = 0; i <= r; ++i)
                esc_line_free(&visible[i]);
            esc_memory_free(b->memory, visible);
            return false;
        }
        esc_line_clear(&visible[r], def);
        if (r < b->rows) {
            int32_t n = cols < b->cols ? cols : b->cols;
            memcpy(visible[r].cells, b->visible[r].cells, (size_t)n * sizeof(esc_cell));
            visible[r].wrapped = cols == b->cols && b->visible[r].wrapped;
            visible[r].wrap_cols = visible[r].wrapped ? b->visible[r].wrap_cols : 0;
            if (visible[r].cells[cols - 1].width == 2)
                esc_line_clear_range(&visible[r], cols - 1, cols, def);
        }
    }
    for (int32_t r = 0; r < b->rows; ++r)
        esc_line_free(&b->visible[r]);
    esc_memory_free(b->memory, b->visible);
    b->visible = visible;
    b->rows = rows;
    b->cols = cols;
    b->scroll_top = 0;
    b->scroll_bot = rows - 1;
    return true;
}

/* Resize is a two-pass stream over logical lines, never a flattened copy of
 * all history. Only the bounded destination history and screen are allocated.
 * The old buffer/cursors remain intact until every allocation succeeds. */
typedef struct {
    size_t source_row, row;
    int32_t source_col, col;
} esc_reflow_anchor;

typedef struct {
    esc_buffer *source;
    esc_cell_attrs def;
    int32_t cols, col;
    size_t row, keep_start, screen_start;
    esc_line *screen;
    esc_scrollback *history;
    esc_line *output;
    esc_reflow_anchor anchors[3]; /* cursor, saved cursor, viewport top */
} esc_reflow;

static int32_t esc_line_used(const esc_line *line, esc_cell_attrs def) {
    if (line->wrapped)
        return line->wrap_cols > 0 && line->wrap_cols <= line->cols ? line->wrap_cols : line->cols;
    /* Foreground alone has no visible effect on an unwritten blank. Explicit
     * spaces retain grapheme_len, while background/decorations remain content. */
    int32_t end = line->cols;
    while (end > 0) {
        const esc_cell *c = &line->cells[end - 1];
        if (c->width != 1 || (c->codepoint && c->codepoint != ' ') || c->grapheme_len ||
            c->uri_id || c->attrs.bg != def.bg ||
            (c->attrs.flags & (ESC_ATTR_UNDERLINE | ESC_ATTR_STRIKETHROUGH | ESC_ATTR_REVERSE)))
            break;
        --end;
    }
    return end;
}

static bool esc_reflow_emit(esc_reflow *flow, bool wrapped) {
    if (flow->output) {
        esc_line *out = flow->output;
        out->wrapped = wrapped;
        out->wrap_cols = wrapped ? flow->col : 0;
        if (flow->row >= flow->keep_start && flow->row < flow->screen_start) {
            esc_history_record *record = esc_history_record_create(flow->source->memory, out);
            if (!record)
                return false;
            flow->history->records[flow->history->size++] = record;
        } else if (flow->row >= flow->screen_start && flow->screen) {
            esc_line *dest = &flow->screen[flow->row - flow->screen_start];
            memcpy(dest->cells, out->cells, (size_t)flow->cols * sizeof(esc_cell));
            dest->wrapped = out->wrapped;
            dest->wrap_cols = out->wrap_cols;
        }
        esc_line_clear(out, flow->def);
    }
    ++flow->row;
    flow->col = 0;
    return true;
}

static bool esc_reflow_run(esc_reflow *flow, esc_line *reader, size_t last, size_t limit) {
    esc_buffer *b = flow->source;
    flow->row = 0;
    flow->col = 0;
    int32_t read_capacity = reader->cols;
    for (size_t r = 0; r <= last; ++r) {
        const esc_line *line;
        if (r < b->sb.size) {
            reader->cols = read_capacity;
            if (!esc_history_record_read(b->sb.records[(b->sb.head + r) % b->sb.cap], reader))
                return false;
            line = reader;
        } else
            line = &b->visible[r - b->sb.size];
        int32_t end = esc_line_used(line, flow->def);
        for (size_t a = 0; a < 2; ++a)
            if (flow->anchors[a].source_row == r && flow->anchors[a].source_col > end)
                end = flow->anchors[a].source_col;
        for (int32_t x = 0; x <= end;) {
            const esc_cell *cell = x < end ? &line->cells[x] : NULL;
            int32_t original_width = cell && cell->width == 2 ? 2 : 1;
            int32_t width =
                cell && (cell->width == 2 || esc_unicode_width(cell->codepoint) == 2) ? 2 : 1;
            if (width > flow->cols)
                width = 1; /* Retain the cluster in a single-column viewport. */
            if (cell && flow->col + width > flow->cols) {
                if (!esc_reflow_emit(flow, true))
                    return false;
                if (flow->row == limit)
                    return true;
            }
            for (size_t a = 0; a < 3; ++a) {
                esc_reflow_anchor *anchor = &flow->anchors[a];
                if (anchor->source_row == r && anchor->source_col >= x &&
                    (anchor->source_col < x + original_width || !cell)) {
                    anchor->row = flow->row;
                    int32_t offset = anchor->source_col - x;
                    anchor->col = flow->col + (offset < width ? offset : width - 1);
                }
            }
            if (!cell)
                break;
            if (flow->output) {
                esc_cell *dest = &flow->output->cells[flow->col];
                *dest = *cell;
                dest->width = (uint8_t)width;
                if (width == 2)
                    dest[1] = (esc_cell){.width = 0, .attrs = cell->attrs, .uri_id = cell->uri_id};
            }
            flow->col += width;
            x += original_width;
        }
        if (!line->wrapped || r == last) {
            if (!esc_reflow_emit(flow, false))
                return false;
            if (flow->row == limit)
                return true;
        }
    }
    return true;
}

bool esc_buffer_reflow(esc_buffer *b, int32_t rows, int32_t cols, esc_cell_attrs def,
                       esc_cursor *cursor, bool *pending, esc_cursor *saved) {
    if (!b || rows <= 0 || cols <= 0 || rows > 16384 || cols > 65536 ||
        (size_t)rows * (size_t)cols > (size_t)4 * 1024 * 1024)
        return false;
    if (rows == b->rows && cols == b->cols)
        return true;
    esc_line reader = {0}, output = {0};
    esc_scrollback history = {0};
    esc_line *screen = NULL;
    int32_t max_cols = b->cols;
    for (size_t i = 0; i < b->sb.size; ++i) {
        int32_t n = esc_history_record_cols(b->sb.records[(b->sb.head + i) % b->sb.cap]);
        if (n > max_cols)
            max_cols = n;
    }
    if (!esc_line_init_owned(&reader, max_cols, b->memory))
        goto fail;
    size_t last = b->sb.size + (size_t)cursor->row;
    for (int32_t r = cursor->row + 1; r < b->rows; ++r)
        if (esc_line_used(&b->visible[r], def))
            last = b->sb.size + (size_t)r;
    esc_reflow flow = {.source = b, .def = def, .cols = cols};
    flow.anchors[0] = (esc_reflow_anchor){.source_row = b->sb.size + (size_t)cursor->row,
                                          .source_col = cursor->col + (*pending ? 1 : 0)};
    flow.anchors[1] = (esc_reflow_anchor){
        .source_row = b->sb.size + (size_t)esc_clamp_i32(saved->row, 0, b->rows - 1),
        .source_col = esc_clamp_i32(saved->col, 0, b->cols - 1)};
    flow.anchors[2] = (esc_reflow_anchor){.source_row = b->sb.size - b->scroll_offset};
    if (flow.anchors[1].source_row > last)
        last = flow.anchors[1].source_row;
    if (!esc_reflow_run(&flow, &reader, last, SIZE_MAX))
        goto fail;
    size_t start = flow.row > (size_t)rows ? flow.row - (size_t)rows : 0;
    if (start > flow.anchors[0].row)
        start = flow.anchors[0].row; /* Keep the editing cursor on screen. */
    flow.screen_start = start;
    flow.keep_start = start > b->sb.cap ? start - b->sb.cap : 0;
    screen = esc_memory_alloc(b->memory, (size_t)rows * sizeof *screen);
    if (!screen)
        goto fail;
    for (int32_t r = 0; r < rows; ++r) {
        if (!esc_line_init_owned(&screen[r], cols, b->memory))
            goto fail;
        esc_line_clear(&screen[r], def);
    }
    if (!sb_init(&history, b->sb.cap, b->memory) || !esc_line_init_owned(&output, cols, b->memory))
        goto fail;
    esc_line_clear(&output, def);
    flow.screen = screen;
    flow.history = &history;
    flow.output = &output;
    reader.cols = max_cols;
    if (!esc_reflow_run(&flow, &reader, last, start + (size_t)rows))
        goto fail;
    /* Commit after the entire retained screen/history was built successfully. */
    for (int32_t r = 0; r < b->rows; ++r)
        esc_line_free(&b->visible[r]);
    esc_memory_free(b->memory, b->visible);
    sb_free(&b->sb);
    b->visible = screen;
    b->sb = history;
    b->rows = rows;
    b->cols = cols;
    b->scroll_top = 0;
    b->scroll_bot = rows - 1;
    b->scroll_offset =
        b->scroll_offset && flow.anchors[2].row < start ? start - flow.anchors[2].row : 0;
    if (b->scroll_offset > b->sb.size)
        b->scroll_offset = b->sb.size;
    esc_cursor *positions[] = {cursor, saved};
    for (size_t i = 0; i < 2; ++i) {
        esc_reflow_anchor anchor = flow.anchors[i];
        positions[i]->row =
            anchor.row < start
                ? 0
                : (anchor.row - start >= (size_t)rows ? rows - 1 : (int32_t)(anchor.row - start));
        positions[i]->col = anchor.col >= cols ? cols - 1 : anchor.col;
    }
    *pending = flow.anchors[0].col >= cols;
    esc_line_free(&reader);
    esc_line_free(&output);
    return true;
fail:
    if (screen) {
        for (int32_t r = 0; r < rows; ++r)
            esc_line_free(&screen[r]);
        esc_memory_free(b->memory, screen);
    }
    sb_free(&history);
    esc_line_free(&reader);
    esc_line_free(&output);
    return false;
}

void esc_buffer_clear(esc_buffer *b, esc_cell_attrs def) {
    if (!b)
        return;
    for (int32_t i = 0; i < b->rows; ++i)
        esc_line_clear(&b->visible[i], def);
}

void esc_buffer_clear_line(esc_buffer *b, int32_t row, esc_cell_attrs def) {
    esc_line *ln = esc_buffer_line(b, row);
    if (ln)
        esc_line_clear(ln, def);
}

void esc_buffer_clear_range(esc_buffer *b, int32_t r0, int32_t c0, int32_t r1, int32_t c1,
                            esc_cell_attrs def) {
    if (!b)
        return;
    if (r0 > r1 || (r0 == r1 && c0 > c1)) {
        int32_t tr = r0;
        r0 = r1;
        r1 = tr;
        int32_t tc = c0;
        c0 = c1;
        c1 = tc;
    }
    if (r0 < 0)
        r0 = 0;
    for (int32_t r = r0; r <= r1 && r < b->rows; ++r) {
        esc_line *ln = &b->visible[r];
        int32_t s = (r == r0) ? c0 : 0;
        int32_t e = (r == r1) ? c1 + 1 : ln->cols;
        esc_line_clear_range(ln, s, e, def);
    }
}

void esc_buffer_scroll_up(esc_buffer *b, int32_t count, esc_cell_attrs def) {
    if (!b || count <= 0)
        return;
    int32_t top = b->scroll_top, bot = b->scroll_bot;
    if (count > bot - top + 1)
        count = bot - top + 1;
    for (int32_t i = 0; i < count; ++i) {
        esc_line line = b->visible[top];
        if (top == 0) {
            sb_push(&b->sb, &line);
            if (b->scroll_offset && b->scroll_offset < b->sb.size)
                ++b->scroll_offset;
        }
        for (int32_t row = top; row < bot; ++row)
            b->visible[row] = b->visible[row + 1];
        esc_line_clear(&line, def);
        b->visible[bot] = line;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_scroll_down(esc_buffer *b, int32_t count, esc_cell_attrs def) {
    if (!b || count <= 0)
        return;
    int32_t top = b->scroll_top, bot = b->scroll_bot;
    if (count > bot - top + 1)
        count = bot - top + 1;
    for (int32_t i = 0; i < count; ++i) {
        esc_line nl = b->visible[bot];
        for (int32_t r = bot; r > top; --r) {
            b->visible[r] = b->visible[r - 1];
        }
        esc_line_clear(&nl, def);
        b->visible[top] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_insert_lines(esc_buffer *b, int32_t row, int32_t count, esc_cell_attrs def) {
    if (!b || row < b->scroll_top || row > b->scroll_bot || count <= 0)
        return;
    if (count > b->scroll_bot + 1 - row)
        count = b->scroll_bot + 1 - row;
    for (int32_t i = 0; i < count; ++i) {
        esc_line nl = b->visible[b->scroll_bot];
        for (int32_t r = b->scroll_bot; r > row; --r) {
            b->visible[r] = b->visible[r - 1];
        }
        esc_line_clear(&nl, def);
        b->visible[row] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_delete_lines(esc_buffer *b, int32_t row, int32_t count, esc_cell_attrs def) {
    if (!b || row < b->scroll_top || row > b->scroll_bot || count <= 0)
        return;
    if (count > b->scroll_bot + 1 - row)
        count = b->scroll_bot + 1 - row;
    for (int32_t i = 0; i < count; ++i) {
        esc_line nl = b->visible[row];
        for (int32_t r = row; r < b->scroll_bot; ++r) {
            b->visible[r] = b->visible[r + 1];
        }
        esc_line_clear(&nl, def);
        b->visible[b->scroll_bot] = nl;
    }
    esc_buffer_mark_all_dirty(b);
}

void esc_buffer_insert_chars(esc_buffer *b, int32_t row, int32_t col, int32_t count,
                             esc_cell_attrs def) {
    esc_line *ln = esc_buffer_line(b, row);
    if (!ln || col < 0 || col >= ln->cols || count <= 0)
        return;
    if (count > ln->cols - col)
        count = ln->cols - col;
    /* Shift right. */
    for (int32_t i = ln->cols - 1; i >= col + count; --i) {
        ln->cells[i] = ln->cells[i - count];
    }
    /* Blank inserted region. */
    for (int32_t i = col; i < col + count; ++i) {
        memset(&ln->cells[i], 0, sizeof ln->cells[i]);
        ln->cells[i].uri_id = 0;
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width = 1;
        ln->cells[i].attrs = def;
    }
    for (int32_t i = 0; i < ln->cols; ++i) {
        if ((ln->cells[i].width == 2 && (i + 1 == ln->cols || ln->cells[i + 1].width != 0)) ||
            (ln->cells[i].width == 0 && (i == 0 || ln->cells[i - 1].width != 2)))
            ln->cells[i] = (esc_cell){.codepoint = ' ', .width = 1, .attrs = def};
    }
    ln->dirty = true;
}

void esc_buffer_delete_chars(esc_buffer *b, int32_t row, int32_t col, int32_t count,
                             esc_cell_attrs def) {
    esc_line *ln = esc_buffer_line(b, row);
    if (!ln || col < 0 || col >= ln->cols || count <= 0)
        return;
    if (count > ln->cols - col)
        count = ln->cols - col;
    /* Shift left. */
    for (int32_t i = col; i < ln->cols - count; ++i) {
        ln->cells[i] = ln->cells[i + count];
    }
    /* Blank trailing region. */
    for (int32_t i = ln->cols - count; i < ln->cols; ++i) {
        memset(&ln->cells[i], 0, sizeof ln->cells[i]);
        ln->cells[i].uri_id = 0;
        ln->cells[i].codepoint = ' ';
        ln->cells[i].width = 1;
        ln->cells[i].attrs = def;
    }
    for (int32_t i = 0; i < ln->cols; ++i) {
        if ((ln->cells[i].width == 2 && (i + 1 == ln->cols || ln->cells[i + 1].width != 0)) ||
            (ln->cells[i].width == 0 && (i == 0 || ln->cells[i - 1].width != 2)))
            ln->cells[i] = (esc_cell){.codepoint = ' ', .width = 1, .attrs = def};
    }
    ln->dirty = true;
}

void esc_buffer_write_cp(esc_buffer *b, int32_t row, int32_t col, uint32_t cp,
                         esc_cell_attrs attrs) {
    esc_cell *c = esc_buffer_cell(b, row, col);
    if (!c)
        return;
    esc_line *ln = &b->visible[row];
    if (c->width != 1)
        esc_line_clear_range(ln, col, col + 1, attrs);
    c->uri_id = 0;
    c->codepoint = cp;
    c->grapheme_len = 1;
    c->width = cp >= 0x7f && esc_unicode_width(cp) == 2 && col + 1 < ln->cols ? 2 : 1;
    c->attrs = attrs;
    if (c->width == 2) {
        esc_line_clear_range(ln, col + 1, col + 2, attrs);
        ln->cells[col + 1] = (esc_cell){.width = 0, .attrs = attrs};
    }
    if (row >= 0 && row < b->rows)
        b->visible[row].dirty = true;
}

size_t esc_buffer_scrollback_size(const esc_buffer *b) { return b ? b->sb.size : 0; }
size_t esc_buffer_scrollback_max(const esc_buffer *b) { return b ? b->sb.cap : 0; }
const esc_line *esc_buffer_scrollback_at(const esc_buffer *b, size_t idx) {
    if (!b)
        return NULL;
    return sb_at(&((esc_buffer *)b)->sb, idx);
}

void esc_buffer_mark_all_dirty(esc_buffer *b) {
    if (!b)
        return;
    for (int32_t i = 0; i < b->rows; ++i)
        b->visible[i].dirty = true;
}
void esc_buffer_clear_dirty(esc_buffer *b) {
    if (!b)
        return;
    for (int32_t i = 0; i < b->rows; ++i)
        b->visible[i].dirty = false;
}

char *esc_buffer_text(const esc_buffer *b) {
    if (!b) {
        char *z = (char *)malloc(1);
        if (z)
            z[0] = '\0';
        return z;
    }
    size_t cap = (size_t)b->rows * ((size_t)b->cols * 64 + 1) + 1;
    char *out = malloc(cap);
    if (!out)
        return NULL;
    size_t off = 0;
    for (int32_t r = 0; r < b->rows; ++r) {
        char *line = esc_line_text(&b->visible[r]);
        if (!line) {
            free(out);
            return NULL;
        }
        size_t n = strlen(line);
        memcpy(out + off, line, n);
        off += n;
        free(line);
        if (r + 1 < b->rows)
            out[off++] = '\n';
    }
    out[off] = 0;
    return out;
}

size_t esc_buffer_allocations(const esc_buffer *b) {
    return b ? esc_memory_allocations(b->memory) : 0;
}

int32_t esc_buffer_scroll_top(const esc_buffer *b) { return b ? b->scroll_top : 0; }
int32_t esc_buffer_scroll_bot(const esc_buffer *b) { return b ? b->scroll_bot : 0; }
void esc_buffer_set_scroll_region(esc_buffer *b, int32_t top, int32_t bot) {
    if (!b)
        return;
    if (top < 0 || bot >= b->rows || top >= bot) {
        top = 0;
        bot = b->rows - 1;
    }
    b->scroll_top = top;
    b->scroll_bot = bot;
}
size_t esc_buffer_scroll_offset(const esc_buffer *b) { return b ? b->scroll_offset : 0; }
size_t esc_buffer_scroll_max(const esc_buffer *b) { return esc_buffer_scrollback_size(b); }
void esc_buffer_scroll_to(esc_buffer *b, size_t offset) {
    if (!b)
        return;
    b->scroll_offset = offset < b->sb.size ? offset : b->sb.size;
    esc_buffer_mark_all_dirty(b);
}
void esc_buffer_scroll_by(esc_buffer *b, int64_t delta) {
    if (!b)
        return;
    if (delta >= 0) {
        uint64_t n = (uint64_t)delta;
        esc_buffer_scroll_to(b, n > b->sb.size - b->scroll_offset ? b->sb.size
                                                                  : b->scroll_offset + (size_t)n);
    } else {
        uint64_t n = (uint64_t)(-(delta + 1)) + 1;
        esc_buffer_scroll_to(b, n > b->scroll_offset ? 0 : b->scroll_offset - (size_t)n);
    }
}
void esc_buffer_scroll_reset(esc_buffer *b) { esc_buffer_scroll_to(b, 0); }
const esc_line *esc_buffer_view_line(const esc_buffer *b, int32_t row) {
    if (!b || row < 0 || row >= b->rows)
        return NULL;
    if ((size_t)row < b->scroll_offset)
        return esc_buffer_scrollback_at(b, b->sb.size - b->scroll_offset + (size_t)row);
    return esc_buffer_line_const(b, row - (int32_t)b->scroll_offset);
}
