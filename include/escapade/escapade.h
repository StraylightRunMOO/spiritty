/*
 * escapade.h — public C11 API for the ESCapade terminal core.
 *
 * This is the only stable surface. The C++17 facade in escapade.hpp,
 * the Embind layer in bindings/embind.cpp, and the renderer backends
 * all sit on top of these declarations.
 *
 * Layout invariants for hot structs are enforced via _Static_assert.
 */
#ifndef ESC_H
#define ESC_H

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- C/C++ compatibility shims ------------------------------------------ */

/* `restrict` is C99+; C++ has no standard equivalent. Compilers offer
 * extensions: GCC/Clang `__restrict__`, MSVC `__restrict`. Pick whichever
 * is available; fall back to nothing for unknown compilers. */
#ifndef ESC_RESTRICT
#  if defined(__cplusplus)
#    if defined(__GNUC__) || defined(__clang__)
#      define ESC_RESTRICT __restrict__
#    elif defined(_MSC_VER)
#      define ESC_RESTRICT __restrict
#    else
#      define ESC_RESTRICT
#    endif
#  else
#    define ESC_RESTRICT restrict
#  endif
#endif

/* In C++ mode, _Static_assert / _Alignof are flagged by -Wpedantic. Use the
 * native C++11 keywords so the C++17 RAII facade compiles cleanly. */
#if defined(__cplusplus)
#  define ESC_STATIC_ASSERT(expr, msg) static_assert((expr), msg)
#  define ESC_ALIGNOF(T)               alignof(T)
#else
#  define ESC_STATIC_ASSERT(expr, msg) _Static_assert((expr), msg)
#  define ESC_ALIGNOF(T)               _Alignof(T)
#endif

/* ---- Visibility / linkage ----------------------------------------------- */

#if defined(_WIN32) || defined(__CYGWIN__)
#  define ESC_EXPORT __declspec(dllexport)
#  define ESC_IMPORT __declspec(dllimport)
#elif defined(__GNUC__) || defined(__clang__)
#  define ESC_EXPORT __attribute__((visibility("default")))
#  define ESC_IMPORT __attribute__((visibility("default")))
#else
#  define ESC_EXPORT
#  define ESC_IMPORT
#endif

#if defined(ESC_BUILDING)
#  define ESC_API ESC_EXPORT
#else
#  define ESC_API ESC_IMPORT
#endif

/* ---- Forward-declared opaque handles ------------------------------------ */

typedef struct esc_terminal esc_terminal;
typedef struct esc_renderer esc_renderer;

/* ---- Cell attributes (packed; matches GPU vertex layout) ---------------- */

enum {
    ESC_ATTR_BOLD          = 1u << 0,
    ESC_ATTR_ITALIC        = 1u << 1,
    ESC_ATTR_UNDERLINE     = 1u << 2,
    ESC_ATTR_STRIKETHROUGH = 1u << 3,
    ESC_ATTR_DIM           = 1u << 4,
    ESC_ATTR_REVERSE       = 1u << 5,
    ESC_ATTR_HIDDEN        = 1u << 6,
    ESC_ATTR_BLINK         = 1u << 7
};

struct esc_cell_attrs {
    uint32_t fg;              /* 0xRRGGBBAA */
    uint32_t bg;
    uint16_t flags;           /* ESC_ATTR_* bitfield */
    uint8_t  underline_style; /* 0=none, 1=single, 2=double, 3=curly */
    uint8_t  _pad;
};
typedef struct esc_cell_attrs esc_cell_attrs;
ESC_STATIC_ASSERT(sizeof(struct esc_cell_attrs) == 12, "esc_cell_attrs layout drift");

struct esc_cell {
    uint32_t             codepoint;
    uint8_t              width;   /* 1 or 2 (CJK / wide) */
    uint8_t              _pad[3];
    struct esc_cell_attrs attrs;
};
typedef struct esc_cell esc_cell;
/* 4 + 1 + 3 + 12 = 20 → struct trail pads to 4-byte align == 20.
 * Row buffers in buffer.c carry alignas(64) for cache-line discipline; we
 * deliberately do NOT pad individual cells to 16/32 bytes — that would
 * waste 50%+ of D-cache for a per-character payload. */
ESC_STATIC_ASSERT(sizeof(struct esc_cell) == 20, "esc_cell layout drift");
ESC_STATIC_ASSERT(ESC_ALIGNOF(struct esc_cell) >= 4, "esc_cell alignment drift");

/* ---- Configuration ----------------------------------------------------- */

typedef struct {
    int32_t  cols;
    int32_t  rows;
    int32_t  scrollback_lines;
    int32_t  font_size;
    const char* font_family;     /* may be NULL → "monospace" */
    uint32_t color_fg;
    uint32_t color_bg;
    uint32_t color_cursor;
    uint32_t color_selection;
    const uint32_t* palette;     /* may be NULL → built-in xterm 256-color */
    size_t          palette_len;
    bool     gpu_acceleration;
    bool     cursor_blink;
    int32_t  cursor_style;       /* 0=block, 1=underline, 2=bar */
    const char* custom_shader_path; /* may be NULL */
} esc_options;

ESC_API void esc_options_default(esc_options* out);

/* ---- Events ------------------------------------------------------------ */

typedef enum {
    ESC_EV_DATA       = 0,  /* terminal wants to send bytes upstream */
    ESC_EV_RESIZE     = 1,
    ESC_EV_TITLE      = 2,
    ESC_EV_BELL       = 3,
    ESC_EV_CURSOR     = 4,
    ESC_EV_SCROLL     = 5,
    ESC_EV_SELECTION  = 6
} esc_event_kind;

typedef struct {
    esc_event_kind kind;
    union {
        struct { const uint8_t* bytes; size_t len; } data;
        struct { int32_t cols, rows; }               resize;
        struct { const char* text; }                 title;
        struct { int32_t row, col; bool visible; }   cursor;
        struct { int32_t top; }                      scroll;
    } as;
} esc_event;

typedef void (*esc_event_cb)(const esc_event* ev, void* user);

/* ---- Lifecycle --------------------------------------------------------- */

ESC_API esc_terminal* esc_terminal_create(const esc_options* opts);
ESC_API void         esc_terminal_destroy(esc_terminal* t);

ESC_API void         esc_terminal_attach_renderer(esc_terminal* t, esc_renderer* r);
ESC_API void         esc_terminal_set_event_cb(esc_terminal* t, esc_event_cb cb, void* user);

/* ---- I/O & state ------------------------------------------------------- */

ESC_API void esc_terminal_write(esc_terminal* ESC_RESTRICT t,
                                    const uint8_t* ESC_RESTRICT data,
                                    size_t len);
ESC_API void esc_terminal_resize(esc_terminal* t, int32_t cols, int32_t rows);
ESC_API void esc_terminal_clear(esc_terminal* t);
ESC_API void esc_terminal_reset(esc_terminal* t);
ESC_API void esc_terminal_render(esc_terminal* t);
ESC_API void esc_terminal_set_time(esc_terminal* t, float seconds);

ESC_API int32_t esc_terminal_cols(const esc_terminal* t);
ESC_API int32_t esc_terminal_rows(const esc_terminal* t);

/* ---- Cursor ------------------------------------------------------------ */

ESC_API void esc_terminal_move_cursor(esc_terminal* t, int32_t row, int32_t col);
ESC_API void esc_terminal_get_cursor(const esc_terminal* t,
                                         int32_t* row, int32_t* col);

/* ---- Cell access (read-only) ------------------------------------------ */

ESC_API const esc_cell* esc_terminal_cell_at(const esc_terminal* t,
                                                int32_t row, int32_t col);

/* ---- Selection & clipboard -------------------------------------------- */

typedef enum { ESC_SEL_NONE = 0, ESC_SEL_NORMAL, ESC_SEL_WORD, ESC_SEL_LINE } esc_sel_mode;

ESC_API void   esc_terminal_selection_begin(esc_terminal* t,
                                                int32_t row, int32_t col,
                                                esc_sel_mode mode);
ESC_API void   esc_terminal_selection_extend(esc_terminal* t,
                                                 int32_t row, int32_t col);
ESC_API void   esc_terminal_selection_clear(esc_terminal* t);

/* Returns NUL-terminated UTF-8 owned by the caller; free with esc_string_free. */
ESC_API char*  esc_terminal_selection_text(const esc_terminal* t);
ESC_API void   esc_string_free(char* s);

/* ---- Input forwarding (UTF-8 keys, mouse) ----------------------------- */

ESC_API void esc_terminal_send_key(esc_terminal* t,
                                       const char* utf8, size_t len);
ESC_API void esc_terminal_send_mouse(esc_terminal* t,
                                         int32_t row, int32_t col,
                                         int32_t button, bool pressed);

/* ---- Shader hot-swap (forwards to attached renderer) ------------------ */

ESC_API bool esc_terminal_set_custom_shader(esc_terminal* t,
                                                const char* glsl_source);

/* ---- Version ---------------------------------------------------------- */

ESC_API const char* esc_version(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* ESC_H */
