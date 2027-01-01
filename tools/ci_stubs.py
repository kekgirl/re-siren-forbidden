#!/usr/bin/env python3
"""ci_stubs.py: empty stand-ins for the files made by generate.py, so that everything else can be compiled and
the launcher started without the game. The result cannot play anything."""
import os, re

RUNTIME = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'ps2xRuntime')
SIGNATURE = '(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime)'


def write(path, text):
    path = os.path.join(RUNTIME, path)
    if os.path.exists(path):
        raise SystemExit(path + ' exists: this folder already holds a translated game')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', newline='\n') as f:
        f.write(text)


used = set()
for name in ('siren_film_end.inl', 'siren_button_text.inl'):
    with open(os.path.join(RUNTIME, 'include', name), encoding='utf-8') as f:
        used |= set(re.findall(r'\bsub_[0-9A-F]{8}_0x[0-9a-f]+', f.read()))
types = '#include <cstdint>\nstruct R5900Context;\nclass PS2Runtime;\n'
write('include/ps2_recompiled_functions.h', '#pragma once\n' + types + ''.join('void %s%s;\n' % (n, SIGNATURE) for n in sorted(used)))
write('include/ps2_recompiled_stubs.h', '#pragma once\n' + types)
write('include/siren_extra_functions.inl', 'inline void registerSirenExtras(PS2Runtime &) {}\n')
write('include/siren_sound_functions.inl', 'inline void registerSirenSound(PS2Runtime &) {}\n')
write('src/lib/vu/siren_vu1_words.inl', 'static const uint32_t kWords[] = {0u};\nstatic const uint32_t kEntry[] = {0u};\n')
write('src/lib/vu/siren_vu1_code.inl', 'dispatch:\n    if (pc == ~0u) goto dispatch;\n    return false;\n')
write('src/runner/register_functions.cpp', '''#include "ps2_runtime.h"
#include <ps2_recompiled_functions.h>
extern const uint32_t g_ps2RecompiledFunctionTableBase = 0x100008u;
extern const uint32_t g_ps2RecompiledFunctionTableEnd = 0x10000cu;
extern const uint32_t g_ps2RecompiledFunctionTableSlotCount = 1u;
PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[1] = {};
void registerSirenTableFunctions(PS2Runtime &) {}
''' + ''.join('void %s(uint8_t *, R5900Context *, PS2Runtime *) {}\n' % n for n in sorted(used)))
