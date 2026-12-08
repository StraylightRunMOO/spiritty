#include "internal.h"
#include "test_framework.h"

static esc_terminal *make_term(int cols, int rows, int history) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = cols;
    opts.rows = rows;
    opts.scrollback_lines = history;
    return esc_terminal_create(&opts);
}
static void put(esc_terminal *t, const char *text) {
    esc_terminal_write(t, (const uint8_t *)text, strlen(text));
}
static void row_is(esc_terminal *t, int row, const char *expected) {
    char *text = esc_line_text(esc_buffer_line_const(t->buf, row));
    ASSERT_STR_EQ(text, expected);
    esc_string_free(text);
}
ESC_TEST(reflow, narrowing_and_widening_soft_lines) {
    esc_terminal *t = make_term(8, 5, 20);
    put(t, "abcdefghijkl");
    esc_terminal_resize(t, 4, 5);
    row_is(t, 0, "abcd");
    row_is(t, 1, "efgh");
    row_is(t, 2, "ijkl");
    ASSERT_EQ_INT(t->cursor.row, 2);
    ASSERT_EQ_INT(t->cursor.col, 3);
    ASSERT_TRUE(t->wrap_pending);
    esc_terminal_resize(t, 12, 5);
    row_is(t, 0, "abcdefghijkl");
    ASSERT_EQ_INT(t->cursor.row, 0);
    ASSERT_TRUE(t->wrap_pending);
    put(t, "m");
    row_is(t, 1, "m           ");
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, hard_newlines_and_explicit_spaces_survive) {
    esc_terminal *t = make_term(8, 5, 20);
    put(t, "abc  \r\nXY");
    esc_terminal_resize(t, 4, 5);
    row_is(t, 0, "abc ");
    row_is(t, 1, "    ");
    row_is(t, 2, "XY  ");
    esc_terminal_resize(t, 8, 5);
    row_is(t, 0, "abc     ");
    row_is(t, 1, "XY      ");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 4)->grapheme_len, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 5)->grapheme_len, 0);
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, wide_clusters_attributes_and_links) {
    esc_terminal *t = make_term(8, 5, 20);
    put(t, "ab\033[31m\033]8;;https://example.com\a\xe7\x95\x8c"
           "e\xcc\x81\033]8;;\a");
    esc_terminal_resize(t, 3, 5);
    row_is(t, 0, "ab ");
    row_is(t, 1,
           "\xe7\x95\x8c"
           "e\xcc\x81");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 0)->width, 2);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 1)->width, 0);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 0)->attrs.fg, 0xcd0000ffu);
    ASSERT_STR_EQ(esc_terminal_hit_test_uri(t, 1, 1), "https://example.com");
    esc_terminal_resize(t, 8, 5);
    row_is(t, 0,
           "ab\xe7\x95\x8c"
           "e\xcc\x81   ");
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_selection_extend(t, 0, 4);
    char *text = esc_terminal_selection_text(t);
    ASSERT_STR_EQ(text, "ab\xe7\x95\x8c"
                        "e\xcc\x81");
    esc_string_free(text);
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, original_wide_padding_does_not_become_a_space) {
    esc_terminal *t = make_term(3, 3, 20);
    put(t, "ab\xe7\x95\x8c");
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_selection_extend(t, 1, 1);
    char *text = esc_terminal_selection_text(t);
    ASSERT_STR_EQ(text, "ab\xe7\x95\x8c");
    esc_string_free(text);
    esc_terminal_resize(t, 8, 3);
    row_is(t, 0, "ab\xe7\x95\x8c    ");
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, one_column_retains_wide_cluster) {
    esc_terminal *t = make_term(4, 4, 20);
    put(t, "a\xe7\x95\x8c"
           "b");
    esc_terminal_resize(t, 1, 4);
    row_is(t, 1, "\xe7\x95\x8c");
    esc_terminal_resize(t, 4, 4);
    row_is(t, 0,
           "a\xe7\x95\x8c"
           "b");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 1)->width, 2);
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, history_and_live_screen_form_one_logical_line) {
    esc_terminal *t = make_term(4, 2, 20);
    put(t, "abcdefghijkl");
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 1);
    esc_terminal_resize(t, 12, 2);
    row_is(t, 0, "abcdefghijkl");
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 0);
    esc_terminal_resize(t, 3, 2);
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 2);
    ASSERT_EQ_INT(esc_buffer_scrollback_at(t->buf, 0)->cells[0].codepoint, 'a');
    row_is(t, 0, "ghi");
    row_is(t, 1, "jkl");
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, viewport_anchor_and_bounded_history) {
    esc_terminal *t = make_term(8, 2, 3);
    put(t, "AAAAAAAA\r\nBBBBBBBB\r\nCCCCCCCC\r\nDDDDDDDD");
    esc_terminal_scroll_to(t, 1);
    esc_terminal_resize(t, 4, 2);
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 3);
    ASSERT_TRUE(esc_terminal_scroll_offset(t) > 0);
    const esc_line *view = esc_buffer_view_line(t->buf, 0);
    ASSERT_EQ_INT(view->cols, 4);
    esc_terminal_resize(t, 8, 2);
    ASSERT_TRUE(esc_terminal_scroll_offset(t) <= esc_terminal_scroll_max(t));
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, height_shrink_archives_and_growth_pulls_history) {
    esc_terminal *t = make_term(4, 4, 20);
    put(t, "a\r\nb\r\nc\r\nd");
    esc_terminal_resize(t, 4, 2);
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 2);
    row_is(t, 0, "c   ");
    row_is(t, 1, "d   ");
    esc_terminal_resize(t, 4, 4);
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 0);
    row_is(t, 0, "a   ");
    row_is(t, 3, "d   ");
    ASSERT_EQ_INT(t->cursor.row, 3);
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, cursor_in_edited_line_and_saved_cursor) {
    esc_terminal *t = make_term(8, 4, 20);
    put(t, "abcdefghijkl\033[2;3H\0337\033[1;3H");
    esc_terminal_resize(t, 4, 4);
    ASSERT_EQ_INT(t->cursor.row, 0);
    ASSERT_EQ_INT(t->cursor.col, 2);
    put(t, "X\0338Y");
    row_is(t, 0, "abXd");
    row_is(t, 2, "ijYl");
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, resize_invalidates_old_grapheme_location) {
    esc_terminal *t = make_term(8, 4, 20);
    put(t, "abcde");
    esc_terminal_resize(t, 3, 4);
    put(t, "\xcc\x81");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 2)->codepoint, 0x301);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 2)->grapheme_len, 1);
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, alternate_grid_crops_primary_reflows_on_return) {
    esc_terminal *t = make_term(8, 4, 20);
    put(t, "abcdefghijkl\033[?1049hABCDEFGH");
    esc_terminal_resize(t, 4, 4);
    row_is(t, 0, "ABCD");
    row_is(t, 1, "    ");
    put(t, "\033[?1049l");
    row_is(t, 0, "abcd");
    row_is(t, 1, "efgh");
    row_is(t, 2, "ijkl");
    ASSERT_TRUE(t->wrap_pending);
    esc_terminal_destroy(t);
}
ESC_TEST(reflow, every_allocation_failure_is_transactional) {
    bool succeeded = false;
    for (size_t fail = 0; fail < 32; ++fail) {
        esc_terminal *t = make_term(4, 2, 3);
        put(t, "abcdefghijkl");
        esc_terminal_scroll_to(t, 1);
        esc_buffer_set_memory_failure(t->buf, fail);
        esc_terminal_resize(t, 2, 2);
        if (esc_terminal_cols(t) == 2) {
            succeeded = true;
            row_is(t, 0, "ij");
            row_is(t, 1, "kl");
        } else {
            ASSERT_EQ_INT(esc_terminal_cols(t), 4);
            ASSERT_EQ_INT(esc_terminal_scroll_max(t), 1);
            ASSERT_EQ_INT(esc_terminal_scroll_offset(t), 1);
            ASSERT_EQ_INT(t->cursor.row, 1);
            ASSERT_EQ_INT(t->cursor.col, 3);
            ASSERT_TRUE(t->wrap_pending);
            row_is(t, 0, "efgh");
            row_is(t, 1, "ijkl");
            esc_buffer_set_memory_failure(t->buf, SIZE_MAX);
            ASSERT_EQ_INT(esc_buffer_scrollback_at(t->buf, 0)->cells[0].codepoint, 'a');
        }
        esc_terminal_destroy(t);
        if (succeeded)
            break;
    }
    ASSERT_TRUE(succeeded);
}

ESC_TEST(reflow, erased_foreground_only_blanks_do_not_push_text_into_history) {
    esc_terminal *t = make_term(8, 4, 20);
    put(t, "\033[31m\033[2Jabcde");
    esc_terminal_resize(t, 3, 4);
    row_is(t, 0, "abc");
    row_is(t, 1, "de ");
    ASSERT_EQ_INT(t->cursor.row, 1);
    ASSERT_EQ_INT(t->cursor.col, 2);
    ASSERT_EQ_INT(esc_terminal_scroll_max(t), 0);
    esc_terminal_destroy(t);
}
