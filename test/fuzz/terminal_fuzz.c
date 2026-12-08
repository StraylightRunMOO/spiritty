#include "escapade/escapade.h"
#include <stddef.h>
#include <stdint.h>
int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t len) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = 16;
    opts.rows = 4;
    opts.scrollback_lines = 2;
    esc_terminal *a = esc_terminal_create(&opts);
    esc_terminal *b = esc_terminal_create(&opts);
    for (size_t i = 0; i < len; ++i) {
        esc_terminal *t = (i & 1) ? a : b;
        switch (bytes[i] % 10) {
        case 0:
            esc_terminal_resize(t, 1 + bytes[i] % 32, 1 + bytes[i] % 8);
            break;
        case 1:
            esc_terminal_reset(t);
            break;
        case 2:
            esc_terminal_move_cursor(t, (int8_t)bytes[i], (int8_t)bytes[i]);
            break;
        case 3:
            esc_terminal_scroll_by(t, (int8_t)bytes[i]);
            break;
        case 4:
            esc_terminal_send_mouse(t, (int8_t)bytes[i], (int8_t)bytes[i], bytes[i], true);
            break;
        case 5:
            esc_terminal_send_paste(t, (const char *)bytes + i, len - i);
            break;
        case 6:
            (void)esc_terminal_hit_test_uri(t, (int8_t)bytes[i], (int8_t)bytes[i]);
            break;
        case 7:
            esc_terminal_set_palette_entry(t, bytes[i], bytes[i]);
            break;
        default:
            esc_terminal_write(t, bytes + i, 1);
            break;
        }
    }
    esc_terminal_destroy(a);
    esc_terminal_destroy(b);
    return 0;
}
