/* walk.c: the script's goto=X/Y, leap=X/Y and dash=X/Y. */
#pragma once
enum { WALK, WALK_LEAPING, WALK_DASHING };
void walk_begin(int x, int y, int how);
int walk_step(void);                           /* once a frame; 1: there */
void walk_end(void);                           /* gave up */
