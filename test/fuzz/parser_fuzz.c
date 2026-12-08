#include "escapade/escapade.h"
#include <stddef.h>
#include <stdint.h>
int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t len) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = 32;
    opts.rows = 8;
    opts.scrollback_lines = 8;
    esc_terminal *t = esc_terminal_create(&opts);
    if (!t)
        return 0;
    for (size_t off = 0; off < len;) {
        size_t n = (size_t)(bytes[off] % 31) + 1;
        if (n > len - off)
            n = len - off;
        esc_terminal_write(t, bytes + off, n);
        off += n;
        if (off < len && !(bytes[off] & 7))
            esc_terminal_resize(t, 1 + bytes[off] % 64, 1 + bytes[off] % 16);
    }
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_selection_extend(t, 7, 31);
    esc_string_free(esc_terminal_selection_text(t));
    esc_terminal_reset(t);
    esc_terminal_destroy(t);
    return 0;
}
