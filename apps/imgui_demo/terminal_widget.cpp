/*
 * terminal_widget.cpp — implementation. Owns the escapade handle and the
 * GL renderer; bridges decoded telnet bytes from the network worker into
 * esc_terminal_write on the GUI thread.
 */

#include "terminal_widget.h"

#include <cstring>

TerminalWidget::TerminalWidget(int cols, int rows, float cell_w, float cell_h,
                               void *(*gl_loader)(const char *))
    : cols_(cols), rows_(rows), fb_w_(static_cast<int>(cols * cell_w)),
      fb_h_(static_cast<int>(rows * cell_h)) {
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = cols;
    opts.rows = rows;
    opts.scrollback_lines = 1000;

    term_ = esc_terminal_create(&opts);
    if (!term_)
        return;
    esc_terminal_set_event_cb(term_, on_event_thunk, this);
    fonts_ = esc_font_set_default(14, 1);
    esc_terminal_set_fonts(term_, fonts_);

#if defined(ESC_HAVE_GL)
    renderer_ = esc_renderer_gl_create();
#else
    renderer_ = esc_renderer_null_create();
#endif
    if (!renderer_)
        return;

    esc_renderer_opts ropts{};
    ropts.fonts = fonts_;
    ropts.antialias = true;
    ropts.framebuffer_width = fb_w_;
    ropts.framebuffer_height = fb_h_;
    ropts.device_pixel_ratio = 1.0f;
    ropts.cell_width_px = cell_w;
    ropts.cell_height_px = cell_h;
    ropts.use_linear_blending = true;
    ropts.use_linear_correction = true;
    ropts.gl_loader = gl_loader;
    if (!renderer_->vt->init(renderer_->self, &ropts)) {
#if defined(ESC_HAVE_GL)
        esc_renderer_gl_destroy(renderer_);
#else
        esc_renderer_null_destroy(renderer_);
#endif
        renderer_ = nullptr;
        return;
    }

    esc_terminal_attach_renderer(term_, renderer_);
}

TerminalWidget::~TerminalWidget() {
    esc_font_set_destroy(fonts_);
    disconnect();
    if (term_) {
        esc_terminal_attach_renderer(term_, nullptr);
        esc_terminal_destroy(term_);
        term_ = nullptr;
    }
    if (renderer_) {
#if defined(ESC_HAVE_GL)
        esc_renderer_gl_destroy(renderer_);
#else
        esc_renderer_null_destroy(renderer_);
#endif
        renderer_ = nullptr;
    }
}

bool TerminalWidget::connect(const std::string &uri) {
    if (session_)
        return false;
    session_ = net_open(uri.c_str(), &TerminalWidget::on_bytes_thunk, this);
    if (session_) {
        net_resize(session_, static_cast<uint16_t>(cols_), static_cast<uint16_t>(rows_));
    }
    return session_ != nullptr;
}

void TerminalWidget::disconnect() {
    if (session_) {
        net_close(session_);
        session_ = nullptr;
    }
}

void TerminalWidget::send_input(const char *utf8, size_t len) {
    if (!session_ || !utf8 || len == 0)
        return;
    esc_terminal_scroll_reset(term_);
    esc_terminal_send_key(term_, utf8, len);
}

void TerminalWidget::resize(int cols, int rows, int fb_w, int fb_h) {
    cols_ = cols;
    rows_ = rows;
    fb_w_ = fb_w;
    fb_h_ = fb_h;
    if (term_)
        esc_terminal_resize(term_, cols, rows);
    if (renderer_)
        renderer_->vt->resize(renderer_->self, fb_w, fb_h);
    if (session_)
        net_resize(session_, static_cast<uint16_t>(cols), static_cast<uint16_t>(rows));
}

void TerminalWidget::tick(float time_seconds) {
    if (!term_)
        return;

    /* Drain anything the network worker has accumulated since last tick.
     * We swap into a local buffer so the worker can keep pushing while
     * we feed bytes to the parser. */
    std::vector<uint8_t> drained;
    {
        std::lock_guard<std::mutex> lk(pending_mu_);
        drained.swap(pending_bytes_);
    }
    if (!drained.empty()) {
        esc_terminal_write(term_, drained.data(), drained.size());
    }

    esc_terminal_set_time(term_, time_seconds);
    esc_terminal_render(term_);
}

void TerminalWidget::on_bytes_thunk(const uint8_t *bytes, size_t len, void *user) {
    auto *self = static_cast<TerminalWidget *>(user);
    if (!bytes || len == 0)
        return; /* EOF — leave session_ for explicit close. */
    {
        std::lock_guard<std::mutex> lk(self->pending_mu_);
        self->pending_bytes_.insert(self->pending_bytes_.end(), bytes, bytes + len);
        self->bytes_received_ += len;
    }
}

int TerminalWidget::cols() const { return term_ ? esc_terminal_cols(term_) : 0; }
int TerminalWidget::rows() const { return term_ ? esc_terminal_rows(term_) : 0; }

void TerminalWidget::on_event_thunk(const esc_event *event, void *user) {
    auto *self = static_cast<TerminalWidget *>(user);
    if (event->kind == ESC_EV_DATA && self->session_)
        net_send(self->session_, event->as.data.bytes, event->as.data.len);
}
