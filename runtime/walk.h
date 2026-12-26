/* walk.c: the script's goto=X/Y, dash=X/Y, leap=X/Y, jump=X/Y and fight=X/Y. */
#pragma once
enum { WALK, WALK_LEAPING, WALK_DASHING, WALK_JUMPING, WALK_FIGHTING };
void walk_begin(int x, int y, int how);
int walk_step(void);                           /* once a frame; 1: there, -1: died */
void walk_end(void);                           /* gave up, or died */
