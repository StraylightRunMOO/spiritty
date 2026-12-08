/*
 * escapade_telnet.h — minimal helpers for wiring Telnetty into a terminal.
 *
 * The core itself is transport-agnostic. This header lives separately so
 * the WASM build can omit it without dragging in BSD socket symbols.
 */
#ifndef ESC_TELNET_H
#define ESC_TELNET_H

#include "escapade.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct esc_telnet_session esc_telnet_session;

typedef struct {
    const char* host;
    uint16_t    port;
    const char* terminal_type;   /* default "xterm-256color" */
    bool        enable_naws;
    bool        enable_mccp2;
} esc_telnet_opts;

ESC_API esc_telnet_session* esc_telnet_open(const esc_telnet_opts* opts);
ESC_API void               esc_telnet_close(esc_telnet_session* s);

/* Pumps the socket once: reads bytes, dispatches IAC, forwards application
 * data into the attached terminal via esc_terminal_write. Returns false on
 * connection close or fatal error. */
ESC_API bool esc_telnet_pump(esc_telnet_session* s, esc_terminal* term);

/* Called when the user resizes the host window — emits a NAWS subneg. */
ESC_API void esc_telnet_notify_resize(esc_telnet_session* s,
                                          int32_t cols, int32_t rows);

/* Forwards keystrokes to the remote side. */
ESC_API void esc_telnet_send(esc_telnet_session* s,
                                 const uint8_t* data, size_t len);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* ESC_TELNET_H */
