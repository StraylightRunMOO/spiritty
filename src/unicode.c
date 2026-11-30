#include "internal.h"
#include "utf8proc.h"
int esc_unicode_width(uint32_t cp) {
    return cp >= 0x1f1e6 && cp <= 0x1f1ff ? 2 : utf8proc_charwidth((int32_t)cp);
}
bool esc_unicode_break(uint32_t before, uint32_t after, int32_t *state) {
    return utf8proc_grapheme_break_stateful((int32_t)before, (int32_t)after, state);
}
