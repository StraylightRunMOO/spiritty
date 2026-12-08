#include "escapade/escapade.hpp"
#include <cassert>
#include <utility>
int main() {
    int calls = 0;
    escapade::Terminal moved;
    assert(moved.valid());
    {
        escapade::Terminal original;
        assert(original.valid());
        original.on_event([&](const esc_event &) { ++calls; });
        moved = std::move(original);
    }
    assert(moved.valid());
    esc_terminal_send_key(moved.raw(), "x", 1);
    assert(calls == 1);
    escapade::Terminal constructed(std::move(moved));
    esc_terminal_send_key(constructed.raw(), "x", 1);
    assert(calls == 2);
#ifdef ESC_HAVE_FONTS
    escapade::FontSet fonts;
    assert(fonts.valid());
    constructed.fonts(fonts);
    assert(fonts.size(16, 2));
#endif
    constructed.write("Hello");
    return 0;
}
