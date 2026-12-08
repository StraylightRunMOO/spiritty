/*
 * escapade.hpp — header-only C++17 RAII facade over the C11 core.
 *
 * Zero translation units; all bodies are inline. Throws nothing —
 * failures propagate as bool returns or empty optionals. Build the
 * core with `-fno-exceptions -fno-rtti` and consume from any C++17
 * project.
 */
#ifndef ESC_HPP
#define ESC_HPP

#include "escapade.h"
#include "escapade_renderer.h"
#ifdef ESC_HAVE_FONTS
#include "escapade_font.h"
#endif

#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace escapade {

struct Options : public ::esc_options {
    Options() noexcept { ::esc_options_default(this); }
};

#ifdef ESC_HAVE_FONTS
class FontSet {
    std::shared_ptr<::esc_font_set> handle_;

  public:
    explicit FontSet(float size = 14, float scale = 1)
        : handle_(::esc_font_set_default(size, scale), &::esc_font_set_destroy) {}
    [[nodiscard]] bool valid() const noexcept { return bool(handle_); }
    [[nodiscard]] ::esc_font_set *raw() const noexcept { return handle_.get(); }
    bool add(const uint8_t *bytes, size_t len, ::esc_font_style style = ESC_FONT_REGULAR) {
        return ::esc_font_set_add(raw(), bytes, len, style);
    }
    bool size(float px, float scale = 1) noexcept { return ::esc_font_set_size(raw(), px, scale); }
};
#endif
class Terminal {
  public:
    using EventCallback = std::function<void(const ::esc_event &)>;

    Terminal() : Terminal(Options{}) {}

    explicit Terminal(const ::esc_options &opts)
        : handle_(::esc_terminal_create(&opts), &::esc_terminal_destroy) {}

    Terminal(const Terminal &) = delete;
    Terminal &operator=(const Terminal &) = delete;
    Terminal(Terminal &&other) noexcept
        : handle_(std::move(other.handle_)), callback_(std::move(other.callback_)) {
        rebind_();
    }
    Terminal &operator=(Terminal &&other) noexcept {
        if (this != &other) {
            handle_ = std::move(other.handle_);
            callback_ = std::move(other.callback_);
            rebind_();
        }
        return *this;
    }

    [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr; }
    [[nodiscard]] ::esc_terminal *raw() const noexcept { return handle_.get(); }

    void write(std::string_view bytes) noexcept {
        ::esc_terminal_write(handle_.get(), reinterpret_cast<const uint8_t *>(bytes.data()),
                             bytes.size());
    }

    void resize(int cols, int rows) noexcept { ::esc_terminal_resize(handle_.get(), cols, rows); }

#ifdef ESC_HAVE_FONTS
    void fonts(const FontSet &fonts) noexcept {
        ::esc_terminal_set_fonts(handle_.get(), fonts.raw());
    }
#endif
    void paste(std::string_view text) noexcept {
        ::esc_terminal_send_paste(raw(), text.data(), text.size());
    }
    void scroll_to(size_t offset) noexcept { ::esc_terminal_scroll_to(raw(), offset); }
    void scroll_by(int64_t delta) noexcept { ::esc_terminal_scroll_by(raw(), delta); }
    size_t scroll_offset() const noexcept { return ::esc_terminal_scroll_offset(raw()); }
    size_t scroll_max() const noexcept { return ::esc_terminal_scroll_max(raw()); }
    void set_palette_entry(int idx, uint32_t rgba) noexcept {
        ::esc_terminal_set_palette_entry(raw(), idx, rgba);
    }
    uint32_t palette_entry(int idx) const noexcept {
        return ::esc_terminal_get_palette_entry(raw(), idx);
    }
    void set_color(int role, uint32_t rgba) noexcept {
        ::esc_terminal_set_color(raw(), role, rgba);
    }
    uint32_t color(int role) const noexcept { return ::esc_terminal_get_color(raw(), role); }
    std::string uri_at(int row, int col) const {
        const char *s = ::esc_terminal_hit_test_uri(raw(), row, col);
        return s ? s : "";
    }
    int mouse_mode() const noexcept { return ::esc_terminal_mouse_mode(raw()); }
    void clear() noexcept { ::esc_terminal_clear(handle_.get()); }
    void reset() noexcept { ::esc_terminal_reset(handle_.get()); }
    void render() noexcept { ::esc_terminal_render(handle_.get()); }

    [[nodiscard]] int cols() const noexcept { return ::esc_terminal_cols(handle_.get()); }
    [[nodiscard]] int rows() const noexcept { return ::esc_terminal_rows(handle_.get()); }

    void attach_renderer(::esc_renderer *r) noexcept {
        ::esc_terminal_attach_renderer(handle_.get(), r);
    }

    void on_event(EventCallback cb) {
        callback_ = std::move(cb);
        ::esc_terminal_set_event_cb(handle_.get(), &Terminal::trampoline_, this);
    }

    [[nodiscard]] std::string selection_text() const {
        char *raw = ::esc_terminal_selection_text(handle_.get());
        if (!raw)
            return {};
        std::string out(raw);
        ::esc_string_free(raw);
        return out;
    }

    bool set_custom_shader(std::string_view glsl) {
        std::string z(glsl);
        return ::esc_terminal_set_custom_shader(handle_.get(), z.c_str());
    }

  private:
    void rebind_() noexcept {
        ::esc_terminal_set_event_cb(handle_.get(), &Terminal::trampoline_, this);
    }
    static void trampoline_(const ::esc_event *ev, void *user) {
        auto *self = static_cast<Terminal *>(user);
        if (self && self->callback_)
            self->callback_(*ev);
    }

    using Handle = std::unique_ptr<::esc_terminal, decltype(&::esc_terminal_destroy)>;
    Handle handle_{nullptr, &::esc_terminal_destroy};
    EventCallback callback_;
};

} // namespace escapade

#endif // ESC_HPP
