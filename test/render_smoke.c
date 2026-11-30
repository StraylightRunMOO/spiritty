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
/* Pixel checks catch AA being silently disabled, color encoding occurring
 * twice, wrong-sized resolution uniforms, frozen time and post-pass blur. */
static int check_post_pixels(esc_terminal *t, esc_renderer *r, int width, int height) {
    size_t bytes = (size_t)width * (size_t)height * 3;
    uint8_t *before = malloc(bytes), *after = malloc(bytes);
    if (!before || !after)
        return 10;
    esc_terminal_set_custom_shader(t, NULL);
    esc_terminal_render(t);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, before);
    if (!esc_terminal_set_custom_shader(
            t, "void mainImage(out vec4 c,in vec2 p){c=texture(iChannel0,p/iResolution.xy);}"))
        return 11;
    esc_terminal_render(t);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, after);
    if (memcmp(before, after, bytes) || glGetError() != GL_NO_ERROR)
        return 12;
    /* Every component of iResolution and host-provided iTime is observable. */
    if (!esc_terminal_set_custom_shader(t,
                                        "void mainImage(out vec4 c,in vec2 "
                                        "p){c=vec4(p.x/iResolution.x,iTime/4.,iResolution.z,1.);}"))
        return 13;
    esc_terminal_set_time(t, 2);
    esc_terminal_render(t);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, after);
    size_t mid = ((size_t)height / 2 * (size_t)width + (size_t)width / 2) * 3;
    if (after[mid] < 126 || after[mid] > 190 || after[mid + 1] < 126 || after[mid + 1] > 190 ||
        after[mid + 2] != 255 || glGetError() != GL_NO_ERROR)
        return 14;
    esc_terminal_set_time(t, 0);
    esc_terminal_render(t);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, after);
    if (after[mid + 1] != 0 || glGetError() != GL_NO_ERROR)
        return 15;
    if (!esc_terminal_set_custom_shader(t, NULL))
        return 16;
    esc_terminal_render(t);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, after);
    if (memcmp(before, after, bytes))
        return 17;
    free(before);
    free(after);
    (void)r;
    return 0;
}
static int check_aa_modes(esc_terminal *t, esc_renderer *r, esc_renderer_opts ro) {
    esc_terminal_reset(t);
    const char *sample = "\033[?25lAg";
    esc_terminal_write(t, (const uint8_t *)sample, strlen(sample));
    for (int linear = 0; linear <= 1; ++linear) {
        for (int aa = 0; aa <= 1; ++aa) {
            esc_terminal_attach_renderer(t, NULL);
            r->vt->shutdown(r->self);
            ro.antialias = aa != 0;
            ro.use_linear_blending = linear != 0;
            ro.use_linear_correction = linear != 0;
            if (!r->vt->init(r->self, &ro))
                return 20;
            esc_terminal_attach_renderer(t, r);
            esc_terminal_render(t);
            uint8_t pixels[128 * 80 * 3];
            /* Top-left contains only white text on black, with cursor hidden. */
            glReadPixels(0, ro.framebuffer_height - 80, 128, 80, GL_RGB, GL_UNSIGNED_BYTE, pixels);
            size_t gray = 0, white = 0;
            for (size_t i = 0; i < sizeof pixels; ++i) {
                if (pixels[i] > 2 && pixels[i] < 253)
                    ++gray;
                if (pixels[i] >= 253)
                    ++white;
            }
            if (!white || (aa ? gray == 0 : gray != 0))
                return 21;
            int result = check_post_pixels(t, r, ro.framebuffer_width, ro.framebuffer_height);
            if (result)
                return result;
            /* A non-endpoint color must survive the scene-to-display conversion. */
            const char *background = "\033[48;2;16;64;192m\033[2J";
            esc_terminal_write(t, (const uint8_t *)background, strlen(background));
            esc_terminal_render(t);
            uint8_t color[3];
            glReadPixels(1, ro.framebuffer_height - 1, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, color);
            if (abs((int)color[0] - 16) > 2 || abs((int)color[1] - 64) > 2 ||
                abs((int)color[2] - 192) > 2 || glGetError() != GL_NO_ERROR)
                return 22;
            esc_terminal_reset(t);
            esc_terminal_write(t, (const uint8_t *)sample, strlen(sample));
        }
    }
    return 0;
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
    ro.antialias = true;
    ro.use_linear_blending = true;
    ro.use_linear_correction = true;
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
    int post_result = check_post_pixels(t, renderer, 1000, 480);
    if (post_result) {
        fprintf(stderr, "post pixels: %d\n", post_result);
        return post_result;
    }
    esc_terminal_selection_begin(t, 0, 0, ESC_SEL_WORD);
    char *selected = esc_terminal_selection_text(t);
    if (!selected || !strstr(selected, "ESCapade"))
        return 5;
    esc_string_free(selected);
    esc_terminal_render(t);
    esc_font_set_size(fonts, 24, 2);
    esc_terminal_resize(t, 30, 6);
    esc_terminal_render(t);
    esc_terminal_selection_clear(t);
    renderer->vt->resize(renderer->self, 920, 440);
    post_result = check_post_pixels(t, renderer, 920, 440);
    if (post_result) {
        fprintf(stderr, "DPI/resize post pixels: %d\n", post_result);
        return post_result;
    }
    post_result = check_aa_modes(t, renderer, ro);
    if (post_result) {
        fprintf(stderr, "AA/color pixels: %d\n", post_result);
        return post_result;
    }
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
         "AA on/off, linear/sRGB color, identity post pixels, shader resolution/time and teardown");
    return 0;
}
