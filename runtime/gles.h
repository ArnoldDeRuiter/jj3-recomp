/* What opengl32.c asks of gles.c, the renderer for hosts that only have OpenGL ES 2.0 or WebGL. */
#pragma once
#include "machine.h"
extern int g_gl_current;                      /* opengl32.c */
extern int g_gles;                            /* OpenGL ES 2.0 instead of OpenGL */
extern const win32hle_shim gles_shims[];       /* every GL call OpenGLDrv can make in the game */
void gles_start(void);                         /* the context is current, for the first time */
void gles_target(int w, int h);                /* the picture the game draws into, of this size */
void gles_viewport(int x, int y, int w, int h);
void gles_menu(const unsigned *pixels, int w, int h, int x, int y);   /* over that picture; x, y from its top left */
void gles_read(uint8_t *bgra, int w, int h);   /* that picture, bottom row first */
void gles_show(int window_h, int x, int y, int w, int h);   /* that picture into the window, there from its top left */
