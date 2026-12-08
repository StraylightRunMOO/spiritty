/* Immutable Halyard records with per-record Memento arenas. Bounded eviction
 * releases the entire record, including Halyard nodes and metadata. */
#define _GNU_SOURCE
#include "internal.h"
#include "memento.h"
#define ROPE_IMPLEMENTATION
#include "halyard_owned.h"
#include <stdlib.h>
#include <string.h>

struct esc_history_record {
    memento_arena_t *arena;
    rope_t *rope;
    int32_t cols;
    bool wrapped;
    int32_t wrap_cols;
};
static void *esc_history_alloc(size_t n, void *u) { return memento_arena_alloc(u, n, 64); }
static void esc_history_free(void *p, void *u) {
    (void)p;
    (void)u;
}
esc_history_record *esc_history_record_create(esc_memory *m, const esc_line *line) {
    esc_history_record *h = esc_memory_alloc(m, sizeof *h);
    if (!h)
        return NULL;
    size_t bytes = (size_t)line->cols * sizeof(esc_cell);
    /* Halyard's immutable leaf can contain binary cell records, preserving
     * all attributes and grapheme scalars; no newline/wrap API is used. */
    h->arena = memento_arena_create(bytes + 4096, esc_memory_native(m));
    if (h->arena) {
        rope_config cfg = {0};
        cfg.malloc_fn = esc_history_alloc;
        cfg.free_fn = esc_history_free;
        cfg.allocator_udata = h->arena;
        h->rope = rope_new(&cfg, (const char *)line->cells, bytes);
    }
    if (!h->rope) {
        if (h->arena)
            memento_arena_destroy(h->arena);
        esc_memory_free(m, h);
        return NULL;
    }
    h->cols = line->cols;
    h->wrapped = line->wrapped;
    h->wrap_cols = line->wrap_cols;
    return h;
}
void esc_history_record_destroy(esc_memory *m, esc_history_record *h) {
    if (!h)
        return;
    rope_destroy(h->rope);
    memento_arena_destroy(h->arena);
    esc_memory_free(m, h);
}
bool esc_history_record_read(const esc_history_record *h, esc_line *line) {
    if (!h || !line || line->cols < h->cols)
        return false;
    rope_substr bytes = rope_get_substr(h->rope, 0, (size_t)h->cols * sizeof(esc_cell));
    if (bytes.len != (size_t)h->cols * sizeof(esc_cell))
        return false;
    memcpy(line->cells, bytes.text, bytes.len);
    line->cols = h->cols;
    line->wrapped = h->wrapped;
    line->wrap_cols = h->wrap_cols;
    return true;
}
int32_t esc_history_record_cols(const esc_history_record *h) { return h ? h->cols : 0; }

bool esc_history_record_update(esc_history_record *h, const esc_line *line) {
    if (!h || !line || line->cols > h->cols)
        return false;
    rope_destroy(h->rope);
    memento_arena_reset(h->arena);
    rope_config cfg = {0};
    cfg.malloc_fn = esc_history_alloc;
    cfg.free_fn = esc_history_free;
    cfg.allocator_udata = h->arena;
    h->rope = rope_new(&cfg, (const char *)line->cells, (size_t)line->cols * sizeof(esc_cell));
    h->cols = line->cols;
    h->wrapped = line->wrapped;
    h->wrap_cols = line->wrap_cols;
    return h->rope != NULL;
}
