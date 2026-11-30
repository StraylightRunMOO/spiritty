#include "internal.h"
#include "test_framework.h"
#include <limits.h>
static esc_terminal *make(void) {
    esc_options o;
    esc_options_default(&o);
    o.cols = 8;
    o.rows = 4;
    o.scrollback_lines = 8;
    return esc_terminal_create(&o);
}
static void feed(esc_terminal *t, const char *s) {
    esc_terminal_write(t, (const uint8_t *)s, strlen(s));
}
typedef struct {
    char bytes[1024], clipboard[128];
    size_t length;
    int requests;
} capture;
static void event(const esc_event *e, void *user) {
    capture *c = user;
    if (e->kind == ESC_EV_DATA && c->length + e->as.data.len < sizeof c->bytes) {
        memcpy(c->bytes + c->length, e->as.data.bytes, e->as.data.len);
        c->length += e->as.data.len;
        c->bytes[c->length] = 0;
    }
    if (e->kind == ESC_EV_CLIPBOARD && e->as.clipboard.len < sizeof c->clipboard) {
        memcpy(c->clipboard, e->as.clipboard.text, e->as.clipboard.len);
        c->clipboard[e->as.clipboard.len] = 0;
        ++c->requests;
    }
}
ESC_TEST(remote_merge, top_anchored_region_archives_and_keeps_status) {
    esc_terminal *t = make();
    feed(t, "A\r\nB\r\nC\r\nSTATUS\033[1;3r\033[3;1H\n");
    ASSERT_EQ_INT(esc_buffer_scrollback_size(t->buf), 1);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 3, 0)->codepoint, 'S');
    ASSERT_EQ_INT(esc_buffer_scrollback_at(t->buf, 0)->cells[0].codepoint, 'A');
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, interior_region_does_not_archive) {
    esc_terminal *t = make();
    feed(t, "A\r\nB\r\nC\r\nD\033[2;3r\033[3;1H\n");
    ASSERT_EQ_INT(esc_buffer_scrollback_size(t->buf), 0);
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'A');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 3, 0)->codepoint, 'D');
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, reverse_index_stays_within_region) {
    esc_terminal *t = make();
    feed(t, "A\r\nB\r\nC\r\nD\033[2;3r\033[2;1H\033M");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'A');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 0)->codepoint, ' ');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 2, 0)->codepoint, 'B');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 3, 0)->codepoint, 'D');
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, insert_line_preserves_region_footer) {
    esc_terminal *t = make();
    feed(t, "A\r\nB\r\nC\r\nD\033[1;3r\033[2;1H\033[L");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 3, 0)->codepoint, 'D');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 2, 0)->codepoint, 'B');
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, origin_mode_uses_region_coordinates) {
    esc_terminal *t = make();
    feed(t, "\033[2;3r\033[?6h\033[1;1HX\033[99;1HY");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 1, 0)->codepoint, 'X');
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 2, 0)->codepoint, 'Y');
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, scroll_view_and_copy_history) {
    esc_terminal *t = make();
    feed(t, "old\r\nnext\r\nthird\r\nfourth\r\nfifth");
    esc_terminal_scroll_to(t, 1);
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_NORMAL);
    esc_terminal_selection_extend(t, 0, 2);
    char *s = esc_terminal_selection_text(t);
    ASSERT_STR_EQ(s, "old");
    esc_string_free(s);
    esc_renderer *r = esc_renderer_null_create();
    esc_renderer_opts o = {0};
    r->vt->init(r->self, &o);
    esc_renderer_null_capture_cells(r, true);
    esc_terminal_attach_renderer(t, r);
    esc_terminal_render(t);
    ASSERT_EQ_INT(esc_renderer_null_captured_cells(r)[0].codepoint, 'o');
    esc_terminal_destroy(t);
    esc_renderer_null_destroy(r);
}
ESC_TEST(remote_merge, scroll_delta_saturates_without_overflow) {
    esc_terminal *t = make();
    feed(t, "1\r\n2\r\n3\r\n4\r\n5");
    esc_terminal_scroll_by(t, INT64_MAX);
    esc_terminal_scroll_by(t, INT64_MAX);
    ASSERT_EQ_INT(esc_terminal_scroll_offset(t), esc_terminal_scroll_max(t));
    esc_terminal_scroll_by(t, INT64_MIN);
    ASSERT_EQ_INT(esc_terminal_scroll_offset(t), 0);
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, osc_palette_and_reset) {
    esc_terminal *t = make();
    uint32_t original = esc_terminal_get_palette_entry(t, 1);
    feed(t, "\033]4;1;#123456\a\033[31mX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->attrs.fg, 0x123456ffu);
    feed(t, "\033]104;1\a");
    ASSERT_EQ_INT(esc_terminal_get_palette_entry(t, 1), original);
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, osc_numeric_overflow_recovers) {
    esc_terminal *t = make();
    feed(t, "\033]4;999999999999999999999;#fff\aX");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->codepoint, 'X');
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, default_color_api_updates_print_rendition) {
    esc_terminal *t = make();
    esc_terminal_set_color(t, ESC_COLOR_FG, 0x123456ffu);
    feed(t, "X");
    ASSERT_EQ_INT(esc_terminal_cell_at(t, 0, 0)->attrs.fg, 0x123456ffu);
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, bracketed_paste_and_escape_sanitization) {
    esc_terminal *t = make();
    capture c = {0};
    esc_terminal_set_event_cb(t, event, &c);
    feed(t, "\033[?2004h");
    esc_terminal_send_paste(t, "a\033b", 3);
    ASSERT_STR_EQ(c.bytes, "\033[200~ab\033[201~");
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, clipboard_set_and_query_policy) {
    esc_terminal *t = make();
    capture c = {0};
    esc_terminal_set_event_cb(t, event, &c);
    feed(t, "\033]52;c;aGVsbG8=\a");
    ASSERT_STR_EQ(c.clipboard, "hello");
    ASSERT_EQ_INT(c.requests, 1);
    feed(t, "\033]52;c;?\a\033]52;c;@bad\a");
    ASSERT_EQ_INT(c.requests, 1);
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, hyperlinks_copy_and_clear_on_overwrite) {
    esc_terminal *t = make();
    feed(t, "\033]8;;https://example.com\aAB\033]8;;\a");
    ASSERT_STR_EQ(esc_terminal_hit_test_uri(t, 0, 1), "https://example.com");
    feed(t, "\rX");
    ASSERT_TRUE(esc_terminal_hit_test_uri(t, 0, 0) == NULL);
    ASSERT_STR_EQ(esc_terminal_hit_test_uri(t, 0, 1), "https://example.com");
    esc_terminal_clear(t);
    ASSERT_TRUE(esc_terminal_hit_test_uri(t, 0, 1) == NULL);
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, hyperlink_cannot_retarget_old_cell_on_table_exhaustion) {
    esc_terminal *t = make();
    feed(t, "\033]8;;https://first\aA\033]8;;\a");
    for (int i = 0; i < 300; ++i) {
        char uri[64];
        snprintf(uri, sizeof uri, "https://example/%d", i);
        esc_terminal_uri_intern(t, uri, strlen(uri));
    }
    ASSERT_STR_EQ(esc_terminal_hit_test_uri(t, 0, 0), "https://first");
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, sgr_mouse_preserves_release_button) {
    esc_terminal *t = make();
    capture c = {0};
    esc_terminal_set_event_cb(t, event, &c);
    feed(t, "\033[?1000;1006h");
    esc_terminal_send_mouse(t, 1, 2, 2, true);
    esc_terminal_send_mouse(t, 1, 2, 2, false);
    ASSERT_STR_EQ(c.bytes, "\033[<2;3;2M\033[<2;3;2m");
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, disabled_mouse_produces_no_input) {
    esc_terminal *t = make();
    capture c = {0};
    esc_terminal_set_event_cb(t, event, &c);
    esc_terminal_send_mouse(t, 1, 2, 0, true);
    ASSERT_EQ_INT(c.length, 0);
    esc_terminal_destroy(t);
}
ESC_TEST(remote_merge, reset_clears_modes_and_region) {
    esc_terminal *t = make();
    feed(t, "\033[2;3r\033[?2004;1000h");
    esc_terminal_reset(t);
    ASSERT_FALSE(t->bracketed_paste);
    ASSERT_EQ_INT(esc_terminal_mouse_mode(t), 0);
    ASSERT_EQ_INT(esc_buffer_scroll_bot(t->buf), 3);
    esc_terminal_destroy(t);
}

ESC_TEST(remote_merge, malformed_public_mouse_and_uri_coordinates) {
    esc_terminal *t = make();
    capture c = {0};
    esc_terminal_set_event_cb(t, event, &c);
    feed(t, "\033[?1000;1006h");
    esc_terminal_send_mouse(t, 0, 0, INT32_MAX, true);
    ASSERT_EQ_INT(c.length, 0);
    feed(t, "1\r\n2\r\n3\r\n4\r\n5");
    esc_terminal_scroll_to(t, 1);
    ASSERT_TRUE(esc_terminal_hit_test_uri(t, INT32_MIN, 0) == NULL);
    ASSERT_TRUE(esc_terminal_hit_test_uri(t, 0, INT32_MAX) == NULL);
    esc_terminal_destroy(t);
}
