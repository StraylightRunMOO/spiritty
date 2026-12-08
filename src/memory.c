/* The pinned allocator exposes its heap layout in its implementation section.
 * Keep that dependency here; each terminal/buffer owns and tears down its heap.
 * Objects stay on their creating thread. No process-wide shutdown or TLS heap. */
#define _GNU_SOURCE
#if defined(__APPLE__)
/* Request Darwin's anonymous mmap flags before any system header.
 * In strict C11 mode the POSIX feature set may hide MAP_ANON;
 * the pinned allocator's fallback is the Linux numeric value. */
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#endif
#define MEMENTO_IMPLEMENTATION
#define MEMENTO_DEBUG 0
#include "internal.h"
#if defined(__APPLE__)
#include <sys/mman.h>
#if !defined(MAP_ANON) && !defined(MAP_ANONYMOUS)
#error "Memento requires Darwin anonymous mmap flags"
#endif
#endif
#include "memento.h"
#include <stdlib.h>
#include <string.h>

struct esc_memory {
    memento_thread_heap_t *heap;
    size_t remaining, allocations;
};
esc_memory *esc_memory_create(void) {
    esc_memory *m = calloc(1, sizeof *m);
    if (!m)
        return NULL;
    size_t bytes = (sizeof *m->heap + 63u) & ~(size_t)63u;
    m->heap = aligned_alloc(64, bytes);
    if (!m->heap) {
        free(m);
        return NULL;
    }
    memento_heap_init(m->heap);
    m->remaining = SIZE_MAX;
    return m;
}
void esc_memory_destroy(esc_memory *m) {
    if (!m)
        return;
    memento_thread_heap_flush(m->heap);
    memento_heap_release_caches(m->heap);
    free(m->heap);
    free(m);
}
void *esc_memory_alloc(esc_memory *m, size_t n) {
    if (!m || !n || n > SIZE_MAX - 128 || !m->remaining)
        return NULL;
    void *p = memento_heap_aligned_alloc(m->heap, 64, n);
    if (p) {
        if (m->remaining != SIZE_MAX)
            --m->remaining;
        ++m->allocations;
        memset(p, 0, n);
    }
    return p;
}
void esc_memory_free(esc_memory *m, void *p) {
    if (m && p)
        memento_heap_mfree(m->heap, p);
}
void esc_memory_fail_after(esc_memory *m, size_t n) {
    if (m)
        m->remaining = n;
}
size_t esc_memory_allocations(const esc_memory *m) { return m ? m->allocations : 0; }
void *esc_memory_native(esc_memory *m) { return m ? m->heap : NULL; }
