/*
 * renderer_gl.c — OpenGL 3.3 core backend.
 *
 * Scope (v1):
 *   - Loads GL function pointers via host-supplied loader (glfwGetProcAddress
 *     or equivalent). Zero external GL-loader dependency.
 *   - Globals via std140 UBO at binding 0 (matches shaders/common.glsl).
 *   - Cell background pass: instanced quads (one instance per cell with a
 *     non-zero color) sourced from a per-frame VBO.
 *   - Post-process pass: scene rendered into an FBO color attachment, then
 *     composited to the default framebuffer via the post-process program
 *     (default identity, hot-swappable via set_custom_shader).
 *   - Shared FreeType/HarfBuzz glyph preparation and generation-safe atlas caching.
 */

#define ESC_BUILDING 1

#include "escapade/escapade_renderer.h"
#include "internal.h"
#include "shaders_embed.h"
#include "text.h"
#include "renderer_batch.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Minimal GL types & constants we depend on ---------------------- */

typedef unsigned int GLenum;
typedef unsigned int GLbitfield;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef char GLchar;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef ptrdiff_t GLintptr;
typedef ptrdiff_t GLsizeiptr;

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NO_ERROR 0
#define GL_TRIANGLE_STRIP 0x0005
#define GL_TRIANGLES 0x0004
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RGBA 0x1908
#define GL_RGBA8 0x8058
#define GL_SRGB8_ALPHA8 0x8C43
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#define GL_RED 0x1903
#define GL_R8 0x8229
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_LINEAR 0x2601
#define GL_NEAREST 0x2600
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_BLEND 0x0BE2
#define GL_SRC_ALPHA 0x0302
#define GL_ONE 1
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_ARRAY_BUFFER 0x8892
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNSIGNED_INT 0x1405

/* ---- Function pointer table ----------------------------------------- */

typedef void (*PFN_glClear)(GLbitfield);
typedef void (*PFN_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (*PFN_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void (*PFN_glEnable)(GLenum);
typedef void (*PFN_glDisable)(GLenum);
typedef void (*PFN_glBlendFunc)(GLenum, GLenum);
typedef void (*PFN_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);

typedef void (*PFN_glGenBuffers)(GLsizei, GLuint *);
typedef void (*PFN_glDeleteBuffers)(GLsizei, const GLuint *);
typedef void (*PFN_glBindBuffer)(GLenum, GLuint);
typedef void (*PFN_glBufferData)(GLenum, GLsizeiptr, const void *, GLenum);
typedef void (*PFN_glBufferSubData)(GLenum, GLintptr, GLsizeiptr, const void *);
typedef void (*PFN_glBindBufferBase)(GLenum, GLuint, GLuint);

typedef void (*PFN_glGenVertexArrays)(GLsizei, GLuint *);
typedef void (*PFN_glDeleteVertexArrays)(GLsizei, const GLuint *);
typedef void (*PFN_glBindVertexArray)(GLuint);
typedef void (*PFN_glEnableVertexAttribArray)(GLuint);
typedef void (*PFN_glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
typedef void (*PFN_glVertexAttribDivisor)(GLuint, GLuint);

typedef GLuint (*PFN_glCreateShader)(GLenum);
typedef void (*PFN_glDeleteShader)(GLuint);
typedef void (*PFN_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void (*PFN_glCompileShader)(GLuint);
typedef void (*PFN_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void (*PFN_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);

typedef GLuint (*PFN_glCreateProgram)(void);
typedef void (*PFN_glDeleteProgram)(GLuint);
typedef void (*PFN_glAttachShader)(GLuint, GLuint);
typedef void (*PFN_glLinkProgram)(GLuint);
typedef void (*PFN_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void (*PFN_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void (*PFN_glUseProgram)(GLuint);
typedef GLuint (*PFN_glGetUniformBlockIndex)(GLuint, const GLchar *);
typedef void (*PFN_glUniformBlockBinding)(GLuint, GLuint, GLuint);
typedef GLint (*PFN_glGetUniformLocation)(GLuint, const GLchar *);
typedef void (*PFN_glUniform1i)(GLint, GLint);
typedef void (*PFN_glUniform1f)(GLint, GLfloat);
typedef void (*PFN_glUniform2f)(GLint, GLfloat, GLfloat);
typedef void (*PFN_glUniform3f)(GLint, GLfloat, GLfloat, GLfloat);

typedef void (*PFN_glDrawArrays)(GLenum, GLint, GLsizei);
typedef void (*PFN_glDrawArraysInstanced)(GLenum, GLint, GLsizei, GLsizei);

typedef void (*PFN_glGenFramebuffers)(GLsizei, GLuint *);
typedef void (*PFN_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void (*PFN_glBindFramebuffer)(GLenum, GLuint);
typedef GLenum (*PFN_glCheckFramebufferStatus)(GLenum);
typedef void (*PFN_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);

typedef void (*PFN_glGenTextures)(GLsizei, GLuint *);
typedef void (*PFN_glDeleteTextures)(GLsizei, const GLuint *);
typedef void (*PFN_glBindTexture)(GLenum, GLuint);
typedef void (*PFN_glActiveTexture)(GLenum);
typedef void (*PFN_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum,
                                 const void *);
typedef void (*PFN_glTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum,
                                    const void *);
typedef void (*PFN_glTexParameteri)(GLenum, GLenum, GLint);
typedef void (*PFN_glPixelStorei)(GLenum, GLint);
typedef void (*PFN_glVertexAttribIPointer)(GLuint, GLint, GLenum, GLsizei, const void *);

typedef GLenum (*PFN_glGetError)(void);

typedef struct {
    PFN_glClear Clear;
    PFN_glClearColor ClearColor;
    PFN_glViewport Viewport;
    PFN_glEnable Enable;
    PFN_glDisable Disable;
    PFN_glBlendFunc BlendFunc;
    PFN_glBlendFuncSeparate BlendFuncSeparate;
    PFN_glGenBuffers GenBuffers;
    PFN_glDeleteBuffers DeleteBuffers;
    PFN_glBindBuffer BindBuffer;
    PFN_glBufferData BufferData;
    PFN_glBufferSubData BufferSubData;
    PFN_glBindBufferBase BindBufferBase;
    PFN_glGenVertexArrays GenVertexArrays;
    PFN_glDeleteVertexArrays DeleteVertexArrays;
    PFN_glBindVertexArray BindVertexArray;
    PFN_glEnableVertexAttribArray EnableVertexAttribArray;
    PFN_glVertexAttribPointer VertexAttribPointer;
    PFN_glVertexAttribDivisor VertexAttribDivisor;
    PFN_glCreateShader CreateShader;
    PFN_glDeleteShader DeleteShader;
    PFN_glShaderSource ShaderSource;
    PFN_glCompileShader CompileShader;
    PFN_glGetShaderiv GetShaderiv;
    PFN_glGetShaderInfoLog GetShaderInfoLog;
    PFN_glCreateProgram CreateProgram;
    PFN_glDeleteProgram DeleteProgram;
    PFN_glAttachShader AttachShader;
    PFN_glLinkProgram LinkProgram;
    PFN_glGetProgramiv GetProgramiv;
    PFN_glGetProgramInfoLog GetProgramInfoLog;
    PFN_glUseProgram UseProgram;
    PFN_glGetUniformBlockIndex GetUniformBlockIndex;
    PFN_glUniformBlockBinding UniformBlockBinding;
    PFN_glGetUniformLocation GetUniformLocation;
    PFN_glUniform1i Uniform1i;
    PFN_glUniform1f Uniform1f;
    PFN_glUniform2f Uniform2f;
    PFN_glUniform3f Uniform3f;
    PFN_glDrawArrays DrawArrays;
    PFN_glDrawArraysInstanced DrawArraysInstanced;
    PFN_glGenFramebuffers GenFramebuffers;
    PFN_glDeleteFramebuffers DeleteFramebuffers;
    PFN_glBindFramebuffer BindFramebuffer;
    PFN_glCheckFramebufferStatus CheckFramebufferStatus;
    PFN_glFramebufferTexture2D FramebufferTexture2D;
    PFN_glGenTextures GenTextures;
    PFN_glDeleteTextures DeleteTextures;
    PFN_glBindTexture BindTexture;
    PFN_glActiveTexture ActiveTexture;
    PFN_glTexImage2D TexImage2D;
    PFN_glTexSubImage2D TexSubImage2D;
    PFN_glTexParameteri TexParameteri;
    PFN_glPixelStorei PixelStorei;
    PFN_glVertexAttribIPointer VertexAttribIPointer;
    PFN_glGetError GetError;
} esc_gl_api;

#define GL_LOAD(api, loader, name)                                                                 \
    do {                                                                                           \
        void *address = loader("gl" #name);                                                        \
        _Static_assert(sizeof((api)->name) == sizeof(address), "GL loader pointer ABI");           \
        memcpy(&(api)->name, &address, sizeof(address));                                           \
    } while (0)

static bool esc_gl_load(esc_gl_api *api, void *(*loader)(const char *)) {
    if (!loader)
        return false;
    GL_LOAD(api, loader, Clear);
    GL_LOAD(api, loader, ClearColor);
    GL_LOAD(api, loader, Viewport);
    GL_LOAD(api, loader, Enable);
    GL_LOAD(api, loader, Disable);
    GL_LOAD(api, loader, BlendFunc);
    GL_LOAD(api, loader, BlendFuncSeparate);
    GL_LOAD(api, loader, GenBuffers);
    GL_LOAD(api, loader, DeleteBuffers);
    GL_LOAD(api, loader, BindBuffer);
    GL_LOAD(api, loader, BufferData);
    GL_LOAD(api, loader, BufferSubData);
    GL_LOAD(api, loader, BindBufferBase);
    GL_LOAD(api, loader, GenVertexArrays);
    GL_LOAD(api, loader, DeleteVertexArrays);
    GL_LOAD(api, loader, BindVertexArray);
    GL_LOAD(api, loader, EnableVertexAttribArray);
    GL_LOAD(api, loader, VertexAttribPointer);
    GL_LOAD(api, loader, VertexAttribDivisor);
    GL_LOAD(api, loader, CreateShader);
    GL_LOAD(api, loader, DeleteShader);
    GL_LOAD(api, loader, ShaderSource);
    GL_LOAD(api, loader, CompileShader);
    GL_LOAD(api, loader, GetShaderiv);
    GL_LOAD(api, loader, GetShaderInfoLog);
    GL_LOAD(api, loader, CreateProgram);
    GL_LOAD(api, loader, DeleteProgram);
    GL_LOAD(api, loader, AttachShader);
    GL_LOAD(api, loader, LinkProgram);
    GL_LOAD(api, loader, GetProgramiv);
    GL_LOAD(api, loader, GetProgramInfoLog);
    GL_LOAD(api, loader, UseProgram);
    GL_LOAD(api, loader, GetUniformBlockIndex);
    GL_LOAD(api, loader, UniformBlockBinding);
    GL_LOAD(api, loader, GetUniformLocation);
    GL_LOAD(api, loader, Uniform1i);
    GL_LOAD(api, loader, Uniform1f);
    GL_LOAD(api, loader, Uniform2f);
    GL_LOAD(api, loader, Uniform3f);
    GL_LOAD(api, loader, DrawArrays);
    GL_LOAD(api, loader, DrawArraysInstanced);
    GL_LOAD(api, loader, GenFramebuffers);
    GL_LOAD(api, loader, DeleteFramebuffers);
    GL_LOAD(api, loader, BindFramebuffer);
    GL_LOAD(api, loader, CheckFramebufferStatus);
    GL_LOAD(api, loader, FramebufferTexture2D);
    GL_LOAD(api, loader, GenTextures);
    GL_LOAD(api, loader, DeleteTextures);
    GL_LOAD(api, loader, BindTexture);
    GL_LOAD(api, loader, ActiveTexture);
    GL_LOAD(api, loader, TexImage2D);
    GL_LOAD(api, loader, TexParameteri);
    GL_LOAD(api, loader, TexSubImage2D);
    GL_LOAD(api, loader, PixelStorei);
    GL_LOAD(api, loader, VertexAttribIPointer);
    GL_LOAD(api, loader, GetError);

    /* The handful we actually depend on for first-frame draw must resolve. */
    return api->Clear && api->ClearColor && api->Viewport && api->Enable && api->Disable &&
           api->BlendFuncSeparate && api->GenBuffers && api->DeleteBuffers && api->BindBuffer &&
           api->BufferData && api->BufferSubData && api->BindBufferBase && api->GenVertexArrays &&
           api->DeleteVertexArrays && api->BindVertexArray && api->EnableVertexAttribArray &&
           api->VertexAttribPointer && api->VertexAttribIPointer && api->VertexAttribDivisor &&
           api->CreateShader && api->DeleteShader && api->ShaderSource && api->CompileShader &&
           api->GetShaderiv && api->GetShaderInfoLog && api->CreateProgram && api->DeleteProgram &&
           api->AttachShader && api->LinkProgram && api->GetProgramiv && api->GetProgramInfoLog &&
           api->UseProgram && api->GetUniformBlockIndex && api->UniformBlockBinding &&
           api->GetUniformLocation && api->Uniform1i && api->Uniform1f && api->Uniform2f && api->Uniform3f &&
           api->DrawArrays && api->DrawArraysInstanced && api->GenFramebuffers &&
           api->DeleteFramebuffers && api->BindFramebuffer && api->CheckFramebufferStatus &&
           api->FramebufferTexture2D && api->GenTextures && api->DeleteTextures &&
           api->BindTexture && api->ActiveTexture && api->TexImage2D && api->TexSubImage2D &&
           api->TexParameteri && api->PixelStorei && api->GetError;
}

/* ---- Globals UBO layout (matches shaders/common.glsl) -------------- */

typedef struct {
    float projection[16]; /* mat4 */
    float screen_size_px[2];
    float cell_size_px[2];
    float grid_size[2];
    float grid_padding[2];
    float default_bg[4];
    float default_fg[4];
    float cursor_color[4];
    float cursor_xy[2];
    int cursor_style;
    int cursor_visible;
    float min_contrast;
    float pad_a;
    float pad_b;
    float pad_c;
} esc_gl_globals;

/* Per-instance vertex layout for cell_bg. Matches cell_bg.v.glsl. */
typedef struct {
    float grid_x, grid_y;
    float color[4];
} esc_gl_bg_inst;

/* Per-instance vertex layout for cell_text. Matches cell_text.v.glsl
 * attribute order exactly (locations 0..7); std140 not in play here, this
 * is just packed vertex data. */
typedef esc_text_instance esc_gl_text_inst;

/* ---- Backend state -------------------------------------------------- */

typedef struct {
    esc_gl_api gl;
    esc_renderer_opts opts;
    float time_seconds;
    int32_t fb_w, fb_h;

    bool initialized;
    bool in_frame;

    /* Programs */
    GLuint prog_cell_bg;
    GLuint prog_cell_text;
    GLuint prog_post;

    /* Geometry */
    GLuint vao_cell_bg;
    GLuint vbo_cell_bg;
    size_t vbo_cell_bg_capacity; /* bytes */

    GLuint vao_cell_text;
    GLuint vbo_cell_text;
    size_t vbo_cell_text_capacity; /* bytes */

    GLuint vao_post; /* empty VAO; verts hardcoded */

    /* Builtin glyph atlas (R8). One row of (1 + 95) cells: column 0 holds
     * the fallback glyph (hollow box), columns 1..95 hold ASCII 32..126. */
    void *bg_scratch;
    size_t bg_capacity;
    esc_text *text;
    GLuint tex_atlas;
    int32_t atlas_w_px;
    int32_t atlas_h_px;
    GLint text_loc_atlas_size; /* uniform "u_atlas_size_px" */

    /* Globals UBO */
    GLuint ubo_globals;

    /* Scene FBO + color texture */
    GLuint fbo_scene;
    GLuint tex_scene;
    int32_t tex_scene_w, tex_scene_h;

    /* Custom post-process shader (replaces prog_post when set). */
    char *custom_post_src;
} esc_renderer_gl;

/* ---- GLSL preamble assembly ----------------------------------------- */

static char *esc_strdup_(const char *s) {
    if (!s)
        return NULL;
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (!p)
        return NULL;
    memcpy(p, s, n + 1);
    return p;
}

/* Assemble: #version + specialization defines + common.glsl + body. */
static char *esc_gl_assemble_source(const esc_renderer_gl *g, const char *body,
                                    bool include_common) {
    /* Worst-case bound: header + common + body + slack. */
    size_t cap = 4096 + strlen(body) + (include_common ? strlen(esc_shader_common) : 0);
    char *buf = (char *)malloc(cap);
    if (!buf)
        return NULL;
    int n = 0;
    n += snprintf(buf + n, cap - n, "#version 330 core\n");
    if (g->opts.use_linear_blending)
        n += snprintf(buf + n, cap - n, "#define ESC_USE_LINEAR_BLENDING 1\n");
    if (g->opts.use_linear_correction)
        n += snprintf(buf + n, cap - n, "#define ESC_USE_LINEAR_CORRECTION 1\n");
    if (g->opts.use_display_p3)
        n += snprintf(buf + n, cap - n, "#define ESC_USE_DISPLAY_P3 1\n");
    if (g->opts.use_msdf)
        n += snprintf(buf + n, cap - n, "#define ESC_USE_MSDF 1\n");
    if (g->opts.has_color_glyphs)
        n += snprintf(buf + n, cap - n, "#define ESC_HAS_COLOR_GLYPHS 1\n");
    if (include_common)
        n += snprintf(buf + n, cap - n, "%s\n", esc_shader_common);
    n += snprintf(buf + n, cap - n, "%s\n", body);
    (void)n;
    return buf;
}

static GLuint esc_gl_compile(const esc_gl_api *gl, GLenum stage, const char *src) {
    GLuint sh = gl->CreateShader(stage);
    if (!sh)
        return 0;
    const GLchar *p = (const GLchar *)src;
    gl->ShaderSource(sh, 1, &p, NULL);
    gl->CompileShader(sh);
    GLint ok = 0;
    gl->GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei n = 0;
        gl->GetShaderInfoLog(sh, sizeof log, &n, log);
        fprintf(stderr, "escapade[gl]: shader compile failed (stage=0x%x):\n%.*s\nsource:\n%s\n",
                stage, (int)n, log, src);
        gl->DeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint esc_gl_link(const esc_gl_api *gl, GLuint vs, GLuint fs) {
    GLuint prog = gl->CreateProgram();
    if (!prog)
        return 0;
    gl->AttachShader(prog, vs);
    gl->AttachShader(prog, fs);
    gl->LinkProgram(prog);
    GLint ok = 0;
    gl->GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei n = 0;
        gl->GetProgramInfoLog(prog, sizeof log, &n, log);
        fprintf(stderr, "escapade[gl]: program link failed:\n%.*s\n", (int)n, log);
        gl->DeleteProgram(prog);
        return 0;
    }
    return prog;
}

static GLuint esc_gl_build_program(esc_renderer_gl *g, const char *vsrc, const char *fsrc,
                                   bool include_common) {
    char *vfull = esc_gl_assemble_source(g, vsrc, include_common);
    char *ffull = esc_gl_assemble_source(g, fsrc, include_common);
    if (!vfull || !ffull) {
        free(vfull);
        free(ffull);
        return 0;
    }
    GLuint vs = esc_gl_compile(&g->gl, GL_VERTEX_SHADER, vfull);
    GLuint fs = esc_gl_compile(&g->gl, GL_FRAGMENT_SHADER, ffull);
    free(vfull);
    free(ffull);
    if (!vs || !fs) {
        if (vs)
            g->gl.DeleteShader(vs);
        if (fs)
            g->gl.DeleteShader(fs);
        return 0;
    }
    GLuint prog = esc_gl_link(&g->gl, vs, fs);
    g->gl.DeleteShader(vs);
    g->gl.DeleteShader(fs);
    if (!prog)
        return 0;

    /* Bind the Globals UBO to binding 0 in this program. */
    GLuint blk = g->gl.GetUniformBlockIndex(prog, "Globals");
    if (blk != (GLuint)-1)
        g->gl.UniformBlockBinding(prog, blk, 0);
    return prog;
}

/* ---- Projection matrix --------------------------------------------- */

static void esc_ortho2d(float *m, float w, float h) {
    /* Top-left origin, +Y down. Maps (0,0)..(w,h) -> NDC (-1,1)..(1,-1). */
    memset(m, 0, sizeof(float) * 16);
    m[0] = 2.0f / w;
    m[5] = -2.0f / h;
    m[10] = -1.0f;
    m[12] = -1.0f;
    m[13] = 1.0f;
    m[15] = 1.0f;
}

/* ---- FBO management ------------------------------------------------ */

static void esc_gl_destroy_scene_fbo(esc_renderer_gl *g) {
    if (g->fbo_scene)
        g->gl.DeleteFramebuffers(1, &g->fbo_scene);
    if (g->tex_scene)
        g->gl.DeleteTextures(1, &g->tex_scene);
    g->fbo_scene = 0;
    g->tex_scene = 0;
    g->tex_scene_w = g->tex_scene_h = 0;
}

static bool esc_gl_ensure_scene_fbo(esc_renderer_gl *g, int32_t w, int32_t h) {
    if (g->fbo_scene && g->tex_scene_w == w && g->tex_scene_h == h)
        return true;
    esc_gl_destroy_scene_fbo(g);
    if (w <= 0 || h <= 0)
        return false;

    g->gl.GenTextures(1, &g->tex_scene);
    g->gl.BindTexture(GL_TEXTURE_2D, g->tex_scene);
    g->gl.TexImage2D(GL_TEXTURE_2D, 0, g->opts.use_linear_blending ? GL_SRGB8_ALPHA8 : GL_RGBA8,
                     w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    g->gl.GenFramebuffers(1, &g->fbo_scene);
    g->gl.BindFramebuffer(GL_FRAMEBUFFER, g->fbo_scene);
    g->gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g->tex_scene,
                               0);
    GLenum status = g->gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    g->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "escapade[gl]: FBO incomplete (status=0x%x)\n", status);
        esc_gl_destroy_scene_fbo(g);
        return false;
    }
    g->tex_scene_w = w;
    g->tex_scene_h = h;
    return true;
}

/* ---- Cell BG geometry --------------------------------------------- */

static void esc_gl_init_cell_bg_geom(esc_renderer_gl *g) {
    g->gl.GenVertexArrays(1, &g->vao_cell_bg);
    g->gl.GenBuffers(1, &g->vbo_cell_bg);
    g->gl.BindVertexArray(g->vao_cell_bg);
    g->gl.BindBuffer(GL_ARRAY_BUFFER, g->vbo_cell_bg);
    /* Per-instance attribs: location 0 = grid_pos (vec2), 1 = color (vec4). */
    g->gl.EnableVertexAttribArray(0);
    g->gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(esc_gl_bg_inst),
                              (const void *)offsetof(esc_gl_bg_inst, grid_x));
    g->gl.VertexAttribDivisor(0, 1);
    g->gl.EnableVertexAttribArray(1);
    g->gl.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(esc_gl_bg_inst),
                              (const void *)offsetof(esc_gl_bg_inst, color));
    g->gl.VertexAttribDivisor(1, 1);
    g->gl.BindVertexArray(0);
}

/* Convert 0xRRGGBBAA -> floats. */
static void esc_color_unpack(uint32_t c, float out[4]) {
    out[0] = ((c >> 24) & 0xFF) / 255.0f;
    out[1] = ((c >> 16) & 0xFF) / 255.0f;
    out[2] = ((c >> 8) & 0xFF) / 255.0f;
    out[3] = ((c) & 0xFF) / 255.0f;
}

/* ---- Text pass: builtin atlas + geometry + draw -------------------- */

/* Build a (96 cells * 8 px) wide x 16 px tall R8 atlas from the embedded
 * VGA bitmap font. Column 0 is the fallback glyph; columns 1..95 are
 * ASCII 32..126 in order. Bit 7 of each row byte is the leftmost pixel. */
static bool esc_gl_init_text_atlas(esc_renderer_gl *g) {
    g->text = esc_text_create(g->opts.fonts, g->opts.atlas_size);
    if (!g->text)
        return false;
    int w, h, first, rows;
    const uint8_t *pixels = esc_text_atlas(g->text, &w, &h, &first, &rows);
    g->atlas_w_px = w;
    g->atlas_h_px = h;
    g->gl.GenTextures(1, &g->tex_atlas);
    g->gl.BindTexture(GL_TEXTURE_2D, g->tex_atlas);
    g->gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    g->gl.TexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g->gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

static void esc_gl_init_cell_text_geom(esc_renderer_gl *g) {
    g->gl.GenVertexArrays(1, &g->vao_cell_text);
    g->gl.GenBuffers(1, &g->vbo_cell_text);
    g->gl.BindVertexArray(g->vao_cell_text);
    g->gl.BindBuffer(GL_ARRAY_BUFFER, g->vbo_cell_text);

    const GLsizei stride = (GLsizei)sizeof(esc_gl_text_inst);

#define ESC_TXATTR_F(loc, n, field)                                                                \
    do {                                                                                           \
        g->gl.EnableVertexAttribArray((GLuint)(loc));                                              \
        g->gl.VertexAttribPointer((GLuint)(loc), (n), GL_FLOAT, GL_FALSE, stride,                  \
                                  (const void *)offsetof(esc_gl_text_inst, field));                \
        g->gl.VertexAttribDivisor((GLuint)(loc), 1);                                               \
    } while (0)

    ESC_TXATTR_F(0, 2, grid_x);
    ESC_TXATTR_F(1, 2, glyph_w);
    ESC_TXATTR_F(2, 2, bearing_x);
    ESC_TXATTR_F(3, 2, atlas_x);
    ESC_TXATTR_F(4, 2, atlas_w);
    ESC_TXATTR_F(5, 4, fg);
    ESC_TXATTR_F(6, 4, bg);
#undef ESC_TXATTR_F

    /* Integer attribute path for a_flags. */
    g->gl.EnableVertexAttribArray(7);
    g->gl.VertexAttribIPointer(7, 1, GL_UNSIGNED_INT, stride,
                               (const void *)offsetof(esc_gl_text_inst, flags));
    g->gl.VertexAttribDivisor(7, 1);

    g->gl.BindVertexArray(0);
}

/* Pack one text instance per cell whose codepoint is renderable. Returns
 * the instance count. Codepoints in [32, 126] map straight into the atlas;
 * everything else falls through to the fallback glyph at column 0 (or is
 * skipped when codepoint == 0 / space, which is just blank). */

/* Build instance buffer from a cell batch. Returns instance count. */
static size_t esc_gl_pack_bg_instances(const esc_cell_batch *batch, uint32_t default_bg,
                                       esc_gl_bg_inst *out) {
    size_t n = 0;
    for (int32_t r = 0; r < batch->rows; ++r) {
        for (int32_t c = 0; c < batch->cols; ++c) {
            const esc_cell *cell = &batch->cells[(size_t)r * (size_t)batch->cols + (size_t)c];
            uint32_t bg = cell->attrs.flags & ESC_ATTR_REVERSE ? cell->attrs.fg : cell->attrs.bg;
            if (bg == default_bg)
                continue;
            esc_color_unpack(bg, out[n].color);
            out[n].grid_x = (float)c;
            out[n].grid_y = (float)r;
            ++n;
        }
    }
    return n;
}

/* ---- vtable --------------------------------------------------------- */

static bool gl_init(void *self, const esc_renderer_opts *opts) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;
    if (!opts || g->initialized || opts->use_msdf || opts->has_color_glyphs)
        return false;
    g->opts = *opts;
    g->opts.fonts = NULL;
    if (!esc_gl_load(&g->gl, opts->gl_loader)) {
        fprintf(stderr, "escapade[gl]: failed to load GL functions\n");
        return false;
    }
    esc_font_set *defaults =
        opts->fonts
            ? esc_font_set_retain(opts->fonts)
            : esc_font_set_default(14, opts->device_pixel_ratio > 0 ? opts->device_pixel_ratio : 1);
    if (!defaults)
        return false;
    float cell_w, cell_h;
    esc_font_set_metrics(defaults, &cell_w, &cell_h, NULL);
    if (g->opts.cell_width_px <= 0)
        g->opts.cell_width_px = cell_w;
    if (g->opts.cell_height_px <= 0)
        g->opts.cell_height_px = cell_h;
    g->opts.fonts = defaults;
    g->fb_w = opts->framebuffer_width;
    g->fb_h = opts->framebuffer_height;

    /* Compile programs. */
    g->prog_cell_bg = esc_gl_build_program(g, esc_shader_cell_bg_v, esc_shader_cell_bg_f, true);
    if (!g->prog_cell_bg)
        return false;
    g->prog_cell_text =
        esc_gl_build_program(g, esc_shader_cell_text_v, esc_shader_cell_text_f, true);
    if (!g->prog_cell_text)
        return false;
    g->prog_post = esc_gl_build_program(g, esc_shader_post_v, esc_shader_post_f, false);
    if (!g->prog_post)
        return false;

    /* Geometry. */
    esc_gl_init_cell_bg_geom(g);
    esc_gl_init_cell_text_geom(g);
    g->gl.GenVertexArrays(1, &g->vao_post);

    /* Builtin glyph atlas. */
    bool text_ok = esc_gl_init_text_atlas(g);
    esc_font_set_destroy(g->opts.fonts);
    g->opts.fonts = NULL;
    if (!text_ok)
        return false;

    /* Bind atlas sampler + cache uniform location. */
    g->gl.UseProgram(g->prog_cell_text);
    GLint loc_atlas = g->gl.GetUniformLocation(g->prog_cell_text, "u_atlas");
    if (loc_atlas >= 0)
        g->gl.Uniform1i(loc_atlas, 0);
    GLint loc_aa = g->gl.GetUniformLocation(g->prog_cell_text, "u_antialias");
    if (loc_aa >= 0)
        g->gl.Uniform1i(loc_aa, opts->antialias ? 1 : 0);
    g->text_loc_atlas_size = g->gl.GetUniformLocation(g->prog_cell_text, "u_atlas_size_px");
    if (g->text_loc_atlas_size >= 0) {
        g->gl.Uniform2f(g->text_loc_atlas_size, (float)g->atlas_w_px, (float)g->atlas_h_px);
    }
    g->gl.UseProgram(0);

    /* Globals UBO. */
    g->gl.GenBuffers(1, &g->ubo_globals);
    g->gl.BindBuffer(GL_UNIFORM_BUFFER, g->ubo_globals);
    g->gl.BufferData(GL_UNIFORM_BUFFER, sizeof(esc_gl_globals), NULL, GL_DYNAMIC_DRAW);
    g->gl.BindBufferBase(GL_UNIFORM_BUFFER, 0, g->ubo_globals);

    /* Scene FBO. */
    if (!esc_gl_ensure_scene_fbo(g, g->fb_w, g->fb_h))
        return false;

    /* Bind iChannel0 sampler in post program to texture unit 0. */
    g->gl.UseProgram(g->prog_post);
    GLint loc = g->gl.GetUniformLocation(g->prog_post, "iChannel0");
    if (loc >= 0)
        g->gl.Uniform1i(loc, 0);
    g->gl.UseProgram(0);

    g->initialized = true;
    return true;
}

static void gl_shutdown(void *self) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;
    if (g->prog_cell_bg)
        g->gl.DeleteProgram(g->prog_cell_bg);
    if (g->prog_cell_text)
        g->gl.DeleteProgram(g->prog_cell_text);
    if (g->prog_post)
        g->gl.DeleteProgram(g->prog_post);
    if (g->vbo_cell_bg)
        g->gl.DeleteBuffers(1, &g->vbo_cell_bg);
    if (g->vao_cell_bg)
        g->gl.DeleteVertexArrays(1, &g->vao_cell_bg);
    if (g->vbo_cell_text)
        g->gl.DeleteBuffers(1, &g->vbo_cell_text);
    if (g->vao_cell_text)
        g->gl.DeleteVertexArrays(1, &g->vao_cell_text);
    if (g->vao_post)
        g->gl.DeleteVertexArrays(1, &g->vao_post);
    if (g->ubo_globals)
        g->gl.DeleteBuffers(1, &g->ubo_globals);
    esc_font_set_destroy(g->opts.fonts);
    g->opts.fonts = NULL;
    esc_text_destroy(g->text);
    g->text = NULL;
    if (g->tex_atlas)
        g->gl.DeleteTextures(1, &g->tex_atlas);
    esc_gl_destroy_scene_fbo(g);
    free(g->bg_scratch);
    free(g->custom_post_src);
    memset(g, 0, sizeof(*g));
}

static void gl_resize(void *self, int32_t fb_w, int32_t fb_h) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;
    g->fb_w = fb_w;
    g->fb_h = fb_h;
    esc_gl_ensure_scene_fbo(g, fb_w, fb_h);
}

static void gl_begin_frame(void *self) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;
    if (!g->initialized)
        return;
    g->in_frame = true;
    g->gl.BindFramebuffer(GL_FRAMEBUFFER, g->fbo_scene);
    if (g->opts.use_linear_blending)
        g->gl.Enable(GL_FRAMEBUFFER_SRGB);
    else
        g->gl.Disable(GL_FRAMEBUFFER_SRGB);
    g->gl.Viewport(0, 0, g->fb_w, g->fb_h);
    g->gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    g->gl.Clear(GL_COLOR_BUFFER_BIT);
    g->gl.Enable(GL_BLEND);
    g->gl.BlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

static void gl_draw_cells(void *self, const esc_cell_batch *batch) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;
    if (!g->in_frame || !esc_renderer_batch_valid(batch, sizeof(esc_gl_bg_inst), sizeof(esc_gl_text_inst)))
        return;
    g->time_seconds = batch->time_seconds;
    if (batch->fonts)
        esc_font_set_metrics(batch->fonts, &g->opts.cell_width_px, &g->opts.cell_height_px, NULL);

    /* Upload globals. */
    esc_gl_globals globals;
    memset(&globals, 0, sizeof globals);
    esc_ortho2d(globals.projection, (float)g->fb_w, (float)g->fb_h);
    globals.screen_size_px[0] = (float)g->fb_w;
    globals.screen_size_px[1] = (float)g->fb_h;
    globals.cell_size_px[0] = g->opts.cell_width_px;
    globals.cell_size_px[1] = g->opts.cell_height_px;
    globals.grid_size[0] = (float)batch->cols;
    globals.grid_size[1] = (float)batch->rows;
    globals.grid_padding[0] = 0.0f;
    globals.grid_padding[1] = 0.0f;
    globals.cursor_xy[0] = (float)batch->cursor_col;
    globals.cursor_xy[1] = (float)batch->cursor_row;
    globals.cursor_visible = batch->cursor_visible ? 1 : 0;
    globals.min_contrast = 1.0f;
    g->gl.BindBuffer(GL_UNIFORM_BUFFER, g->ubo_globals);
    g->gl.BufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(globals), &globals);

    /* Pack BG instances. */
    if (batch->cell_count > g->bg_capacity) {
        void *memory = realloc(g->bg_scratch, batch->cell_count * sizeof(esc_gl_bg_inst));
        if (!memory)
            return;
        g->bg_scratch = memory;
        g->bg_capacity = batch->cell_count;
    }
    esc_gl_bg_inst *inst = g->bg_scratch;
    if (!inst)
        return;
    size_t n = esc_gl_pack_bg_instances(batch, /*default_bg=*/0x000000FFu, inst);
    if (n > 0) {
        size_t bytes = n * sizeof(esc_gl_bg_inst);
        g->gl.BindBuffer(GL_ARRAY_BUFFER, g->vbo_cell_bg);
        if (bytes > g->vbo_cell_bg_capacity) {
            g->gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, inst, GL_DYNAMIC_DRAW);
            g->vbo_cell_bg_capacity = bytes;
        } else {
            g->gl.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, inst);
        }
        g->gl.UseProgram(g->prog_cell_bg);
        g->gl.BindVertexArray(g->vao_cell_bg);
        g->gl.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)n);
        g->gl.BindVertexArray(0);
        g->gl.UseProgram(0);
    }

    /* Text pass — one instance per cell with a renderable codepoint. */
    size_t tn = 0;
    const esc_gl_text_inst *tinst =
        esc_text_prepare(g->text, batch, g->opts.cell_width_px, g->opts.cell_height_px, &tn);
    int aw, ah, first, dirty;
    const uint8_t *pixels = esc_text_atlas(g->text, &aw, &ah, &first, &dirty);
    if (dirty) {
        g->gl.ActiveTexture(GL_TEXTURE0);
        g->gl.BindTexture(GL_TEXTURE_2D, g->tex_atlas);
        g->gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        g->gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, first, aw, dirty, GL_RED, GL_UNSIGNED_BYTE,
                            pixels + (size_t)first * (size_t)aw);
    }
    if (tn > 0) {
        size_t bytes = tn * sizeof(esc_gl_text_inst);
        g->gl.BindBuffer(GL_ARRAY_BUFFER, g->vbo_cell_text);
        if (bytes > g->vbo_cell_text_capacity) {
            g->gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, tinst, GL_DYNAMIC_DRAW);
            g->vbo_cell_text_capacity = bytes;
        } else {
            g->gl.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, tinst);
        }
        g->gl.UseProgram(g->prog_cell_text);
        g->gl.ActiveTexture(GL_TEXTURE0);
        g->gl.BindTexture(GL_TEXTURE_2D, g->tex_atlas);
        if (g->text_loc_atlas_size >= 0) {
            g->gl.Uniform2f(g->text_loc_atlas_size, (float)g->atlas_w_px, (float)g->atlas_h_px);
        }
        g->gl.BindVertexArray(g->vao_cell_text);
        g->gl.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)tn);
        g->gl.BindVertexArray(0);
        g->gl.UseProgram(0);
    }
}

static void gl_end_frame(void *self) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;
    if (!g->in_frame)
        return;
    g->in_frame = false;

    /* Composite scene -> default framebuffer via post-process program. */
    g->gl.Disable(GL_BLEND);
    g->gl.Disable(GL_FRAMEBUFFER_SRGB);
    g->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    g->gl.Viewport(0, 0, g->fb_w, g->fb_h);
    g->gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    g->gl.Clear(GL_COLOR_BUFFER_BIT);
    g->gl.UseProgram(g->prog_post);
    g->gl.ActiveTexture(GL_TEXTURE0);
    g->gl.BindTexture(GL_TEXTURE_2D, g->tex_scene);
    /* Update common shadertoy uniforms if present. */
    GLint loc;
    if ((loc = g->gl.GetUniformLocation(g->prog_post, "iResolution")) >= 0)
        g->gl.Uniform3f(loc, (float)g->fb_w, (float)g->fb_h, 1.0f);
    if ((loc = g->gl.GetUniformLocation(g->prog_post, "iTime")) >= 0)
        g->gl.Uniform1f(loc, g->time_seconds);
    g->gl.BindVertexArray(g->vao_post);
    g->gl.DrawArrays(GL_TRIANGLES, 0, 3);
    g->gl.BindVertexArray(0);
    g->gl.UseProgram(0);
}

static bool gl_set_custom_shader(void *self, const char *glsl_source) {
    esc_renderer_gl *g = (esc_renderer_gl *)self;

    /* Cache the source so the host can re-fetch / re-link if specialization changes. */
    free(g->custom_post_src);
    g->custom_post_src = NULL;

    if (!glsl_source) {
        /* Restore default identity post pass. */
        if (g->prog_post)
            g->gl.DeleteProgram(g->prog_post);
        g->prog_post = esc_gl_build_program(g, esc_shader_post_v, esc_shader_post_f, false);
        return g->prog_post != 0;
    }

    g->custom_post_src = esc_strdup_(glsl_source);

    /* Build a fragment by prepending the shadertoy_prefix to the user body. */
    size_t plen = strlen(esc_shader_shadertoy_prefix);
    size_t blen = strlen(glsl_source);
    char *combined = (char *)malloc(plen + blen + 2);
    if (!combined)
        return false;
    memcpy(combined, esc_shader_shadertoy_prefix, plen);
    combined[plen] = '\n';
    memcpy(combined + plen + 1, glsl_source, blen + 1);

    GLuint new_prog = esc_gl_build_program(g, esc_shader_post_v, combined, false);
    free(combined);
    if (!new_prog)
        return false;

    if (g->prog_post)
        g->gl.DeleteProgram(g->prog_post);
    g->prog_post = new_prog;

    /* Re-bind sampler. */
    g->gl.UseProgram(g->prog_post);
    GLint loc = g->gl.GetUniformLocation(g->prog_post, "iChannel0");
    if (loc >= 0)
        g->gl.Uniform1i(loc, 0);
    g->gl.UseProgram(0);
    return true;
}

static const esc_renderer_vtbl ESC_GL_VTBL = {
    .init = gl_init,
    .shutdown = gl_shutdown,
    .resize = gl_resize,
    .begin_frame = gl_begin_frame,
    .draw_cells = gl_draw_cells,
    .end_frame = gl_end_frame,
    .set_custom_shader = gl_set_custom_shader,
    .upload_glyph = NULL,
};

ESC_API esc_renderer *esc_renderer_gl_create(void) {
    esc_renderer *r = (esc_renderer *)calloc(1, sizeof(esc_renderer));
    esc_renderer_gl *g = (esc_renderer_gl *)calloc(1, sizeof(esc_renderer_gl));
    if (!r || !g) {
        free(r);
        free(g);
        return NULL;
    }
    r->vt = &ESC_GL_VTBL;
    r->self = g;
    return r;
}

ESC_API void esc_renderer_gl_destroy(esc_renderer *r) {
    if (!r)
        return;
    if (r->self) {
        gl_shutdown(r->self);
        free(r->self);
    }
    free(r);
}
