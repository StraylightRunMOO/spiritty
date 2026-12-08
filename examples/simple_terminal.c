/*
 * Phase 1 smoke test: create a terminal, write some bytes, query state.
 * Real example lands in Phase 2 once the parser is wired up.
 */
#include <stdio.h>
#include "escapade/escapade.h"

int main(void) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = 100;
    opts.rows = 30;

    esc_terminal* t = esc_terminal_create(&opts);
    if (!t) { fprintf(stderr, "esc_terminal_create failed\n"); return 1; }

    esc_terminal_write(t, (const uint8_t*)"hello", 5);
    printf("escapade %s — %dx%d\n", esc_version(),
           esc_terminal_cols(t), esc_terminal_rows(t));

    esc_terminal_destroy(t);
    return 0;
}
