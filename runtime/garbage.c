/* Core's garbage collector marks an object by serializing it from inside the one that refers to it: one level of calls per object, which overflows
   a browser's worker. Here an object found on the way waits in a list instead; the same objects are marked (decisions §17). */
#include "machine.h"
#include "modules.h"
#include <stdlib.h>

/* FArchiveTagUsed::operator<<(UObject *&), as its table names it and where it is, and the flags of UObject it looks at. */
enum { TAG_THUNK = 0x101030FD, TAG = 0x1015D9A0, OBJECT_FLAGS = 0x1C, UNREACHABLE = 0x2, ELIMINATED = 0x400 };

static void tag(void)                        /* (reference), this in ecx: returns this */
{
    static uint32_t *waiting, slot;
    static size_t count, room;
    static int busy;
    const uint32_t archive = g_ecx, object = MEM32(A32(0));
    if (busy) {
        if (!object || (MEM32(object + OBJECT_FLAGS) & (UNREACHABLE | ELIMINATED)) != UNREACHABLE) { recomp_lookup(TAG)(); return; }
        if (count == room && !(waiting = realloc(waiting, (room = room ? 2 * room : 4096) * sizeof *waiting))) hle_fatal("no memory for the garbage collector");
        waiting[count++] = object;
        RET(archive, 1);
    }
    if (!slot) slot = hle_va(hle_heap_alloc(4, 1));
    busy = 1;
    recomp_lookup(TAG)();
    while (count) {
        MEM32(slot) = waiting[--count];
        MEM32(g_esp - 4) = slot, MEM32(g_esp - 8) = RECOMP_RETADDR, g_esp -= 8, g_ecx = archive;
        recomp_lookup(TAG)();
    }
    busy = 0, g_eax = archive;
}

recomp_func_t garbage_replaces(uint32_t va) { return va == TAG_THUNK ? tag : NULL; }
