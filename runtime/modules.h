/* The program and its DLLs, each lifted at a fixed base: tools/lift.py writes the table. */
#pragma once
#include <stdint.h>

typedef struct {
    const char *name;
    uint32_t base, size, entry;
    uint64_t hash;                     /* FNV-1a of the original file */
    int dll;
} guest_module;
extern const guest_module guest_modules[];
extern const int guest_module_count;

/* Code a module copies into memory of its own and runs there: the copy runs as the lifted original. */
typedef struct {
    uint32_t start, length;
    const uint32_t *sites;             /* dwords the copier patches, 0-terminated */
} code_template;
extern const code_template code_templates[];
extern const int code_template_count;
extern const uint32_t resume_points[];        /* where a catch continues, then 0 */

#ifndef RECOMP_GENERATED_CODE
#include "win32hle.h"
void modules_load(const char *system_dir);      /* check, map and bind every module; stops the game on a wrong file */
void modules_attach(const char *name);          /* DllMain(PROCESS_ATTACH) of the module and of what it imports, once */
uint32_t modules_entry(void);                   /* the program's entry */
uint32_t guest_call(uint32_t va, int nargs, const uint32_t *args);   /* a guest function from a shim, under the machine already held */
extern const win32hle_shim module_shims[];
recomp_func_t modules_copied_code(uint32_t va);   /* the lifted template a copy at va holds, its patches taken over; 0 if none */
#endif
recomp_func_t garbage_replaces(uint32_t va);     /* garbage.c: what runs instead of the lifted function, or NULL */
