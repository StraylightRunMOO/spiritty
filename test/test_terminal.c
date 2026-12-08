/*
 * test_terminal.c — public-API surface tests for esc_terminal.
 */
#include "test_framework.h"
#include "escapade/escapade.h"

#include <string.h>

ESC_TEST(terminal, options_default_sane) {
    esc_options o;
    esc_options_default(&o);
    ASSERT_EQ_INT(o.cols, 80);
    ASSERT_EQ_INT(o.rows, 24);
    ASSERT_TRUE(o.scrollback_lines >= 0);
    ASSERT_TRUE(o.font_size > 0);
}

ESC_TEST(terminal, create_with_null_opts_uses_defaults) {
    esc_terminal* t = esc_terminal_create(NULL);
    ASSERT_TRUE(t != NULL);
    ASSERT_EQ_INT(esc_terminal_cols(t), 80);
    ASSERT_EQ_INT(esc_terminal_rows(t), 24);
    esc_terminal_destroy(t);
}

ESC_TEST(terminal, create_with_custom_dims) {
    esc_options o; esc_options_default(&o);
    o.cols = 132; o.rows = 50;
    esc_terminal* t = esc_terminal_create(&o);
    ASSERT_EQ_INT(esc_terminal_cols(t), 132);
    ASSERT_EQ_INT(esc_terminal_rows(t), 50);
    esc_terminal_destroy(t);
}

ESC_TEST(terminal, resize_changes_dims) {
    esc_terminal* t = esc_terminal_create(NULL);
    esc_terminal_resize(t, 100, 30);
    ASSERT_EQ_INT(esc_terminal_cols(t), 100);
    ASSERT_EQ_INT(esc_terminal_rows(t), 30);
    esc_terminal_destroy(t);
}

ESC_TEST(terminal, move_cursor_clamps_to_bounds) {
    esc_terminal* t = esc_terminal_create(NULL);
    esc_terminal_move_cursor(t, 9999, 9999);
    int32_t r, c; esc_terminal_get_cursor(t, &r, &c);
    ASSERT_EQ_INT(r, 23);
    ASSERT_EQ_INT(c, 79);
    esc_terminal_move_cursor(t, -5, -5);
    esc_terminal_get_cursor(t, &r, &c);
    ASSERT_EQ_INT(r, 0);
    ASSERT_EQ_INT(c, 0);
    esc_terminal_destroy(t);
}

ESC_TEST(terminal, clear_resets_cursor_to_origin) {
    esc_terminal* t = esc_terminal_create(NULL);
    esc_terminal_write(t, (const uint8_t*)"Hello\nWorld", 11);
    esc_terminal_clear(t);
    int32_t r, c; esc_terminal_get_cursor(t, &r, &c);
    ASSERT_EQ_INT(r, 0);
    ASSERT_EQ_INT(c, 0);
    /* All cells should be blanked. */
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, (uint32_t)' ');
    esc_terminal_destroy(t);
}

ESC_TEST(terminal, version_returns_nonempty_string) {
    const char* v = esc_version();
    ASSERT_TRUE(v != NULL);
    ASSERT_TRUE(strlen(v) > 0);
}

ESC_TEST(terminal, cell_at_returns_null_for_out_of_bounds) {
    esc_terminal* t = esc_terminal_create(NULL);
    ASSERT_TRUE(esc_terminal_cell_at(t, -1, 0) == NULL);
    ASSERT_TRUE(esc_terminal_cell_at(t, 0, -1) == NULL);
    ASSERT_TRUE(esc_terminal_cell_at(t, 9999, 0) == NULL);
    ASSERT_TRUE(esc_terminal_cell_at(t, 0, 9999) == NULL);
    esc_terminal_destroy(t);
}

ESC_TEST(terminal, write_null_data_is_safe) {
    esc_terminal* t = esc_terminal_create(NULL);
    esc_terminal_write(t, NULL, 100);
    esc_terminal_write(t, (const uint8_t*)"", 0);
    int32_t r, c; esc_terminal_get_cursor(t, &r, &c);
    ASSERT_EQ_INT(r, 0);
    ASSERT_EQ_INT(c, 0);
    esc_terminal_destroy(t);
}

/* Copy event payload synchronously: parser reports use borrowed stack bytes. */
typedef struct {
    uint8_t bytes[32];
    size_t len;
    unsigned count;
} esc_test_cpr;

static void cpr_event(const esc_event *ev, void *user) {
    esc_test_cpr *capture = user;
    if (ev->kind != ESC_EV_DATA)
        return;
    ++capture->count;
    capture->len = ev->as.data.len;
    if (capture->len <= sizeof capture->bytes)
        memcpy(capture->bytes, ev->as.data.bytes, capture->len);
}

ESC_TEST(terminal, cursor_report_disambiguates_modified_f3) {
    static const struct {
        int32_t row, col;
        const char *reply;
    } cases[] = {
        {0, 0, "\x1b[1;1R"},
        {0, 1, "\x1b[01;2R"},
        {0, 2, "\x1b[01;3R"},
        {0, 3, "\x1b[01;4R"},
        {0, 4, "\x1b[01;5R"},
        {0, 5, "\x1b[01;6R"},
        {0, 6, "\x1b[01;7R"},
        {0, 7, "\x1b[01;8R"},
        {0, 8, "\x1b[1;9R"},
        {1, 4, "\x1b[2;5R"},
        {23, 79, "\x1b[24;80R"},
    };
    esc_terminal *t = esc_terminal_create(NULL);
    ASSERT_TRUE(t != NULL);
    esc_test_cpr capture = {0};
    esc_terminal_set_event_cb(t, cpr_event, &capture);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        esc_terminal_move_cursor(t, cases[i].row, cases[i].col);
        capture.count = 0;
        /* Exercise a fragmented DSR, not only a single write. */
        esc_terminal_write(t, (const uint8_t *)"\x1b[", 2);
        ASSERT_EQ_INT(capture.count, 0);
        esc_terminal_write(t, (const uint8_t *)"6n", 2);
        ASSERT_EQ_INT(capture.count, 1);
        ASSERT_EQ_INT(capture.len, strlen(cases[i].reply));
        ASSERT_TRUE(memcmp(capture.bytes, cases[i].reply, capture.len) == 0);
        int32_t row, col;
        esc_terminal_get_cursor(t, &row, &col);
        ASSERT_EQ_INT(row, cases[i].row);
        ASSERT_EQ_INT(col, cases[i].col);
    }
    /* User input is not a report and must remain byte-identical. */
    capture.count = 0;
    esc_terminal_send_key(t, "\x1b[1;5R", 6);
    ASSERT_EQ_INT(capture.count, 1);
    ASSERT_EQ_INT(capture.len, 6);
    ASSERT_TRUE(memcmp(capture.bytes, "\x1b[1;5R", 6) == 0);
    esc_terminal_destroy(t);
}
