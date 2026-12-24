/* The runtime's own letters, as no target can count on a system font: five dots wide at most, seven rows and two below the line. */
#pragma once
#include <stdint.h>
enum { LETTER_ROWS = 9, TEXT_HEIGHT = 13, TEXT_TOP = 2 };       /* a line of Windows text, and where the capitals start in it */
const uint8_t *letter(char c);                                  /* its rows, the leftmost dot 16 */
int text_width(const char *s, int n);                           /* n characters side by side, each as wide as it is */
typedef struct { uint32_t *pixels; int stride, left, top, right, bottom; } Canvas;      /* stride in pixels; nothing is drawn outside the rest */
void draw_text(const Canvas *to, int x, int y, const char *s, int n, uint32_t colour);
void draw_box(const Canvas *to, int x, int y, int w, int h, uint32_t colour);
