#include "internal.h"
#include "test_framework.h"
#include "text.h"
#include <math.h>
static esc_terminal *font_term(const char *text) {
    esc_options o;
    esc_options_default(&o);
    o.cols = 40;
    o.rows = 2;
    o.scrollback_lines = 0;
    esc_terminal *t = esc_terminal_create(&o);
    esc_terminal_write(t, (const uint8_t *)text, strlen(text));
    return t;
}
static esc_cell_batch batch_of(esc_terminal *t, esc_cell *cells) {
    int cols = esc_terminal_cols(t), rows = esc_terminal_rows(t);
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            cells[r * cols + c] = *esc_terminal_cell_at(t, r, c);
    esc_cell_batch b = {0};
    b.cells = cells;
    b.cols = cols;
    b.rows = rows;
    b.cell_count = (size_t)rows * (size_t)cols;
    return b;
}
ESC_TEST(font, invalid_sizes_rejected) {
    ASSERT_TRUE(esc_font_set_create(0, 1) == NULL);
    ASSERT_TRUE(esc_font_set_create(NAN, 1) == NULL);
    ASSERT_TRUE(esc_font_set_create(14, INFINITY) == NULL);
    ASSERT_TRUE(esc_font_set_create(512, 8) == NULL);
}
ESC_TEST(font, default_metrics) {
    esc_font_set *f = esc_font_set_default(14, 1);
    ASSERT_TRUE(f);
    float w, h, b;
    esc_font_set_metrics(f, &w, &h, &b);
    ASSERT_GT(w, 0);
    ASSERT_GT(h, b);
    ASSERT_GT(b, 0);
    esc_font_set_destroy(f);
}
ESC_TEST(font, dpi_metrics_scale) {
    esc_font_set *f = esc_font_set_default(14, 1);
    float w, h, w2, h2;
    esc_font_set_metrics(f, &w, &h, NULL);
    ASSERT_TRUE(esc_font_set_size(f, 14, 2));
    esc_font_set_metrics(f, &w2, &h2, NULL);
    ASSERT_GE(w2, w * 1.8f);
    ASSERT_GE(h2, h * 1.8f);
    esc_font_set_destroy(f);
}
ESC_TEST(font, invalid_face_bytes) {
    esc_font_set *f = esc_font_set_create(14, 1);
    ASSERT_FALSE(esc_font_set_add(f, (const uint8_t *)"bad", 3, ESC_FONT_REGULAR));
    esc_font_set_destroy(f);
}
ESC_TEST(font, retained_lifetime) {
    esc_font_set *f = esc_font_set_default(14, 1);
    esc_font_set *retained = esc_font_set_retain(f);
    esc_font_set_destroy(f);
    float w;
    esc_font_set_metrics(retained, &w, NULL, NULL);
    ASSERT_GT(w, 0);
    esc_font_set_destroy(retained);
}
ESC_TEST(font, terminal_retains_configuration) {
    esc_terminal *t = font_term("a");
    esc_font_set *f = esc_font_set_default(14, 1);
    esc_terminal_set_fonts(t, f);
    esc_font_set_destroy(f);
    ASSERT_TRUE(t->fonts);
    esc_terminal_destroy(t);
}
ESC_TEST(font, atlas_bounds_validation) {
    ASSERT_TRUE(esc_text_create(NULL, 10) == NULL);
    ASSERT_TRUE(esc_text_create(NULL, 8192) == NULL);
}
ESC_TEST(font, grayscale_antialiasing) {
    esc_terminal *t = font_term("Ag");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 256);
    size_t n;
    ASSERT_TRUE(esc_text_prepare(text, &b, 9, 18, &n));
    ASSERT_EQ_INT(n, 2);
    int w, h, first, rows;
    const uint8_t *pixels = esc_text_atlas(text, &w, &h, &first, &rows);
    bool gray = false;
    for (int i = 0; i < w * h; ++i)
        if (pixels[i] > 0 && pixels[i] < 255)
            gray = true;
    ASSERT_TRUE(gray);
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, unchanged_screen_reuses_shaping) {
    esc_terminal *t = font_term("unchanged");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 256);
    size_t n;
    esc_text_prepare(text, &b, 9, 18, &n);
    uint64_t shapes = esc_text_shape_count(text);
    esc_text_prepare(text, &b, 9, 18, &n);
    ASSERT_EQ_INT(esc_text_shape_count(text), shapes);
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, unchanged_atlas_has_no_upload) {
    esc_terminal *t = font_term("abc");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 256);
    size_t n;
    esc_text_prepare(text, &b, 9, 18, &n);
    int w, h, first, rows;
    esc_text_atlas(text, &w, &h, &first, &rows);
    esc_text_prepare(text, &b, 9, 18, &n);
    esc_text_atlas(text, &w, &h, &first, &rows);
    ASSERT_EQ_INT(rows, 0);
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, styles_produce_distinct_glyphs) {
    esc_terminal *t = font_term("a\033[1ma\033[3ma\033[22ma");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 256);
    size_t n;
    const esc_text_instance *out = esc_text_prepare(text, &b, 9, 18, &n);
    ASSERT_EQ_INT(n, 4);
#ifdef ESC_LITE_REGULAR_ONLY
    ASSERT_TRUE(out[0].atlas_x == out[1].atlas_x && out[0].atlas_y == out[1].atlas_y);
    ASSERT_TRUE(out[1].atlas_x == out[2].atlas_x && out[1].atlas_y == out[2].atlas_y);
#else
    ASSERT_TRUE(out[0].atlas_x != out[1].atlas_x || out[0].atlas_y != out[1].atlas_y);
    ASSERT_TRUE(out[1].atlas_x != out[2].atlas_x || out[1].atlas_y != out[2].atlas_y);
#endif
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, font_change_invalidates_cache) {
    esc_terminal *t = font_term("abc");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_font_set *f = esc_font_set_default(14, 1);
    b.fonts = f;
    esc_text *text = esc_text_create(f, 256);
    size_t n;
    esc_text_prepare(text, &b, 9, 18, &n);
    uint64_t gen = esc_text_generation(text);
    esc_font_set_size(f, 18, 2);
    esc_text_prepare(text, &b, 18, 36, &n);
    ASSERT_GT(esc_text_generation(text), gen);
    esc_text_destroy(text);
    esc_font_set_destroy(f);
    esc_terminal_destroy(t);
}
ESC_TEST(font, ligatures_disabled_by_default) {
    esc_terminal *t = font_term("ffi");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 256);
    size_t n;
    esc_text_prepare(text, &b, 9, 18, &n);
    ASSERT_EQ_INT(n, 3);
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, missing_coverage_visible) {
    esc_terminal *t = font_term("\xf4\x8f\xbf\xbf");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 256);
    size_t n;
    const esc_text_instance *out = esc_text_prepare(text, &b, 9, 18, &n);
    ASSERT_EQ_INT(n, 1);
    ASSERT_GT(out[0].glyph_w, 0);
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, atlas_exhaustion_keeps_uv_valid) {
    esc_terminal *t = font_term("!@#$%^&*()ABCDEFGHIJKLMnopqrstuvwxyz12345");
    esc_cell cells[80];
    esc_cell_batch b = batch_of(t, cells);
    esc_text *text = esc_text_create(NULL, 64);
    for (int k = 0; k < 3; ++k) {
        size_t n;
        const esc_text_instance *out = esc_text_prepare(text, &b, 9, 18, &n);
        for (size_t i = 0; i < n; ++i) {
            ASSERT_GE(out[i].atlas_x, 0);
            ASSERT_LE(out[i].atlas_x + out[i].atlas_w, 64);
            ASSERT_LE(out[i].atlas_y + out[i].atlas_h, 64);
        }
    }
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
#ifndef ESC_FONT_LITE
static bool add_fixture(esc_font_set *fonts, const char *name) {
    char path[1024];
    snprintf(path, sizeof path, "%s/test/fonts/%s", ESC_SOURCE_DIR, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    fseek(file, 0, SEEK_END);
    long len = ftell(file);
    rewind(file);
    uint8_t *bytes = malloc((size_t)len);
    bool ok = bytes && fread(bytes, 1, (size_t)len, file) == (size_t)len &&
              esc_font_set_add(fonts, bytes, (size_t)len, ESC_FONT_REGULAR);
    free(bytes);
    fclose(file);
    return ok;
}
ESC_TEST(font, copied_ordered_fallback_faces) {
    esc_font_set *fonts = esc_font_set_default(14, 1);
    ASSERT_TRUE(add_fixture(fonts, "ArabicFixture.ttf"));
    ASSERT_TRUE(add_fixture(fonts, "CJKFixture.otf"));
    esc_terminal *t = font_term("\xe7\x95\x8c \xd8\xb3\xd9\x84\xd8\xa7\xd9\x85");
    esc_cell cells[80];
    esc_cell_batch batch = batch_of(t, cells);
    batch.fonts = fonts;
    esc_text *text = esc_text_create(fonts, 256);
    esc_font_set_destroy(fonts);
    size_t n;
    const esc_text_instance *out = esc_text_prepare(text, &batch, 8, 18, &n);
    ASSERT_GE(n, 4);
    ASSERT_GT(out[0].glyph_w, 0);
    ASSERT_GT(out[0].atlas_x, 1);
    esc_text_destroy(text);
    esc_terminal_destroy(t);
}
ESC_TEST(font, rtl_shaping_stays_inside_written_columns) {
    esc_font_set *fonts = esc_font_set_default(14, 1);
    ASSERT_TRUE(add_fixture(fonts, "ArabicFixture.ttf"));
    esc_terminal *t = font_term("prefix \xd8\xb3\xd9\x84\xd8\xa7\xd9\x85");
    esc_cell cells[80];
    esc_cell_batch batch = batch_of(t, cells);
    batch.fonts = fonts;
    esc_text *text = esc_text_create(fonts, 256);
    size_t n;
    const esc_text_instance *out = esc_text_prepare(text, &batch, 8, 18, &n);
    ASSERT_EQ_INT(n, 9); /* six Latin glyphs and three contextual Arabic glyphs */
    for (size_t i = 6; i < n; ++i) {
        ASSERT_GE(out[i].grid_x, 7);
        ASSERT_LT(out[i].grid_x, 11);
    }
    ASSERT_EQ_INT(out[6].grid_x, 7);
    esc_text_destroy(text);
    esc_font_set_destroy(fonts);
    esc_terminal_destroy(t);
}

#endif /* contextual/fallback face tests require FULL */
