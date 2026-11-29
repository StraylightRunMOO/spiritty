/*
 * embind.cpp — JavaScript/TypeScript bindings for the ESCapade C ABI.
 *
 * This is the only C++ translation unit in the WASM build. Everything it
 * does is wrap C functions in escapade.h with Embind machinery so the TS
 * wrapper in ts/src/escapade.ts can drive them.
 *
 * Build flags (set in bindings/CMakeLists.txt):
 *   -sMODULARIZE=1 -sEXPORT_ES6=1 -sUSE_WEBGL2=1
 *   -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0 -O3 -flto
 *   --emit-tsd escapade.d.ts
 *
 * Design notes:
 *  - esc_options is a `value_object` — TS passes a plain object; Embind
 *    copies fields by name into the C struct.
 *  - esc_terminal is wrapped in a `EscTerminalHandle` RAII class so the
 *    JS GC reaping the handle calls esc_terminal_destroy automatically.
 *  - esc_terminal_write takes a Uint8Array via emscripten::val to avoid an
 *    extra JS-side malloc/free trip per chunk.
 *  - The renderer is created in-WASM (esc_renderer_webgl_create) and
 *    attached internally — TS never holds a renderer handle directly.
 */

#include <emscripten/bind.h>
#include <emscripten/val.h>
#include <cstdint>
#include <cstring>
#include <string>

#include "escapade/escapade.h"
#include "escapade/escapade_renderer.h"

using emscripten::class_;
using emscripten::val;
using emscripten::value_object;
using emscripten::function;
using emscripten::register_vector;

namespace {

/* RAII handle that owns a terminal + its WebGL renderer. JS keeps a
 * reference; when the JS object is collected, ~EscTerminalHandle runs and
 * tears the C objects down in the right order. */
class EscTerminalHandle {
public:
    explicit EscTerminalHandle(const esc_options& opts)
        : term_(esc_terminal_create(&opts))
        , renderer_(nullptr)
    {
        if (term_) {
            renderer_ = esc_renderer_webgl_create();
            if (renderer_) {
                esc_terminal_attach_renderer(term_, renderer_);
            }
        }
    }

    EscTerminalHandle(const EscTerminalHandle&)            = delete;
    EscTerminalHandle& operator=(const EscTerminalHandle&) = delete;

    ~EscTerminalHandle() {
        /* Detach before destroying renderer so the terminal's pointer
         * is cleared before we free the renderer's storage. */
        if (term_) {
            esc_terminal_attach_renderer(term_, nullptr);
        }
        if (renderer_) {
            esc_renderer_webgl_destroy(renderer_);
            renderer_ = nullptr;
        }
        if (term_) {
            esc_terminal_destroy(term_);
            term_ = nullptr;
        }
    }

    bool valid() const { return term_ != nullptr; }

    /* ---- I/O & state ---- */

    void write(val data) {
        /* `data` is a Uint8Array. Vector<uint8_t> is the cheapest copy
         * that Embind exposes; for hot paths consumers can use writeRaw
         * with a byte offset + length into the WASM heap directly. */
        if (!term_) return;
        const auto bytes = emscripten::convertJSArrayToNumberVector<uint8_t>(data);
        esc_terminal_write(term_, bytes.data(), bytes.size());
    }

    /* Direct heap path: caller writes into Module.HEAPU8 themselves and
     * passes the (offset, length) pair. Zero-copy. */
    void writeHeap(uintptr_t offset, size_t len) {
        if (!term_) return;
        const uint8_t* base = reinterpret_cast<const uint8_t*>(offset);
        esc_terminal_write(term_, base, len);
    }

    void resize(int32_t cols, int32_t rows) {
        if (term_) esc_terminal_resize(term_, cols, rows);
    }

    void clear() { if (term_) esc_terminal_clear(term_); }
    void reset() { if (term_) esc_terminal_reset(term_); }

    void render() { if (term_) esc_terminal_render(term_); }

    void setTime(float seconds) {
        if (term_) esc_terminal_set_time(term_, seconds);
    }

    int32_t cols() const { return term_ ? esc_terminal_cols(term_) : 0; }
    int32_t rows() const { return term_ ? esc_terminal_rows(term_) : 0; }

    /* ---- Cursor ---- */

    void moveCursor(int32_t row, int32_t col) {
        if (term_) esc_terminal_move_cursor(term_, row, col);
    }

    val getCursor() const {
        int32_t r = 0, c = 0;
        if (term_) esc_terminal_get_cursor(term_, &r, &c);
        val out = val::object();
        out.set("row", r);
        out.set("col", c);
        return out;
    }

    /* ---- Selection ---- */

    void selectionBegin(int32_t row, int32_t col, int32_t mode) {
        if (term_) {
            esc_terminal_selection_begin(term_, row, col,
                                        static_cast<esc_sel_mode>(mode));
        }
    }
    void selectionExtend(int32_t row, int32_t col) {
        if (term_) esc_terminal_selection_extend(term_, row, col);
    }
    void selectionClear() {
        if (term_) esc_terminal_selection_clear(term_);
    }
    std::string selectionText() const {
        if (!term_) return {};
        char* raw = esc_terminal_selection_text(term_);
        if (!raw) return {};
        std::string out(raw);
        esc_string_free(raw);
        return out;
    }

    /* ---- Input forwarding ---- */

    void sendKey(const std::string& utf8) {
        if (term_) esc_terminal_send_key(term_, utf8.data(), utf8.size());
    }

    void sendMouse(int32_t row, int32_t col, int32_t button, bool pressed) {
        if (term_) esc_terminal_send_mouse(term_, row, col, button, pressed);
    }

    /* ---- Shader hot-swap ---- */

    bool setCustomShader(const std::string& glsl) {
        if (!term_) return false;
        /* Empty string from JS means "restore the default identity pass."
         * The C side reads a NULL pointer as that signal, so map it here
         * rather than asking every caller to pass null/undefined. */
        const char* arg = glsl.empty() ? nullptr : glsl.c_str();
        return esc_terminal_set_custom_shader(term_, arg);
    }

private:
    esc_terminal* term_;
    esc_renderer* renderer_;
};

/* esc_options has a NULL-defaulted const char* font_family and a
 * pointer+length palette pair. Embind value_object can't introspect raw
 * pointers, so we expose a flattened POD plus a small marshaller. */
struct EscOptionsJS {
    int32_t  cols             = 80;
    int32_t  rows             = 24;
    int32_t  scrollback_lines = 1000;
    int32_t  font_size        = 14;
    std::string font_family   = "monospace";
    uint32_t color_fg         = 0xE0E0E0FFu;
    uint32_t color_bg         = 0x101010FFu;
    uint32_t color_cursor     = 0xE0E0E0FFu;
    uint32_t color_selection  = 0x3060A0AAu;
    bool     gpu_acceleration = true;
    bool     cursor_blink     = true;
    int32_t  cursor_style     = 0;
    std::string custom_shader_path; /* "" → none */
};

EscTerminalHandle* createTerminal(const EscOptionsJS& js) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols              = js.cols;
    opts.rows              = js.rows;
    opts.scrollback_lines  = js.scrollback_lines;
    opts.font_size         = js.font_size;
    opts.font_family       = js.font_family.empty() ? nullptr : js.font_family.c_str();
    opts.color_fg          = js.color_fg;
    opts.color_bg          = js.color_bg;
    opts.color_cursor      = js.color_cursor;
    opts.color_selection   = js.color_selection;
    opts.gpu_acceleration  = js.gpu_acceleration;
    opts.cursor_blink      = js.cursor_blink;
    opts.cursor_style      = js.cursor_style;
    opts.custom_shader_path = js.custom_shader_path.empty()
                              ? nullptr : js.custom_shader_path.c_str();
    /* palette stays NULL → core uses built-in xterm 256-color. TS can
     * mutate the palette later via a dedicated API once we add one. */
    return new EscTerminalHandle(opts);
}

void destroyTerminal(EscTerminalHandle* h) { delete h; }

std::string version() { return std::string(esc_version()); }

} /* namespace */

EMSCRIPTEN_BINDINGS(escapade) {
    value_object<EscOptionsJS>("EscOptions")
        .field("cols",             &EscOptionsJS::cols)
        .field("rows",             &EscOptionsJS::rows)
        .field("scrollbackLines",  &EscOptionsJS::scrollback_lines)
        .field("fontSize",         &EscOptionsJS::font_size)
        .field("fontFamily",       &EscOptionsJS::font_family)
        .field("colorFg",          &EscOptionsJS::color_fg)
        .field("colorBg",          &EscOptionsJS::color_bg)
        .field("colorCursor",      &EscOptionsJS::color_cursor)
        .field("colorSelection",   &EscOptionsJS::color_selection)
        .field("gpuAcceleration",  &EscOptionsJS::gpu_acceleration)
        .field("cursorBlink",      &EscOptionsJS::cursor_blink)
        .field("cursorStyle",      &EscOptionsJS::cursor_style)
        .field("customShaderPath", &EscOptionsJS::custom_shader_path);

    class_<EscTerminalHandle>("EscTerminal")
        .function("valid",          &EscTerminalHandle::valid)
        .function("write",          &EscTerminalHandle::write)
        .function("writeHeap",      &EscTerminalHandle::writeHeap)
        .function("resize",         &EscTerminalHandle::resize)
        .function("clear",          &EscTerminalHandle::clear)
        .function("reset",          &EscTerminalHandle::reset)
        .function("render",         &EscTerminalHandle::render)
        .function("setTime",        &EscTerminalHandle::setTime)
        .function("cols",           &EscTerminalHandle::cols)
        .function("rows",           &EscTerminalHandle::rows)
        .function("moveCursor",     &EscTerminalHandle::moveCursor)
        .function("getCursor",      &EscTerminalHandle::getCursor)
        .function("selectionBegin", &EscTerminalHandle::selectionBegin)
        .function("selectionExtend",&EscTerminalHandle::selectionExtend)
        .function("selectionClear", &EscTerminalHandle::selectionClear)
        .function("selectionText",  &EscTerminalHandle::selectionText)
        .function("sendKey",        &EscTerminalHandle::sendKey)
        .function("sendMouse",      &EscTerminalHandle::sendMouse)
        .function("setCustomShader",&EscTerminalHandle::setCustomShader);

    function("createTerminal",  &createTerminal, emscripten::allow_raw_pointers());
    function("destroyTerminal", &destroyTerminal, emscripten::allow_raw_pointers());
    function("version",         &version);
}
