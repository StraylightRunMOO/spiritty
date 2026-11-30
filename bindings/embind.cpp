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
 *  - esc_terminal is wrapped in a `EscTerminalHandle` RAII class; the
 *    TypeScript wrapper explicitly deletes it during destroy().
 *  - esc_terminal_write takes a Uint8Array via emscripten::val to avoid an
 *    extra JS-side malloc/free trip per chunk.
 *  - The renderer is created in-WASM (esc_renderer_webgl_create) and
 *    attached internally — TS never holds a renderer handle directly.
 */

#include <emscripten/bind.h>
#include <emscripten/html5.h>
#include <emscripten/heap.h>
#include "escapade/escapade_font.h"
#include <stdexcept>
#include <emscripten/val.h>
#include <cstdint>
#include <cstring>
#include <string>

#include "escapade/escapade.h"
#include "escapade/escapade_renderer.h"

using emscripten::class_;
using emscripten::function;
using emscripten::register_vector;
using emscripten::val;
using emscripten::value_object;

namespace {

/* RAII handle that owns a terminal + its WebGL renderer. Explicit Embind
 * deletion runs ~EscTerminalHandle and releases objects in the right order. */
class EscTerminalHandle {
  public:
    explicit EscTerminalHandle(const esc_options &opts)
        : term_(esc_terminal_create(&opts)), renderer_(nullptr) {
        EmscriptenWebGLContextAttributes attrs;
        emscripten_webgl_init_context_attributes(&attrs);
        attrs.majorVersion = 2;
        attrs.alpha = false;
        attrs.antialias = false;
        const auto canvas = val::module_property("canvas");
        const auto id = canvas["id"].as<std::string>();
        const auto selector = "#" + val::global("CSS").call<std::string>("escape", id);
        context_ = emscripten_webgl_create_context(selector.c_str(), &attrs);
        if (context_ > 0)
            emscripten_webgl_make_context_current(context_);
        if (term_ && context_ > 0) {
            fonts_ = esc_font_set_default((float)opts.font_size, 1);
            esc_terminal_set_fonts(term_, fonts_);
            renderer_ = esc_renderer_webgl_create();
            if (renderer_) {
                esc_renderer_opts ropts{};
                ropts.fonts = fonts_;
                ropts.framebuffer_width = opts.cols * 9;
                ropts.framebuffer_height = opts.rows * 18;
                esc_font_set_metrics(fonts_, &ropts.cell_width_px, &ropts.cell_height_px, nullptr);
                if (!renderer_->vt->init(renderer_->self, &ropts)) {
                    esc_renderer_webgl_destroy(renderer_);
                    renderer_ = nullptr;
                } else
                    esc_terminal_attach_renderer(term_, renderer_);
            }
        }
    }

    EscTerminalHandle(const EscTerminalHandle &) = delete;
    EscTerminalHandle &operator=(const EscTerminalHandle &) = delete;

    ~EscTerminalHandle() {
        /* Detach before destroying renderer so the terminal's pointer
         * is cleared before we free the renderer's storage. */
        if (term_) {
            esc_terminal_attach_renderer(term_, nullptr);
        }
        if (context_ > 0)
            emscripten_webgl_make_context_current(context_);
        if (renderer_) {
            esc_renderer_webgl_destroy(renderer_);
            renderer_ = nullptr;
        }
        if (term_) {
            esc_terminal_destroy(term_);
            term_ = nullptr;
        }
        esc_font_set_destroy(fonts_);
        if (context_ > 0)
            emscripten_webgl_destroy_context(context_);
    }

    bool valid() const { return term_ && renderer_ && context_ > 0; }
    void setDataHandler(val callback) {
        data_handler_ = callback;
        esc_terminal_set_event_cb(term_, event, this);
    }
    static void event(const esc_event *ev, void *user) {
        auto *self = static_cast<EscTerminalHandle *>(user);
        if (ev->kind == ESC_EV_DATA && !self->data_handler_.isUndefined() &&
            !self->data_handler_.isNull())
            self->data_handler_(
                val::global("Uint8Array")
                    .new_(val(emscripten::typed_memory_view(ev->as.data.len, ev->as.data.bytes))));
    }
    void setFontSize(float size, float scale) {
        if (!esc_font_set_size(fonts_, size, scale))
            throw std::invalid_argument("invalid font size/scale");
    }
    bool addFont(val data, int style) {
        auto bytes = emscripten::convertJSArrayToNumberVector<uint8_t>(data);
        return esc_font_set_add(fonts_, bytes.data(), bytes.size(),
                                static_cast<esc_font_style>(style));
    }
    val fontMetrics() const {
        float w, h, b;
        esc_font_set_metrics(fonts_, &w, &h, &b);
        val out = val::object();
        out.set("width", w);
        out.set("height", h);
        out.set("baseline", b);
        return out;
    }
    void resizeFramebuffer(int w, int h) {
        if (w <= 0 || h <= 0)
            return;
        emscripten_webgl_make_context_current(context_);
        if (renderer_)
            renderer_->vt->resize(renderer_->self, w, h);
    }

    /* ---- I/O & state ---- */

    void write(val data) {
        /* `data` is a Uint8Array. Vector<uint8_t> is the cheapest copy
         * that Embind exposes; for hot paths consumers can use writeRaw
         * with a byte offset + length into the WASM heap directly. */
        if (!term_)
            return;
        const auto bytes = emscripten::convertJSArrayToNumberVector<uint8_t>(data);
        esc_terminal_write(term_, bytes.data(), bytes.size());
    }

    /* Direct heap path: caller writes into Module.HEAPU8 themselves and
     * passes the (offset, length) pair. Zero-copy. */
    void writeHeap(uintptr_t offset, size_t len) {
        if (!term_)
            return;
        if (offset > emscripten_get_heap_size() || len > emscripten_get_heap_size() - offset)
            throw std::out_of_range("WASM heap range");
        const uint8_t *base = reinterpret_cast<const uint8_t *>(offset);
        esc_terminal_write(term_, base, len);
    }

    void resize(int32_t cols, int32_t rows) {
        if (term_)
            esc_terminal_resize(term_, cols, rows);
    }

    void clear() {
        if (term_)
            esc_terminal_clear(term_);
    }
    void reset() {
        if (term_)
            esc_terminal_reset(term_);
    }

    void render() {
        if (context_ > 0)
            emscripten_webgl_make_context_current(context_);
        if (term_)
            esc_terminal_render(term_);
    }

    void setTime(float seconds) {
        if (term_)
            esc_terminal_set_time(term_, seconds);
    }

    int32_t cols() const { return term_ ? esc_terminal_cols(term_) : 0; }
    int32_t rows() const { return term_ ? esc_terminal_rows(term_) : 0; }

    /* ---- Cursor ---- */

    void moveCursor(int32_t row, int32_t col) {
        if (term_)
            esc_terminal_move_cursor(term_, row, col);
    }

    val getCursor() const {
        int32_t r = 0, c = 0;
        if (term_)
            esc_terminal_get_cursor(term_, &r, &c);
        val out = val::object();
        out.set("row", r);
        out.set("col", c);
        return out;
    }

    /* ---- Selection ---- */

    void selectionBegin(int32_t row, int32_t col, int32_t mode) {
        if (term_) {
            esc_terminal_selection_begin(term_, row, col, static_cast<esc_sel_mode>(mode));
        }
    }
    void selectionExtend(int32_t row, int32_t col) {
        if (term_)
            esc_terminal_selection_extend(term_, row, col);
    }
    void selectionClear() {
        if (term_)
            esc_terminal_selection_clear(term_);
    }
    std::string selectionText() const {
        if (!term_)
            return {};
        char *raw = esc_terminal_selection_text(term_);
        if (!raw)
            return {};
        std::string out(raw);
        esc_string_free(raw);
        return out;
    }

    /* ---- Input forwarding ---- */

    void sendKey(const std::string &utf8) {
        if (term_)
            esc_terminal_send_key(term_, utf8.data(), utf8.size());
    }

    void sendMouse(int32_t row, int32_t col, int32_t button, bool pressed) {
        if (term_)
            esc_terminal_send_mouse(term_, row, col, button, pressed);
    }

    /* ---- Shader hot-swap ---- */

    bool setCustomShader(const std::string &glsl) {
        if (!term_)
            return false;
        /* Empty string from JS means "restore the default identity pass."
         * The C side reads a NULL pointer as that signal, so map it here
         * rather than asking every caller to pass null/undefined. */
        const char *arg = glsl.empty() ? nullptr : glsl.c_str();
        return esc_terminal_set_custom_shader(term_, arg);
    }

  private:
    val data_handler_ = val::undefined();
    esc_font_set *fonts_ = nullptr;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_ = 0;
    esc_terminal *term_;
    esc_renderer *renderer_;
};

/* esc_options has a pointer+length palette pair. Embind value_object can't introspect raw
 * pointers, so we expose a flattened POD plus a small marshaller. */
struct EscOptionsJS {
    int32_t cols = 80;
    int32_t rows = 24;
    int32_t scrollback_lines = 1000;
    int32_t font_size = 14;
    uint32_t color_fg = 0xE0E0E0FFu;
    uint32_t color_bg = 0x101010FFu;
    uint32_t color_cursor = 0xE0E0E0FFu;
    uint32_t color_selection = 0x3060A0AAu;
    bool gpu_acceleration = true;
    bool cursor_blink = true;
    int32_t cursor_style = 0;
};

EscTerminalHandle *createTerminal(const EscOptionsJS &js) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = js.cols;
    opts.rows = js.rows;
    opts.scrollback_lines = js.scrollback_lines;
    opts.font_size = js.font_size;
    opts.color_fg = js.color_fg;
    opts.color_bg = js.color_bg;
    opts.color_cursor = js.color_cursor;
    opts.color_selection = js.color_selection;
    opts.gpu_acceleration = js.gpu_acceleration;
    opts.cursor_blink = js.cursor_blink;
    opts.cursor_style = js.cursor_style;
    /* palette stays NULL → core uses built-in xterm 256-color. TS can
     * mutate the palette later via a dedicated API once we add one. */
    return new EscTerminalHandle(opts);
}

void destroyTerminal(EscTerminalHandle *h) { delete h; }

std::string version() { return std::string(esc_version()); }

} /* namespace */

EMSCRIPTEN_BINDINGS(escapade) {
    value_object<EscOptionsJS>("EscOptions")
        .field("cols", &EscOptionsJS::cols)
        .field("rows", &EscOptionsJS::rows)
        .field("scrollbackLines", &EscOptionsJS::scrollback_lines)
        .field("fontSize", &EscOptionsJS::font_size)
        .field("colorFg", &EscOptionsJS::color_fg)
        .field("colorBg", &EscOptionsJS::color_bg)
        .field("colorCursor", &EscOptionsJS::color_cursor)
        .field("colorSelection", &EscOptionsJS::color_selection)
        .field("gpuAcceleration", &EscOptionsJS::gpu_acceleration)
        .field("cursorBlink", &EscOptionsJS::cursor_blink)
        .field("cursorStyle", &EscOptionsJS::cursor_style);

    class_<EscTerminalHandle>("EscTerminal")
        .function("setDataHandler", &EscTerminalHandle::setDataHandler)
        .function("setFontSize", &EscTerminalHandle::setFontSize)
        .function("addFont", &EscTerminalHandle::addFont)
        .function("fontMetrics", &EscTerminalHandle::fontMetrics)
        .function("resizeFramebuffer", &EscTerminalHandle::resizeFramebuffer)
        .function("valid", &EscTerminalHandle::valid)
        .function("write", &EscTerminalHandle::write)
        .function("writeHeap", &EscTerminalHandle::writeHeap)
        .function("resize", &EscTerminalHandle::resize)
        .function("clear", &EscTerminalHandle::clear)
        .function("reset", &EscTerminalHandle::reset)
        .function("render", &EscTerminalHandle::render)
        .function("setTime", &EscTerminalHandle::setTime)
        .function("cols", &EscTerminalHandle::cols)
        .function("rows", &EscTerminalHandle::rows)
        .function("moveCursor", &EscTerminalHandle::moveCursor)
        .function("getCursor", &EscTerminalHandle::getCursor)
        .function("selectionBegin", &EscTerminalHandle::selectionBegin)
        .function("selectionExtend", &EscTerminalHandle::selectionExtend)
        .function("selectionClear", &EscTerminalHandle::selectionClear)
        .function("selectionText", &EscTerminalHandle::selectionText)
        .function("sendKey", &EscTerminalHandle::sendKey)
        .function("sendMouse", &EscTerminalHandle::sendMouse)
        .function("setCustomShader", &EscTerminalHandle::setCustomShader);

    function("createTerminal", &createTerminal, emscripten::allow_raw_pointers());
    function("destroyTerminal", &destroyTerminal, emscripten::allow_raw_pointers());
    function("version", &version);
}
