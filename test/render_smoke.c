#define GL_GLEXT_PROTOTYPES
#include "escapade/escapade.h"
#include "escapade/escapade_font.h"
#include "escapade/escapade_renderer.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void *load_gl(const char *name) {
    union {
        __eglMustCastToProperFunctionPointerType f;
        void *p;
    } cast;
    cast.f = eglGetProcAddress(name);
    return cast.p;
}
static int add_fixture(esc_font_set *fonts, const char *name) {
    char path[1024];
    snprintf(path, sizeof path, "%s/test/fonts/%s", ESC_SOURCE_DIR, name);
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    rewind(f);
    uint8_t *bytes = len > 0 ? malloc((size_t)len) : NULL;
    int ok = bytes && fread(bytes, 1, (size_t)len, f) == (size_t)len &&
             esc_font_set_add(fonts, bytes, (size_t)len, ESC_FONT_REGULAR);
    free(bytes);
    fclose(f);
    return ok;
}
int main(int argc, char **argv) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = get_display
                       ? get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL)
                       : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL))
        return 77;
    eglBindAPI(EGL_OPENGL_API);
    EGLConfig cfg;
    EGLint count;
    EGLint attrs[] = {EGL_SURFACE_TYPE,
                      EGL_PBUFFER_BIT,
                      EGL_RENDERABLE_TYPE,
                      EGL_OPENGL_BIT,
                      EGL_RED_SIZE,
                      8,
                      EGL_GREEN_SIZE,
                      8,
                      EGL_BLUE_SIZE,
                      8,
                      EGL_NONE};
    if (!eglChooseConfig(d, attrs, &cfg, 1, &count) || !count)
        return 77;
    EGLint pb[] = {EGL_WIDTH, 1000, EGL_HEIGHT, 480, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, cfg, pb);
    EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION,
                   3,
                   EGL_CONTEXT_MINOR_VERSION,
                   3,
                   EGL_CONTEXT_OPENGL_PROFILE_MASK,
                   EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                   EGL_NONE};
    EGLContext context = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(d, surface, surface, context))
        return 77;
    esc_options opts;
    esc_options_default(&opts);
    opts.cols = 60;
    opts.rows = 12;
    opts.scrollback_lines = 0;
    esc_terminal *t = esc_terminal_create(&opts);
    esc_font_set *fonts = esc_font_set_default(24, 1);
    if (!add_fixture(fonts, "ArabicFixture.ttf") || !add_fixture(fonts, "CJKFixture.otf"))
        return 7;
    esc_terminal_set_fonts(t, fonts);
    esc_renderer *renderer = esc_renderer_gl_create();
    esc_renderer_opts ro = {0};
    ro.framebuffer_width = 1000;
    ro.framebuffer_height = 480;
    ro.fonts = fonts;
    ro.gl_loader = load_gl;
    if (!renderer->vt->init(renderer->self, &ro))
        return 1;
    esc_terminal_attach_renderer(t, renderer);
    const char *text =
        "ESCapade 1.0.0-rc.1\r\n\033[1mBold\033[0m  \033[3mItalic\033[0m  \033[1;3mBold "
        "Italic\033[0m\r\nCombining: e\xcc\x81 a\xcc\x88\r\nWide: \xe7\x95\x8c (replacement if "
        "uncovered)\r\nArabic: \xd8\xb3\xd9\x84\xd8\xa7\xd9\x85\r\n\033[31mRed\033[32m "
        "Green\033[34m Blue\033[0m";
    esc_terminal_write(t, (const uint8_t *)text, strlen(text));
    esc_terminal_render(t);
    uint8_t *pixels = malloc(1000 * 480 * 3);
    glReadPixels(0, 0, 1000, 480, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    size_t bright = 0;
    for (size_t i = 0; i < 1000 * 480 * 3; ++i)
        if (pixels[i] > 32)
            ++bright;
    size_t top = 0, bottom = 0;
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 3000; ++x)
            if (pixels[(size_t)y * 3000 + (size_t)x] > 32) {
                if (y > 240)
                    ++top;
                else
                    ++bottom;
            }
    if (top <= bottom)
        return 6;
    if (bright < 1000 || glGetError() != GL_NO_ERROR)
        return 2;
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        fprintf(f, "P6\n1000 480\n255\n");
        for (int y = 479; y >= 0; --y)
            fwrite(pixels + (size_t)y * 3000, 1, 3000, f);
        fclose(f);
    }
    if (esc_terminal_set_custom_shader(t, "invalid GLSL"))
        return 3;
    if (!esc_terminal_set_custom_shader(
            t, "void mainImage(out vec4 c,in vec2 p){ c=texture(iChannel0,p/iResolution.xy); }"))
        return 4;
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_WORD);
    char *selected = esc_terminal_selection_text(t);
    if (!selected || !strstr(selected, "ESCapade"))
        return 5;
    esc_string_free(selected);
    esc_terminal_render(t);
    esc_font_set_size(fonts, 24, 2);
    esc_terminal_resize(t, 30, 6);
    esc_terminal_render(t);
    esc_terminal_attach_renderer(t, NULL);
    esc_renderer_gl_destroy(renderer);
    esc_terminal_destroy(t);
    esc_font_set_destroy(fonts);
    free(pixels);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, context);
    eglDestroySurface(d, surface);
    eglTerminate(d);
    puts("PASS: native GL text, styles, selection, DPI, resize, shader failure/replacement and "
         "teardown");
    return 0;
}
