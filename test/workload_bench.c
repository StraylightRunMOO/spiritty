#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#ifdef ESC_HAVE_FONTS
#include "text.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int compare(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static void workload(const char *name, const char *input, int resize) {
    enum { SAMPLES = 1000, WRITES = 100 };
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = 80;
    opts.rows = 24;
    opts.scrollback_lines = 1000;
    esc_terminal *t = esc_terminal_create(&opts);
    size_t len = strlen(input);
    double samples[SAMPLES];
    for (int i = 0; i < 2000; ++i)
        esc_terminal_write(t, (const uint8_t *)input, len);
    size_t allocations = esc_buffer_allocations(t->buf);
    double start = now();
    for (int i = 0; i < SAMPLES; ++i) {
        double tick = now();
        if (resize)
            esc_terminal_resize(t, 80 + i % 2, 24 + i % 2);
        else
            for (int j = 0; j < WRITES; ++j)
                esc_terminal_write(t, (const uint8_t *)input, len);
        samples[i] = now() - tick;
    }
    double elapsed = now() - start;
    qsort(samples, SAMPLES, sizeof *samples, compare);
    printf("%s: %.3f s, %.2f MiB/s, batch median=%.2f us p95=%.2f us, Memento allocations=%zu\n",
           name, elapsed, resize ? 0 : (double)SAMPLES * WRITES * len / (1024 * 1024) / elapsed,
           samples[500] * 1e6, samples[950] * 1e6, esc_buffer_allocations(t->buf) - allocations);
    esc_terminal_destroy(t);
}
int main(void) {
    workload("ASCII", "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", 0);
    workload("ANSI", "\033[31mred\033[32mgreen\033[34mblue\033[0m\r\n", 0);
    workload("Unicode", "e\xcc\x81 \xe7\x95\x8c \xd8\xb3\xd9\x84\xd8\xa7\xd9\x85\r\n", 0);
    workload("scrolling", "line\r\n", 0);
    workload("resize", "resize", 1);
#ifdef ESC_HAVE_FONTS
    esc_cell *cells = calloc(80 * 24, sizeof *cells);
    for (int i = 0; i < 80 * 24; ++i) {
        cells[i].codepoint = 'a' + i % 26;
        cells[i].width = 1;
        cells[i].grapheme_len = 1;
        cells[i].attrs.fg = 0xffffffff;
    }
    esc_cell_batch batch = {0};
    batch.cells = cells;
    batch.cell_count = 80 * 24;
    batch.cols = 80;
    batch.rows = 24;
    esc_text *text = esc_text_create(NULL, 2048);
    size_t count;
    esc_text_prepare(text, &batch, 8, 18, &count);
    uint64_t before = esc_text_shape_count(text);
    double start = now();
    for (int i = 0; i < 1000; ++i)
        esc_text_prepare(text, &batch, 8, 18, &count);
    printf("render preparation unchanged: %.2f us/frame, %zu glyphs, shape calls=%llu\n",
           (now() - start) * 1000, count,
           (unsigned long long)(esc_text_shape_count(text) - before));
    before = esc_text_shape_count(text);
    cells[0].codepoint = 'Z';
    esc_text_prepare(text, &batch, 8, 18, &count);
    printf("render preparation changed row: shape calls=%llu\n",
           (unsigned long long)(esc_text_shape_count(text) - before));
    esc_text_destroy(text);
    free(cells);
#endif
    return 0;
}
