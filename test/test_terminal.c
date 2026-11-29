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
