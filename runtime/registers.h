/* The x86's registers and flags between functions, next to each other: see "together" in CMakeLists.txt. */
#pragma once
#include <stdint.h>

/* Every 8 bytes: side by side the compiler reads and writes two or four at once, and a processor waits when one is read as it was not written. */
#define APART _Alignas(8) uint32_t
typedef struct { APART r_eax; APART r_ecx; APART r_edx; APART r_esp; APART r_ebx; APART r_esi; APART r_edi; APART r_ebp; APART r_flag_k; APART r_flag_a; APART r_flag_b; APART r_flag_cf; APART r_func; } Registers;
#undef APART
extern Registers g_registers;
#define g_eax g_registers.r_eax
#define g_ecx g_registers.r_ecx
#define g_edx g_registers.r_edx
#define g_esp g_registers.r_esp
#define g_ebx g_registers.r_ebx
#define g_esi g_registers.r_esi
#define g_edi g_registers.r_edi
#define g_ebp g_registers.r_ebp
#define g_flag_k g_registers.r_flag_k
#define g_flag_a g_registers.r_flag_a
#define g_flag_b g_registers.r_flag_b
#define g_flag_cf g_registers.r_flag_cf
#define g_cur_func g_registers.r_func
