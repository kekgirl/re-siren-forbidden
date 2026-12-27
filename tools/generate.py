#!/usr/bin/env python3
"""generate.py <ps2_recomp program> <SCES_519.20> <work folder> <ps2xRuntime folder>

Translates the game's program into C++ inside the ps2xRuntime folder. Everything written here comes from the
player's own disc, so none of it is in the repository.
"""
import concurrent.futures, glob, hashlib, os, re, shutil, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
CONFIG = os.path.join(HERE, '..', 'config')
ELF_MD5 = 'a372e93d227a2fdc38650e843d4d8763'
REMOTE_STUBS = ['sceSdRemoteInit@0x0011B138', 'sceSdTransToIOP@0x0011B1E8', 'sceSdRemote@0x0011B290']


def read(path):
    with open(path, encoding='utf-8', newline='') as f:
        return f.read().replace('\r\n', '\n')


def write(path, text):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def body(text):
    return text[text.index('// Function:'):] + '\n'


def replace(text, old, new, count=1):
    assert text.count(old) == count, (old[:80], text.count(old))
    return text.replace(old, new)


def name(address):
    return 'sub_%08X_0x%x' % (address, address)


def recompile(program, elf, work, tag, stubs):
    """One run of the recompiler; returns its output folder."""
    folder = os.path.join(work, tag)
    os.makedirs(folder)
    shutil.copy(elf, os.path.join(folder, 'SCES_519.20'))
    shutil.copy(os.path.join(CONFIG, 'functions_%s.csv' % tag), os.path.join(folder, 'functions.csv'))
    config = read(os.path.join(CONFIG, 'siren.toml'))
    config = replace(config, 'functions6.csv', 'functions.csv')
    config = replace(config, './output6/', './out/')
    config = replace(config, 'stubs = [\n', 'stubs = [\n' + ''.join('  "%s",\n' % s for s in stubs))
    write(os.path.join(folder, 'siren.toml'), config)
    with open(os.path.join(folder, 'log.txt'), 'w') as log:
        subprocess.run([os.path.abspath(program), 'siren.toml'], cwd=folder, stdout=log, stderr=log, check=True)
    return os.path.join(folder, 'out')


def entries(table, function):
    return re.findall(r'= ' + function + r'; // 0x([0-9a-f]+)', table)


def fix_bal(text):
    """`bal` calls an inner routine of the same function: its `jr $ra` must come back inside the function."""
    returns = sorted({int(r, 16) for r in re.findall(
        r'bal +\. [^\n]*\n(?:[^\n]*\n){1,4}?[^\n]*SET_GPR_U32\(ctx, 31, 0x([0-9A-F]+)u\)', text)})
    assert returns
    for r in returns:
        text = replace(text, '    ctx->pc = 0x%Xu;\n    // 0x%x:' % (r, r),
                       'label_%x: // bal return\n    ctx->pc = 0x%Xu;\n    // 0x%x:' % (r, r, r))
    switch = '        switch (jumpTarget) { ' + ' '.join('case 0x%xu: goto label_%x;' % (r, r) for r in returns) + ' default: break; }\n'
    return re.sub(r'(        ctx->in_delay_slot = false;\n        ctx->pc = jumpTarget;\n)(        #if defined\(PS2X_STRICT_RETURN)',
                  lambda m: m[1] + switch + m[2], text)


WIDE = '    // 0x2018f0: 0x46007c06  mov.s       $f16, $f15 (Delay Slot)\n    ctx->f[16] = FPU_MOV_S(ctx->f[15]);\n'


def vector_program(elf):
    """The game's one VU1 program, stored as six upload commands in a row."""
    data = open(elf, 'rb').read()
    at, code = 0x126498, b''
    while True:
        count, command = data[at - 2], data[at - 1]
        address, = struct.unpack_from('<H', data, at - 4)
        if command != 0x4A or address * 8 != len(code):
            return code
        size = (count or 256) * 8
        code += data[at:at + size]
        at += size + 8


def main(program, elf, work, runtime):
    found = hashlib.md5(open(elf, 'rb').read()).hexdigest()
    if found != ELF_MD5:
        sys.exit('This is not the European Forbidden Siren (SCES-51920): unexpected SCES_519.20 (%s).' % found)
    runner, include = os.path.join(runtime, 'src', 'runner'), os.path.join(runtime, 'include')
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    with concurrent.futures.ThreadPoolExecutor() as pool:
        a, b = pool.map(lambda x: recompile(program, elf, work, *x), (('a', REMOTE_STUBS), ('b', [])))

    files = {os.path.basename(p): read(p) for p in glob.glob(a + '/*.cpp')}
    header = read(a + '/ps2_recompiled_functions.h')
    table = files.pop('register_functions.cpp')
    table_b = read(b + '/register_functions.cpp')

    # Functions cut in two before a delay slot: the second list has them whole.
    joined = [0x13F8A0, 0x1BF030, 0x1C8410]
    for address in joined:
        files[name(address) + '.cpp'] = read('%s/%s.cpp' % (b, name(address)))

    # Three helpers reached only by tail jumps are registered by hand.
    text = regs = ''
    for address in (0x10FB00, 0x10FB20, 0x123448):
        n = name(address)
        text += body(files.pop(n + '.cpp'))
        for e in entries(table, n):
            regs += '    runtime.registerFunction(0x%su, %s);\n' % (e, n)
        table = re.sub(r'[^\n]*= ' + n + r'; // [^\n]*\n', '', table)
        header = replace(header, 'void %s(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime);\n' % n, '')
    write(include + '/siren_extra_functions.inl', '// Generated: functions only reached by tail jumps.\n' + text +
          '\ninline void registerSirenExtras(PS2Runtime &runtime)\n{\n' + regs + '}\n')
    for caller, target, source in ((0x119508, 0x10FB20, 0x1195C0), (0x1195C8, 0x10FB00, 0x1195E8), (0x128E88, 0x123448, 0x128E9C)):
        f = name(caller) + '.cpp'
        files[f] = replace(files[f], '    %s(rdram, ctx, runtime); return;\n' % name(target),
                           '    if (!runtime->dispatchGuestBranch(rdram, ctx, 0x%Xu, 0x%Xu, 0x0u, PS2Runtime::GuestBranchKind::DirectJump, "J")) {\n'
                           '        return;\n    }\n' % (target, source))

    # The game's own sound chip calls, instead of the runtime's stand-ins.
    text = regs = ''
    for address in (0x11B138, 0x11B1E8, 0x11B290):
        n = name(address)
        text += body(read('%s/%s.cpp' % (b, n)))
        for e in entries(table_b, n):
            regs += '    runtime.registerFunction(0x%su, %s);\n' % (e, n)
    write(include + '/siren_sound_functions.inl', '// Generated: the game\'s own sceSdRemoteInit / sceSdTransToIOP / sceSdRemote.\n' + text +
          '\ninline void registerSirenSound(PS2Runtime &runtime)\n{\n' + regs + '}\n')

    # Functions only reached through pointer tables, and the resume points gained by the joined ones.
    text = regs = declarations = ''
    for address in [int(x, 16) for x in read(CONFIG + '/pointer_functions.txt').split()]:
        n = name(address)
        if not os.path.exists('%s/%s.cpp' % (b, n)):
            continue
        text += body(read('%s/%s.cpp' % (b, n)))
        declarations += 'void %s(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime);\n' % n
        for e in entries(table_b, n):
            regs += '    if (!runtime.hasFunction(0x%su)) runtime.registerFunction(0x%su, %s);\n' % (e, e, n)
    for address in joined:
        for e in entries(table_b, name(address)):
            regs += '    if (!runtime.hasFunction(0x%su)) runtime.registerFunction(0x%su, %s);\n' % (e, e, name(address))
    write(include + '/siren_table_functions.inl', '// Generated: functions only reached through pointer tables.\n' + declarations + text +
          '\nvoid registerSirenTableFunctions(PS2Runtime &runtime)\n{\n' + regs + '}\n')
    table += '\n#include "ps2_runtime_macros.h"\n#include "siren_table_functions.inl"\n'

    # Corrections to translated code.
    for address in (0x1D41A0, 0x1D4DB8):
        f = name(address) + '.cpp'
        files[f] = fix_bal(files[f])
    f = name(0x201850) + '.cpp'  # 16:9
    files[f] = '#include "runtime/ps2_widescreen.h"\n' + replace(files[f], WIDE, WIDE + '    ctx->f[13] *= g_ps2WideScale; // widescreen\n')

    shutil.rmtree(runner, ignore_errors=True)
    os.makedirs(runner)
    files['register_functions.cpp'] = table
    for f, t in files.items():
        write(os.path.join(runner, f), t)
    write(include + '/ps2_recompiled_functions.h', header)
    shutil.copy(a + '/ps2_recompiled_stubs.h', include)

    code = vector_program(elf)
    assert len(code) == 0x2D00, len(code)
    with open(work + '/vu1.bin', 'wb') as f:
        f.write(code.ljust(0x4000, b'\0'))
    subprocess.run([sys.executable, HERE + '/vu2cpp.py', work + '/vu1.bin', '0', os.path.join(runtime, 'src', 'lib', 'vu')], check=True)
    print(len(files), 'files translated')


if __name__ == '__main__':
    main(*sys.argv[1:5])
