/*
 * terminal_widget.h — owns a ESCapade terminal + GL renderer + the bridge
 * to the network backend. The demo's main.cpp creates one of these per
 * session and ticks it from the GLFW main loop.
 *
 * v1 layout: the terminal renders into the GLFW default framebuffer
 * directly. ImGui draws a status bar + connect dialog on top.
 */

#ifndef ESC_DEMO_TERMINAL_WIDGET_H
#define ESC_DEMO_TERMINAL_WIDGET_H

#include <cstdint>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "escapade/escapade.h"
#include "escapade/escapade_font.h"
#include "escapade/escapade_renderer.h"
#include "net.h"

class TerminalWidget {
  public:
    TerminalWidget(int cols, int rows, float cell_w, float cell_h,
                   void *(*gl_loader)(const char *));
    ~TerminalWidget();

    /** Open a network session against `uri` (e.g. "tcp://towel.blinkenlights.nl:23"). */
    bool connect(const std::string &uri);
    void disconnect();
    bool connected() const { return session_ != nullptr; }

    /** Forward a UTF-8 string to the peer. */
    void send_input(const char *utf8, size_t len);

    void paste(const char *text, size_t len) { esc_terminal_send_paste(term_, text, len); }
    int mouse_mode() const { return esc_terminal_mouse_mode(term_); }
    void send_mouse(int row, int col, int button, bool pressed) {
        esc_terminal_send_mouse(term_, row, col, button, pressed);
    }
    void scroll_lines(int delta) { esc_terminal_scroll_by(term_, delta); }

    /** Update grid + framebuffer size; pushes NAWS to the peer and resizes
     *  the renderer's scene FBO. */
    void resize(int cols, int rows, int fb_w, int fb_h);

    /** Per-frame tick: drains pending inbound bytes into the terminal,
     *  then renders one frame to the current GL framebuffer. */
    void tick(float time_seconds);

    /** Snapshot of the most recent decoded byte count for diagnostics. */
    uint64_t bytes_received() const { return bytes_received_; }

    void selection_begin(int row, int col) {
        esc_terminal_selection_begin(term_, row, col, ESC_SEL_NORMAL);
    }
    void selection_extend(int row, int col) { esc_terminal_selection_extend(term_, row, col); }
    std::string selection_text() const {
        char *text = esc_terminal_selection_text(term_);
        std::string out = text ? text : "";
        esc_string_free(text);
        return out;
    }
    bool custom_shader(const char *source) { return esc_terminal_set_custom_shader(term_, source); }
    void write_text(const char *text) {
        esc_terminal_write(term_, reinterpret_cast<const uint8_t *>(text),
                           std::char_traits<char>::length(text));
    }
    void device_scale(float scale) {
        if (fonts_)
            esc_font_set_size(fonts_, 14, scale);
    }
    float cell_width() const {
        float w;
        esc_font_set_metrics(fonts_, &w, nullptr, nullptr);
        return w;
    }
    float cell_height() const {
        float h;
        esc_font_set_metrics(fonts_, nullptr, &h, nullptr);
        return h;
    }
    int cols() const;
    int rows() const;

    /** Backend name for the status bar ("suspenders" / "thread"). */
    const char *backend_name() const { return ::net_backend_name(); }

  private:
    static void on_event_thunk(const esc_event *event, void *user);
    static void on_bytes_thunk(const uint8_t *bytes, size_t len, void *user);

    esc_font_set *fonts_ = nullptr;
    esc_terminal *term_ = nullptr;
    esc_renderer *renderer_ = nullptr;
    net_session *session_ = nullptr;

    int cols_ = 0;
    int rows_ = 0;
    int fb_w_ = 0;
    int fb_h_ = 0;

    /* SPSC-ish queue: net worker pushes, GUI thread drains. Mutex is fine
     * for v1 — bytes-per-second is tiny relative to GUI tick rate. */
    std::mutex pending_mu_;
    std::vector<uint8_t> pending_bytes_;
    std::atomic<uint64_t> bytes_received_{0};
};

#endif /* ESC_DEMO_TERMINAL_WIDGET_H */
