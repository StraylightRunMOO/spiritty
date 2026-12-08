#include "escapade/escapade_chx_retained.h"
int main() {
    esc_chx_config c{};
    c.features=ESC_CHX_BINARY;c.max_cells=1;c.max_frame=256;c.max_styles=1;
    c.max_record=64;c.max_width=1;c.max_height=1;c.glyph_bytes=16;
    uint8_t hello[ESC_CHX_HELLO_BYTES];
    if(esc_chx_offer(&c,hello)!=ESC_CHX_OK)return 1;
    esc_chx *s=nullptr;
    if(esc_chx_create(&c,hello,ESC_CHX_MODE_BINARY,&s)!=ESC_CHX_OK)return 2;
    esc_chx_retained *p=esc_chx_retained_create(s);
    if(!p){esc_chx_destroy(s);return 3;}
    esc_chx_retained_destroy(p);esc_chx_destroy(s);return 0;
}
