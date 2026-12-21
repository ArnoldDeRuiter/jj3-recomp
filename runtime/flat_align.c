/* 32-bit hosts: a reservation anywhere is 64 KB-aligned, as Windows gives it; Unreal's allocator finds a block's pool by its top 16 bits. */
#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>

uint32_t __real_hle_vm_reserve(uint32_t va, uint32_t size);
extern void (*hle_on_alloc_fail)(const char *what, uint32_t n);

uint32_t __wrap_hle_vm_reserve(uint32_t va, uint32_t size)
{
    if (va || !size) return __real_hle_vm_reserve(va, size);
    const uintptr_t gran = 0x10000, n = ((uintptr_t)size + 0xFFF) & ~(uintptr_t)0xFFF;
    uint8_t *p = mmap(NULL, n + gran, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) { if (hle_on_alloc_fail) hle_on_alloc_fail("pages", size); return 0; }
    const uintptr_t at = ((uintptr_t)p + gran - 1) & ~(gran - 1);
    if (at > (uintptr_t)p) munmap(p, at - (uintptr_t)p);                      /* the part before */
    if ((uintptr_t)p + gran > at) munmap((void *)(at + n), (uintptr_t)p + gran - at);   /* the part after */
    return (uint32_t)at;
}
