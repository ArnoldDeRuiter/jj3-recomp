#!/usr/bin/env python3
"""Lift the program and the DLLs Jazz Jackrabbit 3 runs into C. Usage: lift.py --pcrecomp DIR SYSTEM_DIR GEN_DIR

Each module is relocated to its place in MODULES first, so every sub_XXXXXXXX is unique across modules, then its
functions are found from its entry and exports and lifted with pcrecomp's drive32, which gives every function that
installs an exception frame its landing pad. One dispatch table covers them all; the runtime maps and binds them.
"""
import argparse
import json
import os
import re
import sys
import time

# (file, base): the linked base, or a free one where two modules overlap. Loaded in this order.
MODULES = [
    ('MSVCRT.dll', 0x11600000),         # rebased from 0x78000000: every module below 0x11700000 fits a 32-bit host and wasm
    ('Core.dll', 0x10100000),
    ('Engine.dll', 0x10300000),
    ('Window.dll', 0x11000000),
    ('Jazz3d.exe', 0x10900000),
    ('WinDrv.dll', 0x11100000),
    ('Render.dll', 0x10B00000),
    ('SoftDrv.dll', 0x10D00000),
    ('Galaxy.dll', 0x10600000),
    ('Fire.dll', 0x11200000),
    ('IpDrv.dll', 0x10700000),
    ('UWeb.dll', 0x11300000),
    ('OpenGLDrv.dll', 0x10000000),      # Unreal's OpenGL renderer, used with --opengl
    ('Editor.dll', 0x11400000),         # rebased: overlaps Core and Engine; loaded for the native classes some maps name
]
STAND_IN = [('SoftDrv.dll', 0x10D00000), ('stand-in.exe', 0x10900000)]        # tests/stand-in, for tests without the game
SPLIT = 300


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = (h ^ b) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


def eh_starts(data, info, Cs, arch, mode, eh_frame):
    """Every address whose prologue installs an MSVC exception frame, and the catch blocks it names: functions of their
    own, even right after a call that never returns, which the function finder runs on into (and the frame then gets
    no landing pad)."""
    import pefile
    import eh32
    pe = pefile.PE(data=data, fast_load=True)
    image = pe.get_memory_mapped_image()
    base = info.image_base

    def read(va, n):
        o = va - base
        return image[o:o + n] if 0 <= o < len(image) else None

    md = Cs(arch, mode)
    md.detail = True
    found, funclets = set(), set()
    lo, hi = info.code_start - base, info.code_end - base
    for pattern, back in ((b'\x6a\xff\x68', (0, 3)), (b'\xb8', (0,))):
        i = image.find(pattern, lo, hi)
        while i >= 0:
            for k in back:
                if k and image[i - k:i] != b'\x55\x8b\xec':
                    continue
                if pattern == b'\xb8' and image[i + 5:i + 6] != b'\xe8':
                    continue
                va = base + i - k
                r = eh_frame(md, read, list(md.disasm(read(va, 64) or b'', va))[:12])
                if r is not None:
                    found.add(va)
                    handler = int.from_bytes(image[i + 3:i + 7] if pattern != b'\xb8' else image[i + 1:i + 5], 'little')
                    fi = eh32.funcinfo(read, handler)
                    if fi is not None:
                        funclets.update(eh32.catch_funclets(read, fi))   # called by MSVCRT, even when they never come back
            i = image.find(pattern, i + 1, hi)
    return sorted(found), sorted(funclets)


ASM_IN_DATA = {'Fire.dll'}      # hand-written loops kept in .data, which patch their own operands before they run


def data_as_code(data):
    """The image with .data marked as code, and the operand fields the code rewrites: (image, dword sites, byte sites)."""
    import re
    import pefile
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    pe = pefile.PE(data=data)
    base = pe.OPTIONAL_HEADER.ImageBase
    sec = next(s for s in pe.sections if s.Name.rstrip(b'\0') == b'.data')
    sec.Characteristics |= 0x20000020                       # IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_CNT_CODE
    lo, hi = base + sec.VirtualAddress, base + sec.VirtualAddress + sec.Misc_VirtualSize
    image = pe.get_memory_mapped_image()
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    sites, sites8 = set(), set()
    write = re.compile(r'(byte|word|dword) ptr \[(0x[0-9a-f]+)\],')
    for s in pe.sections:
        if not s.Characteristics & 0x20000000:
            continue
        start = base + s.VirtualAddress
        for ins in md.disasm(image[s.VirtualAddress:s.VirtualAddress + s.Misc_VirtualSize], start):
            m = write.match(ins.op_str)
            if m and ins.mnemonic in ('mov', 'add', 'sub', 'or', 'and', 'xor') and lo <= int(m.group(2), 16) < hi:
                (sites8 if m.group(1) == 'byte' else sites).add(int(m.group(2), 16))
    return pe.write(), sites, sites8


def code_templates(data):
    """Code a module copies into memory it allocates and then runs there (Galaxy's mixers): every `mov ecx, length;
    mov esi, source; rep movsb` whose source is code, and each dword the copier then writes into such a copy
    (`mov [reg + site], reg`, site inside the template). Returns ([(start, length)], {site, ...})."""
    import re
    import pefile
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    pe = pefile.PE(data=data)
    base = pe.OPTIONAL_HEADER.ImageBase
    image = pe.get_memory_mapped_image()
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    text = next(s for s in pe.sections if s.Name.rstrip(b'\0') == b'.text')
    lo, hi = base + text.VirtualAddress, base + text.VirtualAddress + text.Misc_VirtualSize
    templates, writes = set(), set()
    ecx = esi = None
    for ins in md.disasm(image[text.VirtualAddress:text.VirtualAddress + text.Misc_VirtualSize], lo):
        if ins.mnemonic == 'mov' and re.fullmatch(r'ecx, 0x[0-9a-f]+', ins.op_str):
            ecx = int(ins.op_str[5:], 16)
        elif ins.mnemonic == 'mov' and re.fullmatch(r'esi, 0x[0-9a-f]+', ins.op_str):
            esi = int(ins.op_str[5:], 16)
        elif ins.mnemonic == 'rep movsb' and ecx and esi and lo <= esi < hi:
            templates.add((esi, ecx))
            ecx = esi = None
        m = re.fullmatch(r'dword ptr \[e[a-z]{2} \+ (0x[0-9a-f]+)\], e[a-z]{2}', ins.op_str)
        if ins.mnemonic == 'mov' and m:
            writes.add(int(m.group(1), 16))
    sites = {w for w in writes if any(a <= w and w + 4 <= a + n for a, n in templates)}
    return sorted(templates), sites


def patched_lifter(Lifter, sites, sites8):
    """drive32's Lifter, told which operand fields the program rewrites."""
    class Patched(Lifter):
        def __init__(self, *args, **kw):
            kw.setdefault('patch_sites', sites)
            kw.setdefault('patch_sites8', sites8)
            super().__init__(*args, **kw)
    return Patched


def bounded(true_extent, framed, bisect):
    """true_extent that never walks into a function installing an exception frame: after a call that never returns,
    MSVC pads with a nop, and the walk ran on into the next function, which then lost its landing pad."""
    def walk(md, code, code_start, start, hard_end, entries, **kw):
        i = bisect.bisect_right(framed, start)
        if i < len(framed):
            hard_end = min(hard_end, framed[i])
        return true_extent(md, code, code_start, start, hard_end, entries, **kw)
    return walk


def bare_returns(data, info):
    """Functions that are one `ret`, reached through the linker's jump table (`jmp target`): the function finder leaves them out."""
    import pefile
    image, base = pefile.PE(data=data, fast_load=True).get_memory_mapped_image(), info.image_base
    lo, hi, found = info.code_start - base, info.code_end - base, set()
    i = image.find(b'\xe9', lo, hi)
    while i >= 0:
        to = i + 5 + int.from_bytes(image[i + 1:i + 5], 'little', signed=True)
        if image[i + 5:i + 6] == b'\xe9' and lo <= to < hi and image[to:to + 2] == b'\xc3\x90' and (base + to) % 16 == 0:
            found.add(base + to)
        i = image.find(b'\xe9', i + 1, hi)
    return sorted(found)


UNALIGNED = (('*(float*)&MEM32(', 'MEMF('), ('*(float*)ADDR(', 'MEMF('), ('*(double*)ADDR(', 'MEMD('))


def through_mem_macros(out):
    """x87 loads and stores go through MEMF and MEMD, which machine.h makes unaligned on 32-bit ARM; elsewhere they mean the same."""
    for name in os.listdir(out):
        if not name.endswith('.c'):
            continue
        path = os.path.join(out, name)
        with open(path) as f:
            text = f.read()
        changed = text
        for cast, macro in UNALIGNED:
            changed = changed.replace(cast, macro)
        if changed != text:
            with open(path, 'w', newline='\n') as f:
                f.write(changed)


def direct_jumps(src, everything):
    """A jump to a fixed address of another body goes there itself, not through the search for an indirect call's target.
    Returns every address where a catch continues: a jump there has to stay a search, as it may end in a landing pad."""
    entries, resumes, paths = set(everything), set(), []
    for folder, _, names in os.walk(src):
        paths += [os.path.join(folder, n) for n in sorted(names) if n.endswith('.c')]
    texts = {}
    for path in paths:
        with open(path) as f:
            texts[path] = f.read()
        for at in re.findall(r'_eh_at\[\]\s*=\s*\{([^}]*)\}', texts[path]):
            resumes.update(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]+)', at))

    def jump(m):
        to = int(m.group(1), 16)
        return f'RECOMP_JUMP(sub_{to:08X}, 0x{to:08X}u);' if to in entries and to not in resumes else m.group(0)
    for path, text in texts.items():
        changed = re.sub(r'RECOMP_ITAIL\(0x([0-9A-Fa-f]+)u?\);', jump, text)
        # An entry in the middle of a body calls that body last: clang has to be told that it is a jump, or a loop through it fills the stack.
        changed = re.sub(r'(g_alias_entry = 0x[0-9A-Fa-f]+u; )(\w+)\(\); \}', r'\1JOIN_ENTER(\2); }', changed)
        if changed != text:
            with open(path, 'w', newline='\n') as f:
                f.write(changed)
    return sorted(resumes)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--pcrecomp', required=True)
    ap.add_argument('--only', help='lift just these modules, comma-separated, and keep the rest')
    ap.add_argument('--stand-in', action='store_true', help='lift the program of tests/stand-in instead')
    ap.add_argument('system')
    ap.add_argument('gen')
    a = ap.parse_args()
    for part in ('pe', 'disasm', 'lift'):
        sys.path.insert(0, os.path.join(a.pcrecomp, 'tools', part))
    import pefile
    from disasm32 import Disassembler
    import bisect
    import drive32
    from drive32 import lift_image
    lifter_class = drive32.Lifter
    from pe_analyze import analyze_pe, build_iat_map
    from rebase import rebase
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    from generate import true_extent
    from eh32 import frame as eh_frame

    rebased, src, include = (os.path.join(a.gen, d) for d in ('rebased', 'src', 'include'))
    for d in (rebased, src, include):
        os.makedirs(d, exist_ok=True)
    table, everything, copies = [], [], []
    for name, base in STAND_IN if a.stand_in else MODULES:
        t0 = time.time()
        original = os.path.join(a.system, name)
        data, size, _ = rebase(original, base)
        sites = sites8 = set()
        if name in ASM_IN_DATA:
            data, sites, sites8 = data_as_code(data)
        templates, tsites = code_templates(data)
        sites = sites | tsites
        drive32.Lifter = patched_lifter(lifter_class, sites, sites8)
        path = os.path.join(rebased, name)
        with open(path, 'wb') as f:
            f.write(data)
        info = analyze_pe(path)
        pe = pefile.PE(path, fast_load=True)
        pe.parse_data_directories()
        entry = base + pe.OPTIONAL_HEADER.AddressOfEntryPoint
        stem = os.path.splitext(name)[0].lower()
        out, catalog = os.path.join(src, stem), os.path.join(rebased, stem + '.functions.json')
        table.append((name, base, size, entry, fnv(open(original, 'rb').read()), not name.lower().endswith('.exe')))
        if a.only and name.lower() not in a.only.lower().split(','):
            everything += json.load(open(os.path.join(rebased, stem + '.entries.json')))
            kept = os.path.join(rebased, stem + '.templates.json')
            copies += [tuple(t) for t in json.load(open(kept))] if os.path.exists(kept) else []
            continue
        seeds = [entry] + [base + s.address for s in getattr(pe, 'DIRECTORY_ENTRY_EXPORT', None).symbols
                           if s.address and info.code_start <= base + s.address < info.code_end] \
            if hasattr(pe, 'DIRECTORY_ENTRY_EXPORT') else [entry]
        framed, funclets = eh_starts(data, info, Cs, CS_ARCH_X86, CS_MODE_32, eh_frame)
        seeds += framed + funclets + [t for t, _ in templates] + bare_returns(data, info)
        json.dump([(t, n, sorted(x for x in tsites if t <= x < t + n)) for t, n in templates],
                  open(os.path.join(rebased, stem + '.templates.json'), 'w'))
        copies += [(t, n, sorted(x for x in tsites if t <= x < t + n)) for t, n in templates]
        drive32.true_extent = bounded(true_extent, framed, bisect)
        dis = Disassembler(data, info.image_base, info.sections)
        functions = dis.find_functions(info.code_start, info.code_end, build_iat_map(info), seeds=sorted(set(seeds)),
                                       release_operands=True)        # only the addresses are kept: drive32 decodes again
        with open(catalog, 'w') as f:
            json.dump({'functions': [{'address': x, 'entry_kind': 'start'} for x in sorted(functions)]}, f)
        stats, entries = lift_image(path, catalog, out, seeds=seeds, split=SPLIT, log=lambda s: print(s, flush=True))
        os.remove(os.path.join(out, 'recomp_part.c'))       # a part table is for hosts that link modules as DLLs
        through_mem_macros(out)
        if stats['errors']:
            sys.exit(f'lift: {stats["errors"]} functions of {name} did not lift')
        json.dump(entries, open(os.path.join(rebased, stem + '.entries.json'), 'w'))
        everything += entries
        print(f'{name}: {len(entries)} functions at 0x{base:08X}, {time.time() - t0:.0f} s', flush=True)

    everything = sorted(set(everything))
    resumes = direct_jumps(src, everything)
    with open(os.path.join(include, 'recomp_funcs.h'), 'w', newline='\n') as f:
        f.write('#pragma once\n#include <stdint.h>\nvoid recomp_not_lifted(uint32_t va);\n#define RECOMP_NOT_LIFTED(va) recomp_not_lifted(va)\n')
        f.write(''.join(f'void sub_{x:08X}(void);\n' for x in everything))
    with open(os.path.join(src, 'dispatch.c'), 'w', newline='\n') as f:
        f.write('#include "recomp_types.h"\n#include "recomp_funcs.h"\n\nconst recomp_dispatch_entry_t recomp_dispatch_table[] = {\n')
        f.write(''.join(f'    {{ 0x{x:08X}u, sub_{x:08X} }},\n' for x in everything))
        f.write(f'}};\nconst uint32_t recomp_dispatch_count = {len(everything)};\n')
    with open(os.path.join(src, 'modules.c'), 'w', newline='\n') as f:
        f.write('#include "modules.h"\n\nconst guest_module guest_modules[] = {\n')
        f.write(''.join(f'    {{ "{n}", 0x{b:08X}u, 0x{s:X}u, 0x{e:08X}u, 0x{h:016X}u, {int(dll)} }},\n' for n, b, s, e, h, dll in table))
        f.write(f'}};\nconst int guest_module_count = {len(table)};\n')
        for i, (t, n, at) in enumerate(copies):
            f.write(f'static const uint32_t sites_{i}[] = {{ {", ".join(f"0x{x:08X}u" for x in at)}{", " if at else ""}0 }};\n')
        f.write('const code_template code_templates[] = {\n')
        f.write(''.join(f'    {{ 0x{t:08X}u, 0x{n:X}u, sites_{i} }},\n' for i, (t, n, _) in enumerate(copies)))
        f.write(f'    {{ 0, 0, 0 }}\n}};\nconst int code_template_count = {len(copies)};\n')
        f.write(f'const uint32_t resume_points[] = {{ {", ".join(f"0x{x:08X}u" for x in resumes)}{", " if resumes else ""}0 }};\n')
    with open(os.path.join(include, 'program.h'), 'w', newline='\n') as f:
        program = ('stand-in', 'Stand-in', 'stand-in.exe') if a.stand_in else ('jj3', 'Jazz Jackrabbit 3', 'Jazz3d.exe')
        f.write('#pragma once\n#define PROGRAM_ID "%s"\n#define PROGRAM_TITLE "%s"\n#define PROGRAM_FILE "%s"\n' % program)
    print(f'lifted {len(everything)} functions in {len(table)} modules')


if __name__ == '__main__':
    main()
