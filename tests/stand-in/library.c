/* The stand-in's DLL. It is linked at an address it cannot have, so its pointers have to be moved, and it is called SoftDrv, whose MMX the build turns into vectors. */
#include <windows.h>
#include <mmintrin.h>

static int g_attached;
static int *volatile g_where = &g_attached;          /* a pointer in the data, which the move has to correct */

BOOL WINAPI start_library(HINSTANCE self, DWORD why, void *reserved)
{
    (void)self; (void)reserved;
    if (why == DLL_PROCESS_ATTACH) *g_where = 1;
    return TRUE;
}

__declspec(dllexport) int attached(void) { return g_attached; }

/* Makes pixels lighter, two at a time, and never lighter than white. */
__declspec(dllexport) void add_light(unsigned *pixels, unsigned count, unsigned light)
{
    const __m64 both = _mm_set1_pi32((int)light);
    for (__m64 *p = (__m64 *)pixels; count > 1; count -= 2, p++) *p = _mm_adds_pu8(*p, both);
    _mm_empty();
}
