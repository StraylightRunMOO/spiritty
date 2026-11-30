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
#include <vector>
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
            font_size_ = (float)opts.font_size;
            fonts_ = esc_font_set_default(font_size_, 1);
            esc_terminal_set_fonts(term_, fonts_);
            renderer_ = esc_renderer_webgl_create();
            if (renderer_) {
                esc_renderer_opts ropts{};
                ropts.fonts = fonts_;
                ropts.antialias = true;
                ropts.use_linear_blending = true;
                ropts.use_linear_correction = true;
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
    void setEventCb(val callback) {
        event_handler_ = callback;
        esc_terminal_set_event_cb(term_, event, this);
    }
    static void event(const esc_event *ev, void *user) {
        auto *self = static_cast<EscTerminalHandle *>(user);
        if (ev->kind == ESC_EV_DATA && !self->data_handler_.isUndefined() &&
            !self->data_handler_.isNull())
            self->data_handler_(
                val::global("Uint8Array")
                    .new_(val(emscripten::typed_memory_view(ev->as.data.len, ev->as.data.bytes))));
        if (self->event_handler_.isUndefined() || self->event_handler_.isNull())
            return;
        val out = val::object();
        switch (ev->kind) {
        case ESC_EV_DATA: {
            val arr = val(emscripten::typed_memory_view(ev->as.data.len, ev->as.data.bytes));
            /* Copy into a fresh Uint8Array so the caller can keep it. */
            val u8 = val::global("Uint8Array").new_(arr);
            out.set("kind", std::string("data"));
            out.set("bytes", u8);
            break;
        }
        case ESC_EV_RESIZE:
            out.set("kind", std::string("resize"));
            out.set("cols", ev->as.resize.cols);
            out.set("rows", ev->as.resize.rows);
            break;
        case ESC_EV_TITLE:
            out.set("kind", std::string("title"));
            out.set("text", std::string(ev->as.title.text ? ev->as.title.text : ""));
            break;
        case ESC_EV_BELL:
            out.set("kind", std::string("bell"));
            break;
        case ESC_EV_CURSOR:
            out.set("kind", std::string("cursor"));
            out.set("row", ev->as.cursor.row);
            out.set("col", ev->as.cursor.col);
            out.set("visible", ev->as.cursor.visible);
            break;
        case ESC_EV_SCROLL:
            out.set("kind", std::string("scroll"));
            out.set("top", ev->as.scroll.top);
            break;
        case ESC_EV_SELECTION:
            out.set("kind", std::string("selection"));
            break;
        case ESC_EV_CLIPBOARD: {
            out.set("kind", std::string("clipboard"));
            /* text is UTF-8 bytes of length ev->as.clipboard.len.
             * std::string copies by length so embedded NULs survive. */
            const auto &c = ev->as.clipboard;
            out.set("text", std::string(c.text ? c.text : "", c.len));
            out.set("targets", std::string(c.targets ? c.targets : ""));
            break;
        }
        default:
            out.set("kind", std::string("unknown"));
            break;
        }
        self->event_handler_(out);
    }
    void setFontSize(float size, float scale) {
        if (!esc_font_set_size(fonts_, size, scale))
            throw std::invalid_argument("invalid font size/scale");
        font_size_ = size;
        font_scale_ = scale;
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

    int32_t mouseMode() const { return term_ ? esc_terminal_mouse_mode(term_) : 0; }

    void sendPaste(const std::string &utf8) {
        if (term_)
            esc_terminal_send_paste(term_, utf8.data(), utf8.size());
    }

    /* OSC 8 hit-test. Returns the URI at the given viewport cell or an
     * empty string if nothing is there. Caller-side wrapper compares
     * against "" (falsy) instead of needing a nullable binding. */
    std::string uriAt(int32_t row, int32_t col) const {
        if (!term_)
            return {};
        const char *s = esc_terminal_hit_test_uri(term_, row, col);
        return s ? std::string(s) : std::string();
    }

    /* ---- Scrollback viewport ---- */

    uint32_t scrollOffset() const {
        return term_ ? static_cast<uint32_t>(esc_terminal_scroll_offset(term_)) : 0u;
    }
    uint32_t scrollMax() const {
        return term_ ? static_cast<uint32_t>(esc_terminal_scroll_max(term_)) : 0u;
    }
    void scrollTo(uint32_t offset) {
        if (term_)
            esc_terminal_scroll_to(term_, offset);
    }
    void scrollLines(int32_t delta) {
        if (term_)
            esc_terminal_scroll_by(term_, delta);
    }
    void scrollHome() {
        if (term_)
            esc_terminal_scroll_to(term_, esc_terminal_scroll_max(term_));
    }
    void scrollEnd() {
        if (term_)
            esc_terminal_scroll_reset(term_);
    }
    val scrollInfo() const {
        val out = val::object();
        out.set("offset", scrollOffset());
        out.set("max", scrollMax());
        return out;
    }

    /* ---- Palette & color ---- */

    void setPaletteEntry(int32_t idx, uint32_t rgba) {
        if (term_)
            esc_terminal_set_palette_entry(term_, idx, rgba);
    }
    uint32_t getPaletteEntry(int32_t idx) const {
        return term_ ? esc_terminal_get_palette_entry(term_, idx) : 0u;
    }
    void setColor(int32_t role, uint32_t rgba) {
        if (term_)
            esc_terminal_set_color(term_, role, rgba);
    }
    uint32_t getColor(int32_t role) const {
        return term_ ? esc_terminal_get_color(term_, role) : 0u;
    }
    void setPalette(val arr) {
        if (!term_)
            return;
        const auto v = emscripten::convertJSArrayToNumberVector<uint32_t>(arr);
        size_t n = v.size() > 256 ? 256 : v.size();
        for (size_t i = 0; i < n; ++i)
            esc_terminal_set_palette_entry(term_, static_cast<int>(i), v[i]);
    }
    val getPalette() const {
        val arr = val::array();
        if (!term_)
            return arr;
        for (int i = 0; i < 256; ++i)
            arr.call<void>("push", esc_terminal_get_palette_entry(term_, i));
        return arr;
    }

    float cellWidth() const {
        float w;
        esc_font_set_metrics(fonts_, &w, nullptr, nullptr);
        return w;
    }
    float cellHeight() const {
        float h;
        esc_font_set_metrics(fonts_, nullptr, &h, nullptr);
        return h;
    }
    bool loadFont(val data, float pixel_height) {
        float size = pixel_height > 0 ? pixel_height / font_scale_ : font_size_;
        auto bytes = data.isNull() || data.isUndefined()
                         ? std::vector<uint8_t>{}
                         : emscripten::convertJSArrayToNumberVector<uint8_t>(data);
        esc_font_set *fonts = bytes.empty() ? esc_font_set_default(size, font_scale_)
                                            : esc_font_set_create(size, font_scale_);
        if (!fonts)
            return false;
        if (!bytes.empty() &&
            !esc_font_set_add(fonts, bytes.data(), bytes.size(), ESC_FONT_REGULAR)) {
            esc_font_set_destroy(fonts);
            return false;
        }
        esc_terminal_set_fonts(term_, fonts);
        esc_font_set_destroy(fonts_);
        fonts_ = fonts;
        font_size_ = size;
        return true;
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
    float font_size_ = 14, font_scale_ = 1;
    val event_handler_ = val::undefined();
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
        .function("setEventCb", &EscTerminalHandle::setEventCb)
        .function("mouseMode", &EscTerminalHandle::mouseMode)
        .function("sendPaste", &EscTerminalHandle::sendPaste)
        .function("uriAt", &EscTerminalHandle::uriAt)
        .function("scrollOffset", &EscTerminalHandle::scrollOffset)
        .function("scrollMax", &EscTerminalHandle::scrollMax)
        .function("scrollTo", &EscTerminalHandle::scrollTo)
        .function("scrollLines", &EscTerminalHandle::scrollLines)
        .function("scrollHome", &EscTerminalHandle::scrollHome)
        .function("scrollEnd", &EscTerminalHandle::scrollEnd)
        .function("scrollInfo", &EscTerminalHandle::scrollInfo)
        .function("setPaletteEntry", &EscTerminalHandle::setPaletteEntry)
        .function("getPaletteEntry", &EscTerminalHandle::getPaletteEntry)
        .function("setColor", &EscTerminalHandle::setColor)
        .function("getColor", &EscTerminalHandle::getColor)
        .function("setPalette", &EscTerminalHandle::setPalette)
        .function("getPalette", &EscTerminalHandle::getPalette)
        .function("loadFont", &EscTerminalHandle::loadFont)
        .function("cellWidth", &EscTerminalHandle::cellWidth)
        .function("cellHeight", &EscTerminalHandle::cellHeight)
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
