/* What MinGW's msvcrt lacks for pcrecomp's POSIX layer on Windows hosts. */
#include <stdlib.h>

static int set_fmode(int mode) { _fmode = mode; return 0; }
int (*__imp__set_fmode)(int) = set_fmode;
