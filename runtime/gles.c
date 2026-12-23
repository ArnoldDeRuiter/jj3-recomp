/* Unreal's OpenGLDrv on OpenGL ES 2.0: the 1.x calls it can make (decisions §17), as one vertex buffer and one small shader. */
#include "gles.h"
#include <SDL.h>
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <SDL_opengles2.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_CALLS(X) X(ActiveTexture) X(AttachShader) X(BindAttribLocation) X(BindBuffer) X(BindFramebuffer) X(BindRenderbuffer) X(BindTexture) \
    X(BlendFunc) X(BufferData) X(CheckFramebufferStatus) X(Clear) X(ClearColor) X(ClearDepthf) X(ColorMask) X(CompileShader) X(CreateProgram) X(CreateShader) \
    X(DeleteTextures) X(DepthFunc) X(DepthMask) X(DepthRangef) X(Disable) X(DrawArrays) X(Enable) X(EnableVertexAttribArray) X(FramebufferRenderbuffer) \
    X(FramebufferTexture2D) X(GenBuffers) X(GenFramebuffers) X(GenRenderbuffers) X(GenTextures) X(GetProgramiv) X(GetShaderInfoLog) X(GetUniformLocation) \
    X(LinkProgram) X(PixelStorei) X(ReadPixels) X(RenderbufferStorage) X(ShaderSource) X(TexImage2D) X(TexParameteri) X(TexSubImage2D) X(Uniform1f) \
    X(Uniform1i) X(UniformMatrix4fv) X(UseProgram) X(VertexAttribPointer) X(Viewport)
#define FIELD(name) __typeof__(gl##name) *name;
static struct { HOST_CALLS(FIELD) } gl;

enum { GL_1X_MODELVIEW = 0x1700, GL_1X_PROJECTION, GL_1X_MODULATE = 0x2100, GL_1X_TEXTURE_ENV = 0x2300, GL_1X_TEXTURE_ENV_MODE = 0x2200,
       GL_1X_SMOOTH = 0x1D01, GL_1X_ALPHA_TEST = 0x0BC0, DEPTH_24 = 0x81A6, DEPTH_STENCIL = 0x84F9, DEPTH_STENCIL_POINT = 0x821A };
enum { MOST_VERTICES = 6144, LIT = 1, ALPHA_TESTED = 2, TEXTURED = 4, PROGRAMS = 8 };
typedef struct { float at[3], colour[4], tex[4]; } Vertex;
typedef struct { GLuint id; GLint matrix, light; float set_light; int set_matrix; } Program;

static Vertex g_vertex[MOST_VERTICES], g_now_vertex = { .colour = { 1, 1, 1, 1 } }, g_first, g_last;
static int g_count, g_lines, g_mode, g_in_polygon;       /* g_in_polygon counts the vertices since glBegin */
static Program g_program[PROGRAMS];
static float g_matrix[2][16], g_product[16];             /* modelview and projection */
static int g_which, g_matrix_age = 1;
static float g_light = 1;
static GLuint g_framebuffer, g_picture, g_depth, g_menu_texture;
static int g_width, g_height;

/* What the game has set, to put it back after the runtime's own drawing. */
static struct {
    int unit, textured[2], alpha, blend, depth;
    GLuint texture[2];
    GLenum from, to, depth_func;
    GLboolean mask, write[4];
    float near, far;
    GLint view[4];
} g = { .depth_func = GL_LESS, .from = GL_ONE, .to = GL_ZERO, .mask = 1, .write = { 1, 1, 1, 1 }, .far = 1 };

static _Noreturn void unknown(const char *what, uint32_t value)
{
    hle_fatal("OpenGL ES: %s %04X is not done", what, value);
    abort();
}

static void multiply(float *to, const float *a, const float *b)
{
    float r[16];
    for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) r[4 * c + i] = a[i] * b[4 * c] + a[4 + i] * b[4 * c + 1] + a[8 + i] * b[4 * c + 2] + a[12 + i] * b[4 * c + 3];
    memcpy(to, r, sizeof r);
}

static GLuint shader(GLenum kind, const char *settings, const char *text)
{
    const char *const parts[2] = { settings, text };
    const GLuint id = gl.CreateShader(kind);
    gl.ShaderSource(id, 2, parts, NULL);
    gl.CompileShader(id);
    return id;
}

static Program *program(int kind)
{
    Program *p = &g_program[kind];
    if (p->id) { gl.UseProgram(p->id); return p; }
    char settings[128];
    snprintf(settings, sizeof settings, "%s%s%s", kind & LIT ? "#define LIT\n" : "", kind & ALPHA_TESTED ? "#define ALPHA_TESTED\n" : "", kind & TEXTURED ? "#define TEXTURED\n" : "");
    const GLuint vertex = shader(GL_VERTEX_SHADER, settings,
        "attribute vec3 at; attribute vec4 colour, tex; uniform mat4 matrix; varying vec4 c, t;\n"
        "void main() { gl_Position = matrix * vec4(at, 1.0); c = colour; t = tex; }\n");
    const GLuint fragment = shader(GL_FRAGMENT_SHADER, settings,
        "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
        "varying vec4 c, t; uniform sampler2D picture, lights; uniform float light;\n"
        "void main() {\n vec4 o = c;\n"
        "#ifdef TEXTURED\n o *= texture2D(picture, t.xy);\n#endif\n"
        "#ifdef LIT\n vec4 l = texture2D(lights, t.zw); o *= vec4(l.rgb * light, l.a);\n#endif\n"
        "#ifdef ALPHA_TESTED\n if (o.a <= 0.5) discard;\n#endif\n gl_FragColor = o;\n}\n");
    p->id = gl.CreateProgram();
    gl.AttachShader(p->id, vertex), gl.AttachShader(p->id, fragment);
    gl.BindAttribLocation(p->id, 0, "at"), gl.BindAttribLocation(p->id, 1, "colour"), gl.BindAttribLocation(p->id, 2, "tex");
    gl.LinkProgram(p->id);
    GLint good = 0;
    gl.GetProgramiv(p->id, GL_LINK_STATUS, &good);
    if (!good) {
        char log[1024] = "";
        gl.GetShaderInfoLog(vertex, sizeof log, NULL, log);
        if (!*log) gl.GetShaderInfoLog(fragment, sizeof log, NULL, log);
        hle_fatal("OpenGL ES: shader %d does not build: %s", kind, log);
    }
    gl.UseProgram(p->id);
    p->matrix = gl.GetUniformLocation(p->id, "matrix"), p->light = gl.GetUniformLocation(p->id, "light");
    gl.Uniform1i(gl.GetUniformLocation(p->id, "picture"), 0), gl.Uniform1i(gl.GetUniformLocation(p->id, "lights"), 1);
    return p;
}

static void draw(const Vertex *v, int count, GLenum mode)
{
    gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)count * sizeof *v), v, GL_STREAM_DRAW);
    gl.DrawArrays(mode, 0, count);
}

/* Polygons wait here until something they are drawn with changes. */
static void flush(void)
{
    if (!g_count) return;
    Program *p = program((g.textured[1] ? LIT : 0) | (g.alpha ? ALPHA_TESTED : 0) | (g.textured[0] ? TEXTURED : 0));
    if (p->set_matrix != g_matrix_age) {
        multiply(g_product, g_matrix[1], g_matrix[0]);
        if (g.near > g.far) for (int c = 0; c < 4; c++) g_product[4 * c + 2] = -g_product[4 * c + 2];
        gl.UniformMatrix4fv(p->matrix, 1, 0, g_product), p->set_matrix = g_matrix_age;
    }
    if (p->set_light != g_light) gl.Uniform1f(p->light, g_light), p->set_light = g_light;
    draw(g_vertex, g_count, g_lines ? GL_LINES : GL_TRIANGLES);
    g_count = 0;
}

static void able(GLenum what, int on) { if (on) gl.Enable(what); else gl.Disable(what); }

static void bind(int unit, GLuint texture) { gl.ActiveTexture(GL_TEXTURE0 + (GLenum)unit), gl.BindTexture(GL_TEXTURE_2D, texture); }

/* Every second frame the game asks for a range from 1 down to 0.5, which WebGL refuses: swapped here, and mirrored in flush(). */
static void depth_range(void) { if (g.near > g.far) gl.DepthRangef(g.far, g.near); else gl.DepthRangef(g.near, g.far); }

static void put_back(void)
{
    bind(1, g.texture[1]), bind(0, g.texture[0]);
    able(GL_BLEND, g.blend), able(GL_DEPTH_TEST, g.depth);
    gl.BlendFunc(g.from, g.to), gl.DepthFunc(g.depth_func), gl.DepthMask(g.mask), depth_range();
    gl.ColorMask(g.write[0], g.write[1], g.write[2], g.write[3]);
    gl.BindFramebuffer(GL_FRAMEBUFFER, g_framebuffer), gl.Viewport(g.view[0], g.view[1], g.view[2], g.view[3]);
}

/* A texture over the whole viewport, upside down or not. */
static void whole(GLuint texture, float top)
{
    static const float same[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    Vertex v[4];
    for (int i = 0; i < 4; i++) v[i] = (Vertex){ { i & 1 ? 1 : -1, i & 2 ? 1 : -1, 0 }, { 1, 1, 1, 1 }, { (float)(i & 1), i & 2 ? top : 1 - top, 0, 0 } };
    bind(0, texture);
    gl.Disable(GL_BLEND), gl.Disable(GL_DEPTH_TEST), gl.ColorMask(1, 1, 1, 1);
    Program *p = program(TEXTURED);
    gl.UniformMatrix4fv(p->matrix, 1, 0, same), p->set_matrix = 0;
    draw(v, 4, GL_TRIANGLE_STRIP);
}

static GLuint plain_texture(int w, int h, const void *pixels, GLint filter)
{
    GLuint id;
    gl.GenTextures(1, &id);
    bind(0, id);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter), gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return id;
}

void gles_start(void)
{
#ifdef __EMSCRIPTEN__
#define FIND(name) gl.name = gl##name;
#else
#define FIND(name) if (!(gl.name = (__typeof__(gl.name))SDL_GL_GetProcAddress("gl" #name))) hle_fatal("the host's OpenGL ES has no gl" #name);
#endif
    HOST_CALLS(FIND)
    GLuint buffer;
    for (int m = 0; m < 2; m++) for (int i = 0; i < 16; i++) g_matrix[m][i] = i % 5 == 0;
    gl.GenBuffers(1, &buffer), gl.BindBuffer(GL_ARRAY_BUFFER, buffer);
    static const struct { GLint size; size_t offset; } parts[] = { { 3, offsetof(Vertex, at) }, { 4, offsetof(Vertex, colour) }, { 4, offsetof(Vertex, tex) } };
    for (GLuint i = 0; i < 3; i++) gl.EnableVertexAttribArray(i), gl.VertexAttribPointer(i, parts[i].size, GL_FLOAT, 0, sizeof(Vertex), (const void *)parts[i].offset);
    gl.GenFramebuffers(1, &g_framebuffer), gl.GenRenderbuffers(1, &g_depth);
}

void gles_target(int w, int h)
{
    if (w == g_width && h == g_height) return;
    flush();
    if (g_picture) gl.DeleteTextures(1, &g_picture);
    g_picture = plain_texture(w, h, NULL, GL_LINEAR);
    gl.BindFramebuffer(GL_FRAMEBUFFER, g_framebuffer);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_picture, 0);
    gl.BindRenderbuffer(GL_RENDERBUFFER, g_depth);
    static const struct { GLenum format, point; } depths[] = {
#ifndef __EMSCRIPTEN__
        { DEPTH_24, GL_DEPTH_ATTACHMENT },
#else
        { DEPTH_STENCIL, DEPTH_STENCIL_POINT },
#endif
        { GL_DEPTH_COMPONENT16, GL_DEPTH_ATTACHMENT } };
    int good = 0;
    for (size_t i = 0; i < sizeof depths / sizeof *depths && !good; i++) {
        gl.RenderbufferStorage(GL_RENDERBUFFER, depths[i].format, w, h);
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, depths[i].point, GL_RENDERBUFFER, g_depth);
        good = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (good && g_config.verbose) fprintf(stderr, "[opengl] drawing at %dx%d, depth format %04X\n", w, h, depths[i].format);
    }
    if (!good) hle_fatal("OpenGL ES: no %dx%d framebuffer", w, h);
    g_width = w, g_height = h;
    put_back();
}

void gles_viewport(int x, int y, int w, int h)
{
    flush();
    g.view[0] = x, g.view[1] = y, g.view[2] = w, g.view[3] = h;
    gl.Viewport(x, y, w, h);
}

void gles_menu(const unsigned *pixels, int w, int h, int x, int y)
{
    static uint8_t *swapped;
    if (!(swapped = realloc(swapped, (size_t)w * (size_t)h * 4))) hle_fatal("no memory for the menu");
    for (int i = 0; i < w * h; i++) swapped[4 * i] = (uint8_t)(pixels[i] >> 16), swapped[4 * i + 1] = (uint8_t)(pixels[i] >> 8), swapped[4 * i + 2] = (uint8_t)pixels[i], swapped[4 * i + 3] = 255;
    flush();
    if (g_menu_texture) gl.DeleteTextures(1, &g_menu_texture);
    g_menu_texture = plain_texture(w, h, swapped, GL_NEAREST);
    gl.Viewport(x, g_height - y - h, w, h);
    whole(g_menu_texture, 0);
    put_back();
}

void gles_read(uint8_t *bgra, int w, int h)
{
    flush();
    gl.ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, bgra);
    for (int i = 0; i < w * h; i++) { const uint8_t red = bgra[4 * i]; bgra[4 * i] = bgra[4 * i + 2], bgra[4 * i + 2] = red; }
}

void gles_show(int window_h, int x, int y, int w, int h)
{
    flush();
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl.ColorMask(1, 1, 1, 1), gl.ClearColor(0, 0, 0, 1), gl.Clear(GL_COLOR_BUFFER_BIT);
    gl.Viewport(x, window_h - y - h, w, h);
    whole(g_picture, 1);
    put_back();
    g_light = g_config.fix_brightness ? fixes_light() : 1;
}

static float number(int i) { const uint32_t w = A32(i); float f; memcpy(&f, &w, 4); return f; }
static float wide(int i) { const uint64_t w = (uint64_t)A32(i) | (uint64_t)A32(i + 1) << 32; double d; memcpy(&d, &w, 8); return (float)d; }
static float unit(float f) { return f > 0 ? f < 1 ? f : 1 : 0; }
#define CALL(name, slots) static void e_##name(void) { if (g_gl_current) name##_(); RET(0, slots); }

static void colour(const float *rgb, float alpha)
{
    for (int i = 0; i < 3; i++) g_now_vertex.colour[i] = unit(rgb[i]);
    g_now_vertex.colour[3] = unit(alpha);
}
static void Color4f_(void) { const float c[3] = { number(0), number(1), number(2) }; colour(c, number(3)); }
static void Color4fv_(void) { float c[4]; memcpy(c, APTR(0), sizeof c); colour(c, c[3]); }
static void Color3fv_(void) { float c[3]; memcpy(c, APTR(0), sizeof c); colour(c, 1); }
CALL(Color4f, 4) CALL(Color4fv, 1) CALL(Color3fv, 1)

static void TexCoord2f_(void) { g_now_vertex.tex[0] = number(0), g_now_vertex.tex[1] = number(1); }
static void MultiTexCoord2fARB_(void)
{
    const uint32_t n = A32(0) - GL_TEXTURE0;
    if (n > 1) unknown("texture unit", A32(0));
    g_now_vertex.tex[2 * n] = number(1), g_now_vertex.tex[2 * n + 1] = number(2);
}
CALL(TexCoord2f, 2) CALL(MultiTexCoord2fARB, 3)

static void Begin_(void)
{
    g_mode = (int)A32(0);
    if (g_mode != GL_TRIANGLE_FAN && g_mode != GL_LINES) unknown("glBegin", A32(0));
    if (g_lines != (g_mode == GL_LINES)) flush();
    g_lines = g_mode == GL_LINES, g_in_polygon = 0;
}
static void vertex(void)
{
    const Vertex v = g_now_vertex;
    if (g_count + 3 > MOST_VERTICES) flush();
    if (g_lines) {
        if (g_in_polygon++ & 1) g_vertex[g_count++] = g_last, g_vertex[g_count++] = v;
    } else if (g_in_polygon++ == 0) g_first = v;
    else if (g_in_polygon > 2) g_vertex[g_count++] = g_first, g_vertex[g_count++] = g_last, g_vertex[g_count++] = v;
    g_last = v;
}
static void Vertex3f_(void) { for (int i = 0; i < 3; i++) g_now_vertex.at[i] = number(i); vertex(); }
static void Vertex3fv_(void) { memcpy(g_now_vertex.at, APTR(0), 12); vertex(); }
static void End_(void) { }
static void Flush_(void) { }
CALL(Begin, 1) CALL(Vertex3f, 3) CALL(Vertex3fv, 1) CALL(End, 0) CALL(Flush, 0)

static void switch_to(GLenum what, int on)
{
    int *is = what == GL_TEXTURE_2D ? &g.textured[g.unit] : what == GL_1X_ALPHA_TEST ? &g.alpha : what == GL_BLEND ? &g.blend : what == GL_DEPTH_TEST ? &g.depth : NULL;
    if (!is) unknown("glEnable", what);
    if (*is == on) return;
    flush();
    *is = on;
    if (is == &g.blend || is == &g.depth) able(what, on);
}
static void Enable_(void) { switch_to(A32(0), 1); }
static void Disable_(void) { switch_to(A32(0), 0); }
static void AlphaFunc_(void) { if (A32(0) != GL_GREATER || number(1) != 0.5f) unknown("glAlphaFunc", A32(0)); }
static void ShadeModel_(void) { if (A32(0) != GL_1X_SMOOTH) unknown("glShadeModel", A32(0)); }
static void TexEnvf_(void)
{
    if (A32(0) != GL_1X_TEXTURE_ENV || A32(1) != GL_1X_TEXTURE_ENV_MODE || number(2) != (float)GL_1X_MODULATE) unknown("glTexEnvf", A32(1));
}
CALL(Enable, 1) CALL(Disable, 1) CALL(AlphaFunc, 2) CALL(ShadeModel, 1) CALL(TexEnvf, 3)

static void BlendFunc_(void)
{
    if (A32(0) == g.from && A32(1) == g.to) return;
    flush();
    gl.BlendFunc(g.from = A32(0), g.to = A32(1));
}
static void DepthFunc_(void) { if (A32(0) != g.depth_func) flush(), gl.DepthFunc(g.depth_func = A32(0)); }
static void DepthMask_(void) { const GLboolean on = (A32(0) & 0xFF) != 0; if (on != g.mask) flush(), gl.DepthMask(g.mask = on); }
static void ColorMask_(void)
{
    GLboolean on[4];
    for (int i = 0; i < 4; i++) on[i] = (A32(i) & 0xFF) != 0;
    if (!memcmp(on, g.write, sizeof on)) return;
    flush();
    memcpy(g.write, on, sizeof on);
    gl.ColorMask(on[0], on[1], on[2], on[3]);
}
static void DepthRange_(void)
{
    if (wide(0) == g.near && wide(2) == g.far) return;
    flush();
    g.near = wide(0), g.far = wide(2), g_matrix_age++;
    depth_range();
}
static void ClearColor_(void) { gl.ClearColor(number(0), number(1), number(2), number(3)); }
static void ClearDepth_(void) { gl.ClearDepthf(wide(0)); }
static void Clear_(void) { flush(); gl.Clear(A32(0)); }
CALL(BlendFunc, 2) CALL(DepthFunc, 1) CALL(DepthMask, 1) CALL(ColorMask, 4) CALL(DepthRange, 4) CALL(ClearColor, 4) CALL(ClearDepth, 2) CALL(Clear, 1)

static void MatrixMode_(void)
{
    if (A32(0) != GL_1X_MODELVIEW && A32(0) != GL_1X_PROJECTION) unknown("glMatrixMode", A32(0));
    g_which = A32(0) == GL_1X_PROJECTION;
}
static void by(const float *m) { flush(); multiply(g_matrix[g_which], g_matrix[g_which], m); g_matrix_age++; }
static void LoadIdentity_(void) { flush(); for (int i = 0; i < 16; i++) g_matrix[g_which][i] = i % 5 == 0; g_matrix_age++; }
static void MultMatrixf_(void) { float m[16]; memcpy(m, APTR(0), sizeof m); by(m); }
static void Frustum_(void)
{
    const float l = wide(0), r = wide(2), b = wide(4), t = wide(6), n = wide(8), f = wide(10);
    const float m[16] = { 2 * n / (r - l), 0, 0, 0, 0, 2 * n / (t - b), 0, 0, (r + l) / (r - l), (t + b) / (t - b), -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0 };
    by(m);
}
CALL(MatrixMode, 1) CALL(LoadIdentity, 0) CALL(MultMatrixf, 1) CALL(Frustum, 12)

static void ActiveTextureARB_(void)
{
    if (A32(0) - GL_TEXTURE0 > 1) unknown("texture unit", A32(0));
    g.unit = (int)(A32(0) - GL_TEXTURE0);
    gl.ActiveTexture(A32(0));
}
static void BindTexture_(void)
{
    if (A32(0) != GL_TEXTURE_2D) unknown("texture target", A32(0));
    if (A32(1) == g.texture[g.unit]) return;
    flush();
    gl.BindTexture(GL_TEXTURE_2D, g.texture[g.unit] = A32(1));
}
static void GenTextures_(void) { gl.GenTextures((GLsizei)A32(0), APTR(1)); }
static void DeleteTextures_(void) { flush(); gl.DeleteTextures((GLsizei)A32(0), APTR(1)); g.texture[0] = g.texture[1] = 0; put_back(), gl.ActiveTexture(GL_TEXTURE0 + (GLenum)g.unit); }
static void TexParameteri_(void) { flush(); gl.TexParameteri(A32(0), A32(1), (GLint)A32(2)); }
static void TexImage2D_(void)                 /* (target, level, how it is kept, width, height, border, format, type, pixels) */
{
    if (A32(2) != 4 && A32(2) != GL_RGBA && A32(2) != 0x8058u) unknown("a texture kept as", A32(2));   /* GL_RGBA8 */
    if (A32(6) != GL_RGBA || A32(7) != GL_UNSIGNED_BYTE) unknown("a texture given as", A32(6));
    flush();
    gl.TexImage2D(GL_TEXTURE_2D, (GLint)A32(1), GL_RGBA, (GLsizei)A32(3), (GLsizei)A32(4), 0, GL_RGBA, GL_UNSIGNED_BYTE, A32(8) ? APTR(8) : NULL);
}
static void TexSubImage2D_(void)              /* (target, level, x, y, width, height, format, type, pixels) */
{
    if (A32(6) != GL_RGBA || A32(7) != GL_UNSIGNED_BYTE) unknown("a texture given as", A32(6));
    flush();
    gl.TexSubImage2D(GL_TEXTURE_2D, (GLint)A32(1), (GLint)A32(2), (GLint)A32(3), (GLsizei)A32(4), (GLsizei)A32(5), GL_RGBA, GL_UNSIGNED_BYTE, APTR(8));
}
static void ReadPixels_(void)
{
    if (A32(4) != GL_RGBA || A32(5) != GL_UNSIGNED_BYTE) unknown("glReadPixels", A32(4));
    flush();
    gl.ReadPixels((GLint)A32(0), (GLint)A32(1), (GLsizei)A32(2), (GLsizei)A32(3), GL_RGBA, GL_UNSIGNED_BYTE, APTR(6));
}
CALL(ActiveTextureARB, 1) CALL(BindTexture, 2) CALL(GenTextures, 2) CALL(DeleteTextures, 2) CALL(TexParameteri, 3) CALL(TexImage2D, 9) CALL(TexSubImage2D, 9) CALL(ReadPixels, 7)

#define SHIM(name) { "gl" #name, e_##name }
const win32hle_shim gles_shims[] = { SHIM(Color4f), SHIM(Color4fv), SHIM(Color3fv), SHIM(TexCoord2f), SHIM(MultiTexCoord2fARB), SHIM(Begin), SHIM(Vertex3f), SHIM(Vertex3fv),
        SHIM(End), SHIM(Flush), SHIM(Enable), SHIM(Disable), SHIM(AlphaFunc), SHIM(ShadeModel), SHIM(TexEnvf), SHIM(BlendFunc), SHIM(DepthFunc), SHIM(DepthMask), SHIM(ColorMask),
        SHIM(DepthRange), SHIM(ClearColor), SHIM(ClearDepth), SHIM(Clear), SHIM(MatrixMode), SHIM(LoadIdentity), SHIM(MultMatrixf), SHIM(Frustum), SHIM(ActiveTextureARB),
        SHIM(BindTexture), SHIM(GenTextures), SHIM(DeleteTextures), SHIM(TexParameteri), SHIM(TexImage2D), SHIM(TexSubImage2D), SHIM(ReadPixels), { 0, 0 } };
