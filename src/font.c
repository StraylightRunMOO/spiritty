#include "font_internal.h"
#include "fonts_embed.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool esc_font_size_valid(float size, float scale) {
    return isfinite(size) && isfinite(scale) && size >= 1 && size <= 512 && scale >= 0.25f &&
           scale <= 8 && size * scale <= 1024;
}
static void esc_font_update_metrics(esc_font_set *f) {
    f->width = ceilf(f->size * f->scale * 0.6f);
    f->height = ceilf(f->size * f->scale * 1.3f);
    f->baseline = ceilf(f->size * f->scale);
    if (f->count) {
        FT_Face face = f->faces[0].face;
        f->width = ceilf((float)face->size->metrics.max_advance / 64);
        f->height = ceilf((float)face->size->metrics.height / 64);
        f->baseline = ceilf((float)face->size->metrics.ascender / 64);
    }
    ++f->generation;
}
esc_font_set *esc_font_set_create(float size, float scale) {
    if (!esc_font_size_valid(size, scale))
        return NULL;
    esc_font_set *f = calloc(1, sizeof *f);
    if (!f)
        return NULL;
    if (FT_Init_FreeType(&f->library)) {
        free(f);
        return NULL;
    }
    f->refs = 1;
    f->size = size;
    f->scale = scale;
    esc_font_update_metrics(f);
    return f;
}
esc_font_set *esc_font_set_retain(esc_font_set *f) {
    if (f)
        ++f->refs;
    return f;
}
void esc_font_set_destroy(esc_font_set *f) {
    if (!f || --f->refs)
        return;
    for (unsigned i = 0; i < f->count; ++i) {
        hb_font_destroy(f->faces[i].hb);
        FT_Done_Face(f->faces[i].face);
        free(f->faces[i].bytes);
    }
    FT_Done_FreeType(f->library);
    free(f);
}
bool esc_font_set_add(esc_font_set *f, const uint8_t *bytes, size_t len, esc_font_style style) {
    if (!f || !bytes || !len || len > LONG_MAX || f->count >= ESC_FONT_FACES || style < 0 ||
        style > 3)
        return false;
    FT_F26Dot6 char_size = (FT_F26Dot6)lroundf(f->size * f->scale * 64);
    esc_font_face face = {0};
    uint8_t *copied = malloc(len);
    if (!copied)
        return false;
    memcpy(copied, bytes, len);
    face.len = len;
    face.style = style;
    if (FT_New_Memory_Face(f->library, copied, (FT_Long)len, 0, &face.face)) {
        free(copied);
        return false;
    }
    if (FT_Set_Char_Size(face.face, 0, char_size, 72, 72)) {
        FT_Done_Face(face.face);
        free(copied);
        return false;
    }
    face.hb = hb_ft_font_create_referenced(face.face);
    if (!face.hb) {
        FT_Done_Face(face.face);
        free(copied);
        return false;
    }
    face.bytes = copied;
    hb_ft_font_set_load_flags(face.hb, FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL);
    f->faces[f->count++] = face;
    esc_font_update_metrics(f);
    return true;
}
bool esc_font_set_size(esc_font_set *f, float size, float scale) {
    if (!f || !esc_font_size_valid(size, scale))
        return false;
    for (unsigned i = 0; i < f->count; ++i) {
        if (FT_Set_Char_Size(f->faces[i].face, 0, (FT_F26Dot6)lroundf(size * scale * 64), 72, 72)) {
            for (unsigned j = 0; j < i; ++j) {
                (void)FT_Set_Char_Size(f->faces[j].face, 0,
                                       (FT_F26Dot6)lroundf(f->size * f->scale * 64), 72, 72);
                hb_ft_font_changed(f->faces[j].hb);
            }
            return false;
        }
        hb_ft_font_changed(f->faces[i].hb);
    }
    f->size = size;
    f->scale = scale;
    esc_font_update_metrics(f);
    return true;
}
void esc_font_set_metrics(const esc_font_set *f, float *w, float *h, float *b) {
    if (w)
        *w = f ? f->width : 0;
    if (h)
        *h = f ? f->height : 0;
    if (b)
        *b = f ? f->baseline : 0;
}
esc_font_set *esc_font_set_default(float size, float scale) {
    esc_font_set *f = esc_font_set_create(size, scale);
    if (!f)
        return NULL;
    const uint8_t *data[] = {esc_font_data_0, esc_font_data_1, esc_font_data_2, esc_font_data_3};
    const size_t sizes[] = {sizeof esc_font_data_0, sizeof esc_font_data_1, sizeof esc_font_data_2,
                            sizeof esc_font_data_3};
    for (unsigned i = 0; i < 4; ++i)
        if (!esc_font_set_add(f, data[i], sizes[i], (esc_font_style)i)) {
            esc_font_set_destroy(f);
            return NULL;
        }
    return f;
}
unsigned esc_font_choose(esc_font_set *f, const esc_cell *cell) {
    esc_font_style style = (esc_font_style)(((cell->attrs.flags & ESC_ATTR_BOLD) ? 1 : 0) |
                                            ((cell->attrs.flags & ESC_ATTR_ITALIC) ? 2 : 0));
    for (unsigned pass = 0; pass < 2; ++pass)
        for (unsigned i = 0; i < f->count; ++i) {
            if (f->faces[i].style != (pass ? ESC_FONT_REGULAR : style))
                continue;
            bool covered = FT_Get_Char_Index(f->faces[i].face, cell->codepoint) != 0;
            for (unsigned j = 1; j < cell->grapheme_len && covered; ++j) {
                uint32_t cp = cell->combining[j - 1];
                if (cp != 0x200d && !(cp >= 0xfe00 && cp <= 0xfe0f) &&
                    !FT_Get_Char_Index(f->faces[i].face, cp))
                    covered = false;
            }
            if (covered)
                return i;
        }
    /* Keep requested style for the visible .notdef replacement. */
    for (unsigned i = 0; i < f->count; ++i)
        if (f->faces[i].style == style)
            return i;
    return 0;
}
uint64_t esc_font_set_generation(const esc_font_set *f) { return f ? f->generation : 0; }
