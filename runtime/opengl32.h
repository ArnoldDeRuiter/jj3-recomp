/* The OpenGL a guest's opengl32.dll would give: the host's, through SDL. */
#pragma once
#include "machine.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <string.h>

extern uint32_t g_draw_window;                /* the window the game last asked a DC of: what it draws in */
extern int g_gl_current;                      /* a context is current: without one, as on Windows, GL calls do nothing */
void *gl_proc(int index);                     /* the host's function for gl_names[index]; stops the game if there is none */
extern const char *const gl_names[];
extern const int gl_count;
static inline float F32(int i) { const uint32_t w = A32(i); float f; memcpy(&f, &w, 4); return f; }
static inline double F64(int i) { const uint64_t w = (uint64_t)A32(i) | (uint64_t)A32(i + 1) << 32; double d; memcpy(&d, &w, 8); return d; }
