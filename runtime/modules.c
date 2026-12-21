/* Loads the lifted modules where they were lifted, binds them to each other and to pcrecomp's Windows layer, and runs their DllMains. */
#include "machine.h"
#include "modules.h"
#include "program.h"
#include "pe_format.h"
#include "pe_loader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char g_guest_dir[300];                   /* the modules' folder, as the game sees it */
static uint8_t g_attached[64];

static uint8_t *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = malloc((size_t)n);
    if (!data || fread(data, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(data); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return data;
}

static int module_index(const char *path)
{
    const char *name = path;
    for (const char *s = path; *s; s++)
        if (*s == '\\' || *s == '/' || *s == ':') name = s + 1;
    size_t n = strlen(name);
    for (int i = 0; i < guest_module_count; i++) {
        const char *m = guest_modules[i].name, *dot = strrchr(m, '.');
        if (!strcasecmp(name, m) || (n == (size_t)(dot - m) && !strncasecmp(name, m, n))) return i;
    }
    return -1;
}

static int module_at(uint32_t base)
{
    for (int i = 0; i < guest_module_count; i++)
        if (guest_modules[i].base == base) return i;
    return -1;
}

/* An export by name or ordinal (below 0x10000), from the export table in guest memory; 0 if none. */
static uint32_t export_of(int m, uint32_t name_or_ordinal)
{
    const uint32_t base = guest_modules[m].base, nt = base + MEM32(base + 0x3C);
    const uint32_t dir = MEM32(nt + 0x78), dir_size = MEM32(nt + 0x7C);
    if (!dir) return 0;
    const uint32_t e = base + dir, ordinal_base = MEM32(e + 16), functions = MEM32(e + 20), names = MEM32(e + 24);
    const uint32_t function_rvas = base + MEM32(e + 28), name_rvas = base + MEM32(e + 32), ordinals = base + MEM32(e + 36);
    uint32_t index = 0xFFFFFFFFu;
    if (name_or_ordinal < 0x10000u) {
        index = name_or_ordinal - ordinal_base;
    } else {
        const char *want = (const char *)hle_ptr(name_or_ordinal);
        uint32_t lo = 0, hi = names;                     /* the names are sorted */
        while (lo < hi) {
            const uint32_t mid = (lo + hi) / 2;
            const int c = strcmp(want, (const char *)hle_ptr(base + MEM32(name_rvas + 4 * mid)));
            if (!c) { index = MEM16(ordinals + 2 * mid); break; }
            if (c < 0) hi = mid; else lo = mid + 1;
        }
    }
    if (index >= functions || !MEM32(function_rvas + 4 * index)) return 0;
    const uint32_t rva = MEM32(function_rvas + 4 * index);
    if (rva >= dir && rva < dir + dir_size) hle_fatal("%s forwards an export, which is not done", guest_modules[m].name);
    return base + rva;
}

static void map(int m, const uint8_t *file, size_t len)
{
    const guest_module *g = &guest_modules[m];
    const pe_dos_header *dos = (const pe_dos_header *)file;
    const pe_nt_headers32 *nt = (const pe_nt_headers32 *)(file + dos->e_lfanew);
    const pe_opt_header32 *opt = &nt->OptionalHeader;
    const uint32_t span = (opt->SizeOfImage + 0xFFFu) & ~0xFFFu;
    if (hle_vm_reserve(g->base, span) != g->base) hle_fatal("no room for %s at %08X", g->name, g->base);
    memcpy(hle_ptr(g->base), file, opt->SizeOfHeaders);
    const pe_section_header *sec = (const pe_section_header *)((const uint8_t *)opt + nt->FileHeader.SizeOfOptionalHeader);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        uint32_t copy = sec[i].SizeOfRawData < sec[i].VirtualSize || !sec[i].VirtualSize ? sec[i].SizeOfRawData : sec[i].VirtualSize;
        if (copy && sec[i].PointerToRawData + (size_t)copy <= len) memcpy(hle_ptr(g->base + sec[i].VirtualAddress), file + sec[i].PointerToRawData, copy);
    }
    if (g->base != opt->ImageBase) {                       /* as tools/lift.py moved it before lifting */
        const pe_data_dir r = opt->DataDirectory[PE_DIR_BASERELOC];
        recomp_pe_relocate(g->base, r.VirtualAddress, r.Size, (int32_t)(g->base - opt->ImageBase));
        const uint32_t header = g->base + dos->e_lfanew;
        MEM32(header + 0x34) = g->base;
        MEM32(header + 8) += 1;
    }
    char guest[600];
    snprintf(guest, sizeof guest, "%s\\%s", g_guest_dir, g->name);
    hle_module_add(guest, g->base, opt->DataDirectory[PE_DIR_RESOURCE].VirtualAddress, opt->DataDirectory[PE_DIR_RESOURCE].Size, !g->dll);
}

/* Imports from another module go to its export; the rest to pcrecomp's answers, or to a stop that names the call. */
static void bind(int m)
{
    const uint32_t base = guest_modules[m].base, nt = base + MEM32(base + 0x3C), imports = MEM32(nt + 0x80);
    if (!imports) return;
    for (uint32_t d = base + imports; MEM32(d + 12); d += 20) {
        const char *dll = (const char *)hle_ptr(base + MEM32(d + 12));
        const int from = module_index(dll);
        uint32_t lookup = base + (MEM32(d) ? MEM32(d) : MEM32(d + 16)), slot = base + MEM32(d + 16);
        for (; MEM32(lookup); lookup += 4, slot += 4) {
            const uint32_t item = MEM32(lookup);
            uint32_t va;
            if (from >= 0) {
                va = export_of(from, item & 0x80000000u ? item & 0xFFFFu : base + item + 2);
                if (!va) hle_fatal("%s imports %s from %s, which does not export it", guest_modules[m].name,
                                   item & 0x80000000u ? "an ordinal" : (const char *)hle_ptr(base + item + 2), dll);
            } else if (item & 0x80000000u) {
                char name[96];
                size_t k = 0;
                for (; dll[k] && k < 80; k++) name[k] = (char)(dll[k] >= 'A' && dll[k] <= 'Z' ? dll[k] + 32 : dll[k]);
                snprintf(name + k, sizeof name - k, "#%u", item & 0xFFFFu);
                va = hle_resolve_or_stub(strdup(name));
            } else {
                const char *name = (const char *)hle_ptr(base + item + 2);
                if (g_config.verbose && !hle_resolve(name)) fprintf(stderr, "[modules] nothing answers %s!%s\n", dll, name);
                va = hle_resolve_or_stub(name);
            }
            MEM32(slot) = va;
        }
    }
}

void modules_load(const char *system_dir)
{
    hle_guest_path(system_dir, g_guest_dir, sizeof g_guest_dir);
    for (int m = 0; m < guest_module_count; m++) {
        char path[4200];
        size_t len;
        snprintf(path, sizeof path, "%s/%s", system_dir, guest_modules[m].name);
        uint8_t *file = slurp(path, &len);
        if (!file) { fprintf(stderr, "%s: no %s\n", PROGRAM_ID, path); exit(2); }
        uint64_t hash = 0xCBF29CE484222325u;
        for (size_t i = 0; i < len; i++) hash = (hash ^ file[i]) * 0x100000001B3u;
        if (hash != guest_modules[m].hash) { fprintf(stderr, "%s: %s is another version than the one this was built from\n", PROGRAM_ID, path); exit(2); }
        map(m, file, len);
        free(file);
    }
    for (int m = 0; m < guest_module_count; m++) bind(m);
}

uint32_t modules_entry(void)
{
    for (int m = 0; m < guest_module_count; m++)
        if (!guest_modules[m].dll) return guest_modules[m].entry;
    return 0;
}

uint32_t guest_call(uint32_t va, int nargs, const uint32_t *args)
{
    recomp_func_t f = recomp_lookup(va);
    if (!f) hle_fatal("no lifted function at %08X", va);
    const uint32_t esp = g_esp, ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp, func = g_cur_func;
    for (int i = nargs - 1; i >= 0; i--) PUSH32(g_esp, args[i]);
    PUSH32(g_esp, RECOMP_RETADDR);
    f();
    const uint32_t eax = g_eax;
    g_esp = esp, g_ebx = ebx, g_esi = esi, g_edi = edi, g_ebp = ebp, g_cur_func = func;
    return eax;
}

static void attach(int m)
{
    if (g_attached[m]) return;
    g_attached[m] = 1;
    const uint32_t base = guest_modules[m].base, nt = base + MEM32(base + 0x3C), imports = MEM32(nt + 0x80);
    for (uint32_t d = imports ? base + imports : 0; d && MEM32(d + 12); d += 20) {
        const int from = module_index((const char *)hle_ptr(base + MEM32(d + 12)));
        if (from >= 0) attach(from);
    }
    if (!guest_modules[m].dll) return;
    const uint32_t args[3] = { base, 1, 0 };            /* DLL_PROCESS_ATTACH */
    if (g_config.verbose) fprintf(stderr, "[modules] DllMain of %s\n", guest_modules[m].name);
    if (!guest_call(guest_modules[m].entry, 3, args)) hle_fatal("the DllMain of %s failed", guest_modules[m].name);
}

void modules_attach(const char *name)
{
    const int m = module_index(name);
    if (m < 0) hle_fatal("no module %s", name);
    attach(m);
}

/* ---- the module calls, in front of pcrecomp's for the lifted modules ---- */

static void wide_to_narrow(uint32_t w, char *out, size_t n)
{
    size_t k = 0;
    for (; w && MEM16(w + 2 * k) && k + 1 < n; k++) out[k] = (char)MEM16(w + 2 * k);
    out[k] = 0;
}

/* System DLLs a module loads by name to ask for calls pcrecomp answers: a handle that is no lifted module. */
enum { OPENGL32 = 0x7F0D0000 };           /* opengl32.dll: not lifted, its calls are the host's (opengl32.c) */
static uint32_t system_dll(const char *name)
{
    static const char *const names[] = { "opengl32", "gdi32", "user32", "kernel32" };
    for (uint32_t k = 0; k < sizeof names / sizeof *names; k++) {
        const size_t n = strlen(names[k]);
        if (strncasecmp(name, names[k], n) || (name[n] && strcasecmp(name + n, ".dll"))) continue;
        return k || g_config.opengl ? OPENGL32 + k * 0x10000u : 0;
    }
    return 0;
}
static uint32_t load(const char *name)
{
    const uint32_t system = system_dll(name);
    if (system) return system;
    const int m = module_index(name);
    if (m < 0) return 0;
    attach(m);
    return guest_modules[m].base;
}

static void k_LoadLibraryA(void)
{
    const uint32_t base = A32(0) ? load(ASTR(0)) : 0;
    if (base) RET(base, 1);
    hle_fatal("LoadLibraryA(\"%s\"): no such lifted module", A32(0) ? ASTR(0) : "");
}

static void k_LoadLibraryW(void)
{
    char name[300];
    wide_to_narrow(A32(0), name, sizeof name);
    const uint32_t base = load(name);
    if (base) RET(base, 1);
    if (g_config.verbose) fprintf(stderr, "[modules] LoadLibraryW(\"%s\"): no such module\n", name);
    hle_set_last_error(126);                              /* ERROR_MOD_NOT_FOUND: Unreal tries names in turn */
    RET(0, 1);
}

static void k_GetModuleHandleW(void)
{
    if (!A32(0)) RET(guest_modules[module_index(PROGRAM_FILE)].base, 1);
    char name[300];
    wide_to_narrow(A32(0), name, sizeof name);
    const int m = module_index(name);
    if (m >= 0) RET(guest_modules[m].base, 1);
    hle_set_last_error(126);
    RET(0, 1);
}

static void k_GetModuleFileNameW(void)
{
    const int m = module_at(A32(0) ? A32(0) : guest_modules[module_index(PROGRAM_FILE)].base);
    if (m < 0) hle_fatal("GetModuleFileNameW of %08X, which is no lifted module", A32(0));
    char path[600];
    snprintf(path, sizeof path, "%s\\%s", g_guest_dir, guest_modules[m].name);
    const uint32_t buf = A32(1), size = A32(2);
    uint32_t n = (uint32_t)strlen(path);
    if (!size) RET(0, 3);
    if (n >= size) n = size - 1;
    for (uint32_t k = 0; k < n; k++) MEM16(buf + 2 * k) = (uint8_t)path[k];
    MEM16(buf + 2 * n) = 0;
    RET(n, 3);
}

static void k_GetProcAddress(void)
{
    const int m = module_at(A32(0));
    const uint32_t what = A32(1);
    if (m < 0) {                                        /* a system DLL: pcrecomp's answer, by name */
        if (what < 0x10000u) hle_fatal("GetProcAddress of ordinal %u from %08X", what, A32(0));
        const char *name = (const char *)hle_ptr(what);
        const uint32_t va = A32(0) == OPENGL32 ? hle_resolve_or_stub(name) : hle_resolve(name);   /* OpenGLDrv wants every GL 1.1 name */
        if (!va) { if (g_config.verbose) fprintf(stderr, "[modules] GetProcAddress(%s): not answered\n", name); hle_set_last_error(127); }
        RET(va, 2);
    }
    const uint32_t va = export_of(m, what);
    if (!va) hle_set_last_error(127);                    /* ERROR_PROC_NOT_FOUND: Unreal asks for optional ones */
    RET(va, 2);
}

static void k_FreeLibrary(void) { RET(1, 1); }

const win32hle_shim module_shims[] = {
    { "LoadLibraryA", k_LoadLibraryA },
    { "LoadLibraryW", k_LoadLibraryW },
    { "GetModuleHandleW", k_GetModuleHandleW },
    { "GetModuleFileNameW", k_GetModuleFileNameW },
    { "GetProcAddress", k_GetProcAddress },
    { "FreeLibrary", k_FreeLibrary },
    { NULL, NULL }
};

/* ---- copied code: a template the program copied into its own memory runs as the lifted template ---- */

static int is_site(const code_template *t, uint32_t at)
{
    for (const uint32_t *s = t->sites; *s; s++)
        if (at >= *s && at < *s + 4) return 1;
    return 0;
}

static int holds(const code_template *t, uint32_t va)
{
    const uint8_t *copy = hle_ptr(va), *original = hle_ptr(t->start);
    for (uint32_t k = 0; k < t->length; k++)
        if (copy[k] != original[k] && !is_site(t, t->start + k)) return 0;
    return 1;
}

recomp_func_t modules_copied_code(uint32_t va)
{
    for (int i = 0; i < code_template_count; i++) {
        const code_template *t = &code_templates[i];
        if (!holds(t, va)) continue;
        for (const uint32_t *s = t->sites; *s; s++) MEM32(*s) = MEM32(va + (*s - t->start));   /* the lifted code reads them here */
        return recomp_lookup(t->start);
    }
    return 0;
}
