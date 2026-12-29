/* walk.c: the script's goto=X/Y, dash=X/Y, leap=X/Y, jump=X/Y, fight=X/Y, shoot=X/Y, clear=X/Y and swim=X/Y/Z. */
#pragma once
enum { WALK, WALK_LEAPING, WALK_DASHING, WALK_JUMPING, WALK_FIGHTING, WALK_SHOOTING, WALK_CLEARING, WALK_SWIMMING };
void walk_begin(int x, int y, int z, int how);
int walk_step(void);                           /* once a frame; 1: there, -1: died */
void walk_end(void);                           /* gave up, or died */
void walk_guard(int within, int back, int seconds);      /* the script's guard=WITHIN/BACK/SECONDS */
void walk_style(int close, int quarters);      /* and style=CLOSE/QUARTERS */
