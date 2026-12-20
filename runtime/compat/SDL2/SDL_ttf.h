/* No fonts: the games draw their own text, and Windows text appears only in window frames. This takes the place of SDL2_ttf. */
#pragma once
#include <SDL.h>
typedef struct TTF_Font TTF_Font;
#define TTF_HINTING_MONO 2
#define TTF_HINTING_NORMAL 0
#define TTF_STYLE_ITALIC 2
#define TTF_STYLE_UNDERLINE 4
#define TTF_GetError SDL_GetError
static inline int TTF_Init(void){return -1;}
static inline int TTF_WasInit(void){return 0;}
static inline TTF_Font*TTF_OpenFont(const char*p,int s){(void)p;(void)s;return 0;}
static inline TTF_Font*TTF_OpenFontRW(SDL_RWops*r,int f,int s){(void)r;(void)f;(void)s;return 0;}
static inline void TTF_CloseFont(TTF_Font*f){(void)f;}
static inline const char*TTF_FontFaceFamilyName(TTF_Font*f){(void)f;return 0;}
static inline void TTF_SetFontHinting(TTF_Font*f,int h){(void)f;(void)h;}
static inline void TTF_SetFontKerning(TTF_Font*f,int h){(void)f;(void)h;}
static inline void TTF_SetFontStyle(TTF_Font*f,int h){(void)f;(void)h;}
static inline int TTF_SizeText(TTF_Font*f,const char*t,int*w,int*h){(void)f;(void)t;if(w)*w=0;if(h)*h=0;return -1;}
#define TTF_SizeUTF8 TTF_SizeText
static inline int TTF_FontHeight(TTF_Font*f){(void)f;return 13;}
static inline int TTF_FontAscent(TTF_Font*f){(void)f;return 10;}
static inline int TTF_FontDescent(TTF_Font*f){(void)f;return -3;}
static inline SDL_Surface*TTF_RenderText_Solid(TTF_Font*f,const char*t,SDL_Color c){(void)f;(void)t;(void)c;return 0;}
#define TTF_RenderText_Blended TTF_RenderText_Solid
#define TTF_RenderUTF8_Blended TTF_RenderText_Solid
static inline int TTF_GlyphMetrics(TTF_Font*f,Uint16 c,int*a,int*b,int*d,int*e,int*g){(void)f;(void)c;(void)a;(void)b;(void)d;(void)e;if(g)*g=6;return -1;}
