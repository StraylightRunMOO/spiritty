#include "internal.h"
#include "test_framework.h"
#include <limits.h>
static esc_terminal *term(int cols, int rows) {
    esc_options o;
    esc_options_default(&o);
    o.cols = cols;
    o.rows = rows;
    o.scrollback_lines = 4;
    return esc_terminal_create(&o);
}
static void write_text(esc_terminal *t, const char *s) {
    esc_terminal_write(t, (const uint8_t *)s, strlen(s));
}
static void selected(esc_terminal *t, int col, const char *expected) {
    esc_terminal_selection_begin(t, 0, col, ESC_SEL_NORMAL);
    char *s = esc_terminal_selection_text(t);
    ASSERT_STR_EQ(s, expected);
    esc_string_free(s);
}
ESC_TEST(release, row_alignment) {
    esc_buffer *b = esc_buffer_create(4, 17, 0);
    for (int r = 0; r < 4; ++r)
        ASSERT_EQ_INT((uintptr_t)esc_buffer_line(b, r)->cells % 64, 0);
    esc_buffer_destroy(b);
}
ESC_TEST(release, resize_failure_first_allocation) {
    esc_terminal *t = term(8, 3);
    write_text(t, "hello");
    esc_buffer_set_memory_failure(t->buf, 0);
    esc_terminal_resize(t, 30, 20);
    ASSERT_EQ_INT(esc_terminal_cols(t), 8);
    ASSERT_EQ_INT(t->opts.rows, 3);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'h');
    esc_terminal_destroy(t);
}
ESC_TEST(release, resize_failure_middle_row) {
    esc_terminal *t = term(8, 3);
    esc_buffer_set_memory_failure(t->buf, 2);
    esc_terminal_resize(t, 30, 20);
    ASSERT_EQ_INT(esc_terminal_cols(t), 8);
    ASSERT_EQ_INT(esc_terminal_rows(t), 3);
    esc_terminal_destroy(t);
}
ESC_TEST(release, resize_failure_does_not_emit) {
    esc_terminal *t = term(8, 3);
    esc_buffer_set_memory_failure(t->buf, 0);
    esc_terminal_resize(t, 20, 5);
    ASSERT_FALSE(t->wrap_pending);
    ASSERT_EQ_INT(t->opts.cols, 8);
    esc_terminal_destroy(t);
}
ESC_TEST(release, dimensions_overflow_rejected) {
    esc_options o;
    esc_options_default(&o);
    o.cols = INT_MAX;
    o.rows = INT_MAX;
    ASSERT_TRUE(esc_terminal_create(&o) == NULL);
}
ESC_TEST(release, excessive_history_rejected) {
    ASSERT_TRUE(esc_buffer_create(2, 2, INT_MAX) == NULL);
}
ESC_TEST(release, repeated_resize_independent_heaps) {
    esc_terminal *a = term(5, 2);
    esc_terminal *b = term(117, 5);
    for (int i = 0; i < 60; ++i) {
        write_text(a, "A\r\n");
        write_text(b, "B\r\n");
        esc_terminal_resize(a, 3 + i % 11, 2 + i % 3);
        esc_terminal_resize(b, 95 + i % 29, 3 + i % 4);
    }
    esc_terminal_destroy(a);
    write_text(b, "survives");
    esc_terminal_destroy(b);
}
ESC_TEST(release, history_preserves_attributes) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\033[31mred\r\n2\r\n3");
    const esc_line *line = esc_buffer_scrollback_at(t->buf, 0);
    ASSERT_TRUE(line);
    ASSERT_EQ_INT(line->cells[0].codepoint, 'r');
    ASSERT_EQ_INT(line->cells[0].attrs.fg, 0xcd0000ffu);
    esc_terminal_destroy(t);
}
ESC_TEST(release, history_preserves_graphemes) {
    esc_terminal *t = term(8, 2);
    write_text(t, "a\xcc\x81\r\n2\r\n3");
    const esc_line *line = esc_buffer_scrollback_at(t->buf, 0);
    char *s = esc_line_text_range(line, 0, 1);
    ASSERT_STR_EQ(s, "a\xcc\x81");
    free(s);
    esc_terminal_destroy(t);
}
ESC_TEST(release, history_evicts_oldest) {
    esc_terminal *t = term(4, 1);
    write_text(t, "0\r\n1\r\n2\r\n3\r\n4\r\n5\r\n6");
    ASSERT_EQ_INT(esc_buffer_scrollback_size(t->buf), 4);
    ASSERT_EQ_INT(esc_buffer_scrollback_at(t->buf, 0)->cells[0].codepoint, '2');
    esc_terminal_destroy(t);
}
ESC_TEST(release, history_disabled) {
    esc_buffer *b = esc_buffer_create(2, 4, 0);
    for (int i = 0; i < 30; ++i)
        esc_buffer_scroll_up(b, 1, (esc_cell_attrs){0});
    ASSERT_EQ_INT(esc_buffer_scrollback_size(b), 0);
    esc_buffer_destroy(b);
}
ESC_TEST(release, history_oom_keeps_screen) {
    esc_terminal *t = term(4, 1);
    esc_buffer_set_memory_failure(t->buf, 0);
    write_text(t, "a\r\nb");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'b');
    esc_terminal_destroy(t);
}
ESC_TEST(release, history_survives_width_change) {
    esc_terminal *t = term(8, 1);
    write_text(t, "abcdef\r\n");
    esc_terminal_resize(t, 3, 2);
    const esc_line *line = esc_buffer_scrollback_at(t->buf, 0);
    ASSERT_EQ_INT(line->cols, 3);
    ASSERT_EQ_INT(line->cells[2].codepoint, 'c');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 2)->codepoint, 'f');
    esc_terminal_destroy(t);
}
ESC_TEST(release, alternate_preserves_primary) {
    esc_terminal *t = term(10, 2);
    write_text(t, "primary\033[?1049hother\033[?1049l");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'p');
    ASSERT_FALSE(t->alternate_screen);
    esc_terminal_destroy(t);
}
ESC_TEST(release, alternate_has_no_history) {
    esc_terminal *t = term(5, 1);
    write_text(t, "\033[?1049ha\r\nb\r\nc");
    ASSERT_EQ_INT(esc_buffer_scrollback_size(t->buf), 0);
    esc_terminal_destroy(t);
}
ESC_TEST(release, alternate_repeated_enter_is_idempotent) {
    esc_terminal *t = term(8, 2);
    write_text(t, "p\033[?1049ha\033[?1049hb\033[?1049l");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'p');
    esc_terminal_destroy(t);
}
ESC_TEST(release, alternate_resize_then_leave) {
    esc_terminal *t = term(8, 2);
    write_text(t, "p\033[?1049h");
    esc_terminal_resize(t, 20, 5);
    write_text(t, "\033[?1049l");
    ASSERT_EQ_INT(esc_terminal_cols(t), 20);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'p');
    esc_terminal_destroy(t);
}
ESC_TEST(release, reset_leaves_alternate) {
    esc_terminal *t = term(8, 2);
    write_text(t, "p\033[?1049h");
    esc_terminal_reset(t);
    ASSERT_FALSE(t->alternate_screen);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, ' ');
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_continuation) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xe7\x95\x8c");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->width, 2);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 1)->width, 0);
    ASSERT_EQ_INT(t->cursor.col, 2);
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_selection_lead) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xe7\x95\x8c");
    selected(t, 0, "\xe7\x95\x8c");
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_selection_continuation) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xe7\x95\x8c");
    selected(t, 1, "\xe7\x95\x8c");
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_overwrite_tail_clears_head) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xe7\x95\x8c\033[1;2Hx");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, ' ');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 1)->codepoint, 'x');
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_overwrite_head_clears_tail) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xe7\x95\x8c\rX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 1)->width, 1);
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_right_edge_wraps) {
    esc_terminal *t = term(3, 2);
    write_text(t, "ab\xe7\x95\x8c");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 0)->width, 2);
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_narrow_terminal_replacement) {
    esc_terminal *t = term(1, 2);
    write_text(t, "\xe7\x95\x8c");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 0xfffd);
    esc_terminal_destroy(t);
}
ESC_TEST(release, wide_resize_truncation) {
    esc_terminal *t = term(4, 2);
    write_text(t, "ab\xe7\x95\x8c");
    esc_terminal_resize(t, 3, 2);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 2)->width, 1);
    esc_terminal_destroy(t);
}
ESC_TEST(release, combining_does_not_advance) {
    esc_terminal *t = term(8, 2);
    write_text(t, "e\xcc\x81");
    ASSERT_EQ_INT(t->cursor.col, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->grapheme_len, 2);
    esc_terminal_destroy(t);
}
ESC_TEST(release, combining_selection) {
    esc_terminal *t = term(8, 2);
    write_text(t, "e\xcc\x81");
    selected(t, 0, "e\xcc\x81");
    esc_terminal_destroy(t);
}
ESC_TEST(release, fragmented_combining) {
    esc_terminal *t = term(8, 2);
    write_text(t, "e\xcc");
    write_text(t, "\x81");
    selected(t, 0, "e\xcc\x81");
    esc_terminal_destroy(t);
}
ESC_TEST(release, cluster_limit_is_bounded) {
    esc_terminal *t = term(8, 2);
    write_text(t, "a");
    for (int i = 0; i < 100; ++i)
        write_text(t, "\xcc\x81");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->grapheme_len, 16);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->combining[14], 0xfffd);
    esc_terminal_destroy(t);
}
ESC_TEST(release, emoji_zwj_cluster) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->grapheme_len, 3);
    ASSERT_EQ_INT(t->cursor.col, 2);
    esc_terminal_destroy(t);
}
ESC_TEST(release, deferred_wrap_at_margin) {
    esc_terminal *t = term(3, 2);
    write_text(t, "abc");
    ASSERT_EQ_INT(t->cursor.row, 0);
    ASSERT_TRUE(t->wrap_pending);
    write_text(t, "d");
    ASSERT_EQ_INT(t->cursor.row, 1);
    esc_terminal_destroy(t);
}
ESC_TEST(release, cr_cancels_deferred_wrap) {
    esc_terminal *t = term(3, 2);
    write_text(t, "abc\rX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'X');
    esc_terminal_destroy(t);
}
ESC_TEST(release, logical_wrap_clipboard) {
    esc_terminal *t = term(3, 2);
    write_text(t, "abcdef");
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_selection_extend(t, 1, 2);
    char *s = esc_terminal_selection_text(t);
    ASSERT_STR_EQ(s, "abcdef");
    free(s);
    esc_terminal_destroy(t);
}
ESC_TEST(release, selection_bounds_clamped) {
    esc_terminal *t = term(8, 2);
    esc_terminal_selection_begin(t, INT_MIN, INT_MIN, ESC_SEL_NORMAL);
    esc_terminal_selection_extend(t, INT_MAX, INT_MAX);
    char *s = esc_terminal_selection_text(t);
    ASSERT_EQ_INT(strlen(s), 17);
    free(s);
    esc_terminal_destroy(t);
}
ESC_TEST(release, selection_none_inactive) {
    esc_terminal *t = term(8, 2);
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NONE);
    ASSERT_FALSE(esc_selmgr_active(t->selmgr));
    esc_terminal_destroy(t);
}
ESC_TEST(release, resize_clears_selection) {
    esc_terminal *t = term(8, 2);
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_resize(t, 4, 1);
    ASSERT_FALSE(esc_selmgr_active(t->selmgr));
    esc_terminal_destroy(t);
}
ESC_TEST(release, ansi_insert_mode) {
    esc_terminal *t = term(8, 2);
    write_text(t, "abc\r\033[4hX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 1)->codepoint, 'a');
    esc_terminal_destroy(t);
}
ESC_TEST(release, oversized_osc_number) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\033]99999999999999999999999999999999;x\aA");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'A');
    esc_terminal_destroy(t);
}
ESC_TEST(release, csi_cancel) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\033[999\030A");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'A');
    esc_terminal_destroy(t);
}
ESC_TEST(release, escape_restarts_csi) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\033[999\033[1;1HX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'X');
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_control_interrupt) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\xe2\nX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 0xfffd);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 1)->codepoint, 'X');
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_overlong_two) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xc0\xaf";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_overlong_three) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xe0\x80\xaf";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_surrogate) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xed\xa0\x80";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_out_of_range) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xf4\x90\x80\x80";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_stray_continuation) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\x80";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_invalid_lead) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xff";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_truncated_then_ascii) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xe2X";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 65533);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_max_valid_scalar) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xf4\x8f\xbf\xbf";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 1114111);
    esc_terminal_destroy(t);
}
ESC_TEST(release, utf8_fragment_four) {
    esc_terminal *t = term(8, 2);
    const char *bytes = "\xf0\x9f\x98\x80";
    for (size_t i = 0; i < strlen(bytes); ++i)
        esc_terminal_write(t, (const uint8_t *)bytes + i, 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 128512);
    esc_terminal_destroy(t);
}
ESC_TEST(release, copied_palette) {
    uint32_t colors[2] = {0x123456ff, 0xabcdef00};
    esc_options o;
    esc_options_default(&o);
    o.palette = colors;
    o.palette_len = 2;
    esc_terminal *t = esc_terminal_create(&o);
    colors[1] = 0;
    write_text(t, "\033[31mx");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->attrs.fg, 0xabcdef00);
    esc_terminal_destroy(t);
}
ESC_TEST(release, ris_restores_primary_and_visibility) {
    esc_terminal *t = term(8, 2);
    write_text(t, "p\033[?1049h\033[?25l\033c");
    ASSERT_FALSE(t->alternate_screen);
    ASSERT_TRUE(t->cursor_visible);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, ' ');
    esc_terminal_destroy(t);
}
ESC_TEST(release, reset_restores_default_colors) {
    esc_terminal *t = term(8, 2);
    write_text(t, "\033[31;44mx");
    esc_terminal_reset(t);
    write_text(t, "y");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->attrs.fg, t->opts.color_fg);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 0)->attrs.bg, t->opts.color_bg);
    esc_terminal_destroy(t);
}
ESC_TEST(release, clear_cancels_deferred_wrap) {
    esc_terminal *t = term(3, 2);
    write_text(t, "abc");
    esc_terminal_clear(t);
    write_text(t, "x");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'x');
    esc_terminal_destroy(t);
}

ESC_TEST(release, erase_display_preserves_cursor) {
    esc_terminal *t = term(10, 3);
    write_text(t, "hello\033[2;4H\033[2J");
    ASSERT_EQ_INT(t->cursor.row, 1);
    ASSERT_EQ_INT(t->cursor.col, 3);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, ' ');
    esc_terminal_destroy(t);
}
ESC_TEST(release, history_keeps_soft_wrap_metadata) {
    esc_terminal *t = term(3, 1);
    write_text(t, "abcd");
    ASSERT_TRUE(esc_buffer_scrollback_at(t->buf, 0)->wrapped);
    esc_terminal_destroy(t);
}
ESC_TEST(release, reverse_colors_and_selection_overlay) {
    esc_terminal *t = term(10, 3);
    write_text(t, "\033[31;7mA");
    esc_renderer *r = esc_renderer_null_create();
    esc_renderer_opts opts = {0};
    ASSERT_TRUE(r->vt->init(r->self, &opts));
    esc_renderer_null_capture_cells(r, true);
    esc_terminal_attach_renderer(t, r);
    esc_terminal_render(t);
    const esc_cell *cells = esc_renderer_null_captured_cells(r);
    ASSERT_EQ_INT(cells[0].attrs.bg, esc_terminal_cell_at(t, 0, 0)->attrs.fg);
    ASSERT_FALSE(cells[0].attrs.flags & ESC_ATTR_REVERSE);
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_render(t);
    cells = esc_renderer_null_captured_cells(r);
    ASSERT_EQ_INT(cells[0].attrs.bg, t->opts.color_selection);
    esc_terminal_destroy(t);
    esc_renderer_null_destroy(r);
}
