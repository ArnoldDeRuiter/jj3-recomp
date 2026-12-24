/* opengl32.dll and the GDI calls that go with it, on the host's OpenGL through SDL: used with --opengl. */
#include "opengl32.h"
#include "fixes.h"
#include "panel.h"
#include "gles.h"
#include "program.h"
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/threading.h>
/* The game's thread is a worker that never rests, so its canvas is never shown by itself: each picture goes to the page, which counts them. */
EM_JS_DEPS(web, "$GL")
EM_JS(int, web_context, (int w, int h), {
    Module.jazzGL = new OffscreenCanvas(w, h);
    const context = Module.jazzGL.getContext('webgl', { alpha: false, antialias: false, depth: false });
    return context ? GL.registerContext(context, { majorVersion: 1, minorVersion: 0, enableExtensionsByDefault: 1 }) : 0;
})
EM_JS(void, web_size, (int w, int h), { const c = Module.jazzGL; if (c.width != w || c.height != h) c.width = w, c.height = h; })
EM_JS(void, web_show, (uint32_t *shown), {
    const jazzFrame = Module.jazzGL.transferToImageBitmap();
    postMessage({ jazzFrame, shown: new Int32Array(wasmMemory.buffer, shown, 1) }, [jazzFrame]);
})
static SDL_GLContext web_create(SDL_Window *window)
{
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    const int context = web_context(w, h);
    if (!context) { SDL_SetError("this browser has no WebGL"); return NULL; }
    emscripten_webgl_make_context_current(context);
    return (SDL_GLContext)(intptr_t)context;
}
static void web_swap(SDL_Window *window)     /* waits for the page to show the last one, but not for a page that is hidden */
{
    enum { HIDDEN_MS = 100 };
    static uint32_t shown = 1;
    (void)window;
    emscripten_futex_wait(&shown, 0, HIDDEN_MS);
    __atomic_store_n(&shown, 0, __ATOMIC_SEQ_CST);
    web_show(&shown);
}
#define SDL_GL_CreateContext web_create
#define SDL_GL_SwapWindow web_swap
#define SDL_GL_MakeCurrent(window, context) emscripten_webgl_make_context_current((EMSCRIPTEN_WEBGL_CONTEXT_HANDLE)(intptr_t)(context))
#define SDL_GL_SetSwapInterval(every) ((void)(every))
#define SDL_GL_GetDrawableSize SDL_GetWindowSize
#endif

enum { GL_CONTEXT_HANDLE = 0x00C70001, PFD_SIZE = 40 };
static SDL_GLContext g_context;
int g_gl_current, g_gles;
static int g_width, g_height;
static uint8_t *g_frame;
static void bind_target(void);
static int g_want_w, g_want_h;                 /* the size the game's viewport asks for, once it has set one */

/* The few calls this file makes itself, from the host's OpenGL by name, so nothing links against libGL. */
static void *host(const char *name)
{
    void *f = SDL_GL_GetProcAddress(name);
    if (!f) hle_fatal("the host's OpenGL has no %s", name);
    return f;
}
#define HOST(type, name) ((type)host(#name))
typedef const GLubyte *(APIENTRY *get_string_t)(GLenum);

void opengl_init(void)
{
    if (SDL_InitSubSystem(SDL_INIT_VIDEO)) { fprintf(stderr, "%s: %s\n", PROGRAM_ID, SDL_GetError()); exit(1); }
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8), SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8), SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    if (g_gles) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2), SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0), SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);      /* the window only gets the finished picture */
    }
    hle_screen_gl = 1;
}

void *gl_proc(int index)
{
    static void **procs;
    if (!procs && !(procs = calloc((size_t)gl_count, sizeof *procs))) hle_fatal("no memory");
    if (!procs[index]) {
        if (!g_gl_current) hle_fatal("%s called with no OpenGL context current", gl_names[index]);
        if (g_gles) hle_fatal("OpenGL ES: %s is not done", gl_names[index]);
        if (!(procs[index] = SDL_GL_GetProcAddress(gl_names[index]))) hle_fatal("the host's OpenGL has no %s", gl_names[index]);
    }
    return procs[index];
}

/* The extensions OpenGLDrv knows, of those the host has: a 1999 game copies the list into a fixed buffer. */
static const char *const k_extensions[] = { "GL_ARB_multitexture", "GL_EXT_texture_env_add", "GL_EXT_texture_env_combine",
        "GL_EXT_compiled_vertex_array", "GL_EXT_bgra", "GL_EXT_texture_compression_s3tc", "GL_EXT_paletted_texture", NULL };
static void s_glGetString(void)               /* (name): kept in guest memory, one copy per name */
{
    static uint32_t copies[8];
    const uint32_t name = A32(0), slot = name - GL_VENDOR;
    if (slot > 3 || !g_gl_current) RET(0, 1);
    if (!copies[slot]) {
        const char *from = (const char *)HOST(get_string_t, glGetString)(name);
        char text[1024] = "";
        if (g_gles && name == GL_EXTENSIONS) strcpy(text, "GL_ARB_multitexture");
        else if (name == GL_EXTENSIONS) {
            for (int i = 0; k_extensions[i]; i++)
                if (from && strstr(from, k_extensions[i])) strcat(text, k_extensions[i]), strcat(text, " ");
        } else snprintf(text, sizeof text, "%s", from ? from : "");
        uint8_t *mem = hle_heap_alloc((uint32_t)strlen(text) + 1, 1);
        strcpy((char *)mem, text);
        copies[slot] = hle_va(mem);
        if (g_config.verbose) fprintf(stderr, "[opengl] glGetString(%04X): %s\n", name, text);
    }
    RET(copies[slot], 1);
}

/* One pixel format: 32-bit colour, 24-bit depth, 8-bit stencil, double-buffered, for a window and OpenGL. */
static void fill_format(uint32_t at)
{
    static const uint8_t format[PFD_SIZE] = { PFD_SIZE, 0, 1, 0, 0x25, 0, 0, 0,   /* size, version, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER */
            0, 32, 8, 16, 8, 8, 8, 0, 0, 0, 0, 0, 0, 0, 0, 24, 8 };          /* RGBA, 32 bits, red/green/blue bits and shifts; 24 depth, 8 stencil */
    for (uint32_t i = 0; i < PFD_SIZE; i++) MEM8(at + i) = format[i];
}
static void o_ChoosePixelFormat(void) { RET(1, 2); }
static void o_SetPixelFormat(void) { RET(1, 3); }
static void o_GetPixelFormat(void) { RET(1, 1); }
static void o_DescribePixelFormat(void)       /* (dc, index, size, &format): the number of formats */
{
    if (A32(3) && A32(2) >= PFD_SIZE) fill_format(A32(3));
    RET(1, 4);
}

/* OpenGLDrv draws a lit surface with its light map on the second texture unit, and only that. With the brightness fix this
   unit doubles, and the colour, else white, takes half of the light wanted: only lit surfaces change, never the HUD or menus. */
static GLenum g_unit = GL_TEXTURE0;
static int g_lit;
static float g_light = 1, g_colour4[4] = { 1, 1, 1, 1 };
static void colour(void)
{
    static void (APIENTRY *set)(GLfloat, GLfloat, GLfloat, GLfloat);
    const float by = g_lit && g_config.fix_brightness ? g_light / 2 : 1;
    if (!set) set = HOST(void (APIENTRY *)(GLfloat, GLfloat, GLfloat, GLfloat), glColor4f);
    set(g_colour4[0] * by, g_colour4[1] * by, g_colour4[2] * by, g_colour4[3]);
}
static void s_glColor4f(void)
{
    if (!g_gl_current) RET(0, 4);
    for (int i = 0; i < 4; i++) g_colour4[i] = F32(i);
    colour();
    RET(0, 4);
}
static void s_glActiveTextureARB(void)
{
    static void (APIENTRY *set)(GLenum);
    if (!g_gl_current) RET(0, 1);
    if (!set) set = HOST(void (APIENTRY *)(GLenum), glActiveTextureARB);
    set(g_unit = A32(0));
    RET(0, 1);
}
static void lit(GLenum what, int on)
{
    if (what != GL_TEXTURE_2D || g_unit != GL_TEXTURE1 || g_lit == on) return;
    g_lit = on;
    if (g_config.fix_brightness) colour();
}
static void s_glEnable(void)
{
    static void (APIENTRY *set)(GLenum);
    if (!g_gl_current) RET(0, 1);
    if (!set) set = HOST(void (APIENTRY *)(GLenum), glEnable);
    set(A32(0)), lit(A32(0), 1);
    RET(0, 1);
}
static void s_glDisable(void)
{
    static void (APIENTRY *set)(GLenum);
    if (!g_gl_current) RET(0, 1);
    if (!set) set = HOST(void (APIENTRY *)(GLenum), glDisable);
    set(A32(0)), lit(A32(0), 0);
    RET(0, 1);
}
static void double_light(int on)
{
    typedef void (APIENTRY *env_t)(GLenum, GLenum, GLint);
    if (!SDL_GL_ExtensionSupported("GL_ARB_multitexture")) return;
    HOST(void (APIENTRY *)(GLenum), glActiveTextureARB)(GL_TEXTURE1);
    HOST(env_t, glTexEnvi)(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, on ? GL_COMBINE : GL_MODULATE);
    HOST(env_t, glTexEnvi)(GL_TEXTURE_ENV, GL_RGB_SCALE, on ? 2 : 1);
    HOST(void (APIENTRY *)(GLenum), glActiveTextureARB)(g_unit);
}
void opengl_brightness(void) { if (g_gl_current && !g_gles) double_light(g_config.fix_brightness), colour(); }

static void o_wglCreateContext(void)
{
    SDL_Window *window = hle_screen_sdl_window();
    if (!window) hle_fatal("wglCreateContext: --opengl needs a window");
    const int fresh = !g_context;
    if (fresh && !(g_context = SDL_GL_CreateContext(window))) hle_fatal("wglCreateContext: %s", SDL_GetError());
    g_gl_current = 1;
    if (fresh && g_gles) gles_start();
    else if (fresh && g_config.fix_brightness) double_light(1);
    bind_target();
    SDL_GL_SetSwapInterval(g_config.window && !g_config.script ? 1 : 0);
    if (g_config.verbose) fprintf(stderr, "[opengl] %s, %s\n", HOST(get_string_t, glGetString)(GL_RENDERER), HOST(get_string_t, glGetString)(GL_VERSION));
    RET(GL_CONTEXT_HANDLE, 1);
}
static void o_wglMakeCurrent(void)            /* (dc, context) */
{
    if (A32(1) == GL_CONTEXT_HANDLE && g_context) SDL_GL_MakeCurrent(hle_screen_sdl_window(), g_context), g_gl_current = 1, bind_target();
    RET(1, 2);
}
static void o_wglDeleteContext(void) { RET(1, 1); }   /* kept: Unreal makes a new one when the window changes size */
static void o_wglGetCurrentContext(void) { RET(g_gl_current ? GL_CONTEXT_HANDLE : 0, 0); }
static void o_wglGetCurrentDC(void) { RET(g_gl_current ? hle_gdi_window_dc() : 0, 0); }
static void o_wglShareLists(void) { RET(1, 2); }
static void o_wglGetProcAddress(void)         /* (name): only what is forwarded, so an extension the host lacks reads as absent */
{
    RET(hle_resolve(ASTR(0)), 1);
}
static void o_wglSwapIntervalEXT(void) { SDL_GL_SetSwapInterval((int)A32(0)); RET(1, 1); }

/* The game draws into a framebuffer of its window's size; each swap scales it into the SDL window, letterboxed, as the
   software frames are, so a window of another size or full screen shows the whole picture. */
typedef void (APIENTRY *gen_t)(GLsizei, GLuint *);
typedef void (APIENTRY *bind_t)(GLenum, GLuint);
typedef void (APIENTRY *blit_t)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
static GLuint g_fbo, g_colour, g_depth;
static int g_target_w, g_target_h;

static void game_size(int *w, int *h)
{
    static uint32_t rect;
    if (!rect) rect = hle_va(hle_heap_alloc(16, 1));
    *w = *h = 0;
    if (g_draw_window) {
        const uint32_t args[2] = { g_draw_window, rect };
        if (call_with("GetClientRect", 2, args)) *w = (int)MEM32(rect + 8), *h = (int)MEM32(rect + 12);
    }
    if (*w <= 0 || *h <= 0) SDL_GL_GetDrawableSize(hle_screen_sdl_window(), w, h);
}

static void bind_target(void)
{
    int w = g_want_w, h = g_want_h;
    if (w <= 0 || h <= 0) game_size(&w, &h);
    if (g_gles) { gles_target(g_target_w = w, g_target_h = h); return; }
    if (!g_fbo) HOST(gen_t, glGenFramebuffers)(1, &g_fbo), HOST(gen_t, glGenRenderbuffers)(1, &g_colour), HOST(gen_t, glGenRenderbuffers)(1, &g_depth);
    if (w != g_target_w || h != g_target_h) {
        typedef void (APIENTRY *storage_t)(GLenum, GLenum, GLsizei, GLsizei);
        typedef void (APIENTRY *attach_t)(GLenum, GLenum, GLenum, GLuint);
        HOST(bind_t, glBindRenderbuffer)(GL_RENDERBUFFER, g_colour);
        HOST(storage_t, glRenderbufferStorage)(GL_RENDERBUFFER, GL_RGBA8, w, h);
        HOST(bind_t, glBindRenderbuffer)(GL_RENDERBUFFER, g_depth);
        HOST(storage_t, glRenderbufferStorage)(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
        HOST(bind_t, glBindFramebuffer)(GL_FRAMEBUFFER, g_fbo);
        HOST(attach_t, glFramebufferRenderbuffer)(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, g_colour);
        HOST(attach_t, glFramebufferRenderbuffer)(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_depth);
        if (HOST(GLenum (APIENTRY *)(GLenum), glCheckFramebufferStatus)(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) hle_fatal("OpenGL: no %dx%d framebuffer", w, h);
        g_target_w = w, g_target_h = h;
        if (g_config.verbose) fprintf(stderr, "[opengl] drawing at %dx%d\n", w, h);
    }
    HOST(bind_t, glBindFramebuffer)(GL_FRAMEBUFFER, g_fbo);
}

/* GL_BACK and GL_FRONT name the window's buffers, which the game never sees: its picture is the framebuffer's. */
static GLenum buffer(GLenum which) { return which == GL_BACK || which == GL_FRONT || which == GL_BACK_LEFT || which == GL_FRONT_LEFT || which == GL_FRONT_AND_BACK ? GL_COLOR_ATTACHMENT0 : which; }
/* A whole-picture viewport says how big the game draws: the framebuffer follows it. */
static void s_glViewport(void)                /* (x, y, width, height) */
{
    if (!g_gl_current) RET(0, 4);
    const int w = (int)A32(2), h = (int)A32(3);
    if (!A32(0) && !A32(1) && w > 0 && h > 0 && (w != g_target_w || h != g_target_h)) g_want_w = w, g_want_h = h, bind_target();
    if (g_gles) gles_viewport((int)A32(0), (int)A32(1), w, h);
    else HOST(void (APIENTRY *)(GLint, GLint, GLsizei, GLsizei), glViewport)((GLint)A32(0), (GLint)A32(1), w, h);
    RET(0, 4);
}
static void s_glDrawBuffer(void) { if (g_gl_current) HOST(void (APIENTRY *)(GLenum), glDrawBuffer)(buffer(A32(0))); RET(0, 1); }
static void s_glReadBuffer(void) { if (g_gl_current) HOST(void (APIENTRY *)(GLenum), glReadBuffer)(buffer(A32(0))); RET(0, 1); }

/* The fixes menu or a panel, copied into the game's framebuffer from a texture of its own; the game's texture and pixel settings are put back. */
static void draw_menu(void)
{
    typedef void (APIENTRY *store_t)(GLenum, GLint);
    static GLuint fbo, texture;
    int w, h;
    GLint bound, row;
    const unsigned *menu = menu_picture(g_target_w, g_target_h, &w, &h);
    if (!menu) return;
    if (g_gles) { gles_menu(menu, w, h, (g_target_w - w) / 2, (g_target_h - h) / 2); return; }
    void (APIENTRY *get)(GLenum, GLint *) = HOST(void (APIENTRY *)(GLenum, GLint *), glGetIntegerv);
    get(GL_TEXTURE_BINDING_2D, &bound), get(GL_UNPACK_ROW_LENGTH, &row);
    if (!fbo) HOST(gen_t, glGenFramebuffers)(1, &fbo), HOST(gen_t, glGenTextures)(1, &texture);
    HOST(bind_t, glBindTexture)(GL_TEXTURE_2D, texture);
    HOST(store_t, glPixelStorei)(GL_UNPACK_ROW_LENGTH, 0);
    HOST(void (APIENTRY *)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), glTexImage2D)(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, menu);
    HOST(store_t, glPixelStorei)(GL_UNPACK_ROW_LENGTH, row);
    HOST(void (APIENTRY *)(GLenum), glDisable)(GL_SCISSOR_TEST);
    HOST(bind_t, glBindFramebuffer)(GL_READ_FRAMEBUFFER, fbo);
    HOST(void (APIENTRY *)(GLenum, GLenum, GLenum, GLuint, GLint), glFramebufferTexture2D)(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const int x = (g_target_w - w) / 2, y = (g_target_h + h) / 2;
    HOST(blit_t, glBlitFramebuffer)(0, 0, w, h, x, y, x + w, y - h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    HOST(bind_t, glBindTexture)(GL_TEXTURE_2D, (GLuint)bound);
    HOST(bind_t, glBindFramebuffer)(GL_FRAMEBUFFER, g_fbo);
}

extern pthread_t g_window_thread;
static void o_SwapBuffers(void)               /* (dc): a frame */
{
    SDL_Window *window = hle_screen_sdl_window();
    if (!g_gl_current || !window || !pthread_equal(pthread_self(), g_window_thread)) RET(1, 1);
    clock_flip();
    fixes_frame();
    panel_frame();
    g_light = fixes_light();
    draw_menu();
    script_frame();                            /* pictures read the framebuffer, before it is shown */
    int dw, dh;
    SDL_GL_GetDrawableSize(window, &dw, &dh);
    const int sw = g_target_w, sh = g_target_h;
    int w = dw, h = dw * sh / (sw ? sw : 1);
    if (h > dh) h = dh, w = dh * sw / (sh ? sh : 1);
    const int x = (dw - w) / 2, y = (dh - h) / 2;
    hle_screen_gl_picture(sw, sh, x, y, w, h);
    if (g_gles) {
#ifdef __EMSCRIPTEN__
        web_size(dw, dh);
#endif
        gles_show(dh, x, y, w, h);
        SDL_GL_SwapWindow(window);
        bind_target();
        hle_screen_pump();
        RET(1, 1);
    }
    HOST(void (APIENTRY *)(GLenum), glDisable)(GL_SCISSOR_TEST);
    HOST(bind_t, glBindFramebuffer)(GL_READ_FRAMEBUFFER, g_fbo);
    HOST(bind_t, glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, 0);
    HOST(void (APIENTRY *)(GLenum), glDrawBuffer)(GL_BACK);
    HOST(void (APIENTRY *)(GLfloat, GLfloat, GLfloat, GLfloat), glClearColor)(0, 0, 0, 1);
    HOST(void (APIENTRY *)(GLbitfield), glClear)(GL_COLOR_BUFFER_BIT);
    HOST(blit_t, glBlitFramebuffer)(0, 0, sw, sh, x, dh - y - h, x + w, dh - y, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    SDL_GL_SwapWindow(window);
    bind_target();                             /* again, and at the window's new size if it changed */
    HOST(void (APIENTRY *)(GLenum), glDrawBuffer)(GL_COLOR_ATTACHMENT0);
    hle_screen_pump();
    RET(1, 1);
}

/* The framebuffer, read when a picture is asked for. */
int opengl_frame(const uint8_t **pixels, int *w, int *h, int *pitch)
{
    if (!g_gl_current || (!g_fbo && !g_gles)) return 0;
    if (g_target_w != g_width || g_target_h != g_height) {
        free(g_frame);
        if (!(g_frame = malloc((size_t)g_target_w * (size_t)g_target_h * 4))) hle_fatal("no memory for a %dx%d frame", g_target_w, g_target_h);
        g_width = g_target_w, g_height = g_target_h;
    }
    const int row = g_width * 4;
    if (g_gles) gles_read(g_frame, g_width, g_height);
    else {
        HOST(bind_t, glBindFramebuffer)(GL_READ_FRAMEBUFFER, g_fbo);
        HOST(void (APIENTRY *)(GLenum, GLint), glPixelStorei)(GL_PACK_ALIGNMENT, 4);
        HOST(void (APIENTRY *)(GLenum), glReadBuffer)(GL_COLOR_ATTACHMENT0);
        HOST(void (APIENTRY *)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *), glReadPixels)(0, 0, g_width, g_height, GL_BGRA, GL_UNSIGNED_BYTE, g_frame);
    }
    uint8_t *line = malloc((size_t)row);
    for (int y = 0; line && y < g_height / 2; y++) {
        memcpy(line, g_frame + y * row, (size_t)row);
        memcpy(g_frame + y * row, g_frame + (g_height - 1 - y) * row, (size_t)row);
        memcpy(g_frame + (g_height - 1 - y) * row, line, (size_t)row);
    }
    free(line);
    *pixels = g_frame, *w = g_width, *h = g_height, *pitch = row;
    return 1;
}

/* Screen modes: the usual ones up to the desktop's size, at 16 and 32 bits; a change of mode is the window's business (F11). */
static int mode(uint32_t index, int *w, int *h, int *bits)
{
    static const int sizes[][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 960 }, { 1280, 1024 }, { 1600, 1200 }, { 1920, 1080 }, { 1920, 1200 } };
    SDL_DisplayMode desk = { 0 };
    if (SDL_GetDesktopDisplayMode(0, &desk)) desk.w = 1920, desk.h = 1200;
    if (index == 0xFFFFFFFFu || index == 0xFFFFFFFEu) { *w = desk.w, *h = desk.h, *bits = 32; return 1; }   /* the current and the registry's */
    uint32_t n = 0;
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++)
        for (int b = 16; b <= 32; b += 16)
            if (sizes[i][0] <= desk.w && sizes[i][1] <= desk.h && n++ == index) { *w = sizes[i][0], *h = sizes[i][1], *bits = b; return 1; }
    return 0;
}
static void display_settings(uint32_t at, int name_bytes, int w, int h, int bits)   /* DEVMODEA or DEVMODEW */
{
    const uint32_t size = 156u + 2u * (uint32_t)name_bytes - 64u;   /* 156 and 220 */
    for (uint32_t i = 0; i < size; i++) MEM8(at + i) = 0;
    const uint32_t f = at + (uint32_t)name_bytes;   /* the fields after dmDeviceName */
    MEM16(f + 4) = (uint16_t)size;
    MEM32(f + 8) = 0x40000u | 0x80000u | 0x100000u | 0x400000u;   /* DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY */
    const uint32_t g = f + 38u + (uint32_t)name_bytes;              /* dmLogPixels, past dmFormName, as wide as dmDeviceName */
    MEM16(g) = 96, MEM32(g + 2) = (uint32_t)bits, MEM32(g + 6) = (uint32_t)w, MEM32(g + 10) = (uint32_t)h, MEM32(g + 18) = 60;
}
static void enum_settings(int name_bytes)     /* (device, index, &mode) */
{
    int w, h, bits;
    if (!mode(A32(1), &w, &h, &bits)) RET(0, 3);
    display_settings(A32(2), name_bytes, w, h, bits);
    RET(1, 3);
}
static void o_EnumDisplaySettingsA(void) { enum_settings(32); }
static void o_EnumDisplaySettingsW(void) { enum_settings(64); }
static void o_ChangeDisplaySettingsA(void) { RET(0, 2); }   /* DISP_CHANGE_SUCCESSFUL */
static void o_ChangeDisplaySettingsW(void) { RET(0, 2); }

#define SHIM(name) { #name, o_##name }
const win32hle_shim opengl_shims[] = { SHIM(ChoosePixelFormat), SHIM(SetPixelFormat), SHIM(GetPixelFormat), SHIM(DescribePixelFormat),
        SHIM(wglCreateContext), SHIM(wglMakeCurrent), SHIM(wglDeleteContext), SHIM(wglGetCurrentContext), SHIM(wglGetCurrentDC),
        SHIM(wglShareLists), SHIM(wglGetProcAddress), SHIM(wglSwapIntervalEXT), SHIM(SwapBuffers), SHIM(EnumDisplaySettingsA), SHIM(EnumDisplaySettingsW), SHIM(ChangeDisplaySettingsA),
        SHIM(ChangeDisplaySettingsW), { "glGetString", s_glGetString }, { "glDrawBuffer", s_glDrawBuffer },
        { "glReadBuffer", s_glReadBuffer }, { "glViewport", s_glViewport },
        { "glActiveTextureARB", s_glActiveTextureARB }, { "glEnable", s_glEnable }, { "glDisable", s_glDisable }, { "glColor4f", s_glColor4f }, { 0, 0 } };
