#!/usr/bin/env python3
"""package.py: makes the Windows package, which builds the game on the player's PC without anything installed.

    python tools/package.py --gcc C:/msys64/ucrt64

Needs CMake, Ninja, Git and the MSYS2 UCRT64 GCC. The package is made from the repository's files only: this stops if
the folder holds a translated game. Result: package/re-siren-forbidden and the zip next to it.
"""
import argparse, glob, os, re, shutil, subprocess, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FLAGS = ('-O1 -std=gnu++20 -msse4.1 -fno-strict-aliasing -fwrapv -ffp-contract=off -DNDEBUG -DGRAPHICS_API_OPENGL_33 -DPLATFORM_DESKTOP '
         '-DPS2X_ENABLE_DEBUG_UI=1 -DPS2X_ENABLE_IOP_RPC_TRACE=1 -DPS2_RUNTIME_LOGS=1').split()
SYSTEM = ('bcrypt secur32 ws2_32 opengl32 glu32 winmm setupapi hid user32 gdi32 winspool shell32 ole32 oleaut32 uuid comdlg32 advapi32').split()


def run(*command, **options):
    done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace', **options)
    if done.returncode:
        sys.exit(done.stdout[-4000:] + '\nThis step failed: ' + ' '.join(command)[:300])
    return done.stdout


def copy(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copy2(source, target)


def inside(path, folder):
    path, folder = (os.path.normcase(os.path.abspath(x)) for x in (path, folder))
    return path.startswith(folder + os.sep)


def imports(program, objdump):
    return re.findall(r'DLL Name: (\S+)', run(objdump, '-p', program))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--gcc', required=True, help='the ucrt64 folder of MSYS2')
    parser.add_argument('--build', default=os.path.join(ROOT, 'build', 'p'))
    parser.add_argument('--out', default=os.path.join(ROOT, 'package'))
    parser.add_argument('--jobs', default='4')
    parser.add_argument('cmake', nargs='*', help='more settings for CMake')
    args = parser.parse_args()
    gcc, build = os.path.abspath(args.gcc), os.path.abspath(args.build)
    gxx, objdump = os.path.join(gcc, 'bin', 'g++.exe'), os.path.join(gcc, 'bin', 'objdump.exe')
    os.environ['PATH'] = os.path.join(gcc, 'bin') + os.pathsep + os.environ['PATH']
    runtime = os.path.join(ROOT, 'ps2xRuntime')
    if len(glob.glob(os.path.join(runtime, 'src', 'runner', '*.cpp'))) > 1:
        sys.exit('This folder holds a translated game. Make the package from a fresh copy of the repository.')
    if not os.path.isdir(os.path.join(runtime, 'src', 'runner')):
        run(sys.executable, os.path.join(ROOT, 'tools', 'ci_stubs.py'))

    home = os.path.expanduser('~')  # the builder's own folders stay out of the programs
    private = ['-ffile-prefix-map=%s=~' % x for x in (home, home.replace('\\', '/'))]
    print('1/4 Building the engine', flush=True)
    common = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=' + gcc.replace('\\', '/') + '/bin/gcc.exe',
              '-DCMAKE_CXX_COMPILER=' + gxx.replace('\\', '/'), '-DPS2X_ENABLE_SCCACHE=OFF', '-DCMAKE_C_FLAGS=' + ' '.join(private), '-DCMAKE_CXX_FLAGS=' + ' '.join(private), *args.cmake]
    r, g = os.path.join(build, 'r'), os.path.join(build, 'g')
    run('cmake', '-S', ROOT, '-B', r, *common, '-DPS2X_BUILD_RUNTIME=OFF', '-DENABLE_DECOMPRESSION=OFF', '-DCMAKE_EXE_LINKER_FLAGS=-static -s')
    run('cmake', '--build', r, '--target', 'ps2_recomp', '--parallel', args.jobs)
    run('cmake', '-S', ROOT, '-B', g, *common, '-DPS2X_BUILD_RECOMP=OFF')
    run('cmake', '--build', g, '--target', 'ps2_runtime', 'ps2_iop', 'imgui', 'rlImGui', 'siren_setup', 'ffmpeg_external', '--parallel', args.jobs)

    print('2/4 Collecting the files', flush=True)
    top = os.path.join(os.path.abspath(args.out), 're-siren-forbidden')
    builder = os.path.join(top, 'builder')
    if os.path.exists(top):
        shutil.rmtree(top)
    copy(os.path.join(g, 'setup', 're-siren-forbidden.exe'), os.path.join(top, 're-siren-forbidden.exe'))
    copy(os.path.join(r, 'ps2xRecomp', 'ps2_recomp.exe'), os.path.join(builder, 'ps2_recomp.exe'))
    for program in (os.path.join(top, 're-siren-forbidden.exe'), os.path.join(builder, 'ps2_recomp.exe')):
        for name in imports(program, objdump):  # a library found on this PC would be missing on the player's
            if os.path.exists(os.path.join(gcc, 'bin', name)):
                sys.exit('%s needs %s, which players do not have.' % (program, name))
    for name in ('prepare.py', 'generate.py', 'vu2cpp.py', 'disc.py'):
        copy(os.path.join(ROOT, 'tools', name), os.path.join(builder, 'tools', name))
    shutil.copytree(os.path.join(ROOT, 'config'), os.path.join(builder, 'config'))
    copy(os.path.join(ROOT, 'tools', 'recomplauncher.json'), os.path.join(top, 'recomplauncher.json'))
    with open(os.path.join(builder, 'version.txt'), 'w') as f:
        f.write(run('git', '-C', ROOT, 'describe', '--tags', '--always', '--dirty').strip() + '\n')

    # Python's own files, without what the scripts never use.
    base, tag = sys.base_prefix, 'python%d%d' % sys.version_info[:2]
    python = os.path.join(builder, 'python')
    for name in ('python.exe', tag + '.dll', 'vcruntime140.dll', 'vcruntime140_1.dll', 'LICENSE.txt'):
        copy(os.path.join(base, name), os.path.join(python, name))
    for name in os.listdir(os.path.join(base, 'DLLs')):
        if re.match(r'(_hashlib|_ctypes|libffi.*|libcrypto.*|_queue|select|_socket)\.(pyd|dll)$', name):
            copy(os.path.join(base, 'DLLs', name), os.path.join(python, name))
    skip = {'test', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'site-packages', '__pycache__', 'lib2to3', 'pydoc_data', 'venv'}
    with zipfile.ZipFile(os.path.join(python, tag + '.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
        for folder, folders, files in os.walk(os.path.join(base, 'Lib')):
            folders[:] = [x for x in folders if x not in skip]
            for name in files:
                if name.endswith('.py'):
                    z.write(os.path.join(folder, name), os.path.relpath(os.path.join(folder, name), os.path.join(base, 'Lib')))
    with open(os.path.join(python, tag + '._pth'), 'w') as f:
        f.write(tag + '.zip\n.\n')

    # The compiler and the headers: exactly what one compilation of each kind reads. GCC looks for its headers in
    # ../../ucrt64, so the folder keeps that name.
    cache = open(os.path.join(g, 'CMakeCache.txt')).read()
    deps = {}
    for name in ('raylib', 'imgui', 'rlImGui'):
        found = re.search('^FETCHCONTENT_SOURCE_DIR_%s:[A-Z]+=(.+)$' % name.upper(), cache, re.M)
        deps[name.lower()] = found.group(1) if found else os.path.join(g, '_deps', name.lower() + '-src')
    engine = os.path.join(builder, 'engine')
    roots = [(gcc, os.path.join(builder, 'ucrt64')), (os.path.join(deps['raylib'], 'src'), os.path.join(engine, 'raylib')),
             (deps['imgui'], os.path.join(engine, 'imgui')), (deps['rlimgui'], os.path.join(engine, 'rlimgui')), (ROOT, engine)]
    includes = [('ps2xRuntime/include',) * 2, ('ps2xRuntime/src/lib/Kernel',) * 2, ('ps2xIOP/include',) * 2,
                (os.path.join(deps['raylib'], 'src'), 'raylib'), (deps['rlimgui'], 'rlimgui'), (deps['imgui'], 'imgui')]
    local = FLAGS + ['-I' + os.path.join(ROOT, a) for a, _ in includes]
    sources = [os.path.join(runtime, x) for x in ('src/main.cpp', 'src/lib/vu/ps2_vu1_core.cpp', 'src/runner/register_functions.cpp')]
    generated = re.compile(r'siren_(extra|sound|table)_functions|ps2_recompiled_|siren_vu1_(code|words)|[\\/]runner[\\/]')
    everything = os.path.join(build, 'all.cpp')
    with open(everything, 'w') as f:
        f.write(''.join('#include "%s"\n' % x for x in ('stdexcept', 'ps2_runtime_macros.h', 'ps2_runtime.h', 'ps2_syscalls.h', 'ps2_stubs.h',
                                                        'runtime/ps2_widescreen.h')))
    for source in sources + [everything]:
        text = run(gxx, *local, '-M', source).replace('\\\n', ' ')
        for path in re.split(r'(?<!\\)\s+', text.split(': ', 1)[1].strip()):
            path = os.path.abspath(path.replace('\\ ', ' '))
            if generated.search(path) or path == os.path.abspath(everything):
                continue
            for root, target in roots:
                if inside(path, root):
                    copy(path, os.path.join(target, os.path.relpath(path, root)))
                    break
            else:
                sys.exit('A header from an unexpected place: ' + path)
    with open(os.path.join(builder, 'flags.txt'), 'w') as f:
        f.write('\n'.join(FLAGS + ['-I{src}/' + b for _, b in includes]) + '\n')

    print('3/4 The compiler and the libraries', flush=True)
    lib = os.path.join(builder, 'lib')
    copy(os.path.join(g, 'ps2xRuntime', 'libps2_runtime.a'), os.path.join(lib, 'libps2_runtime.a'))
    run(os.path.join(gcc, 'bin', 'ar.exe'), 'd', os.path.join(lib, 'libps2_runtime.a'), 'ps2_vu1_core.cpp.obj')  # built from the disc instead
    for path in ('ps2xRuntime/librlImGui.a', 'ps2xRuntime/libimgui.a', 'ps2xIOP/libps2_iop.a', '_deps/raylib-build/raylib/libraylib.a'):
        copy(os.path.join(g, path), os.path.join(lib, os.path.basename(path)))
    run(gxx, *local, *private, '-c', os.path.join(runtime, 'src', 'lib', 'ps2_debug_panel.cpp'), '-o', os.path.join(lib, 'debug_panel.o'))
    run(os.path.join(gcc, 'bin', 'windres.exe'), 'package.rc', os.path.join(lib, 'resources.o'), cwd=os.path.join(ROOT, 'assets'))
    ffmpeg = os.path.join(g, 'ThirdParty', 'ffmpeg-prefix', 'src', 'ffmpeg_external')
    video = ['avcodec', 'avformat', 'avutil', 'swresample', 'swscale']
    for name in video:
        copy(os.path.join(ffmpeg, 'bin', name + '.lib'), os.path.join(lib, name + '.lib'))
    wanted = [n for n in os.listdir(os.path.join(ffmpeg, 'bin')) if re.match('(%s)-' % '|'.join(video), n) and n.endswith('.dll')]
    while wanted:  # these and what they need
        name = wanted.pop()
        path = os.path.join(ffmpeg, 'bin', name)
        if os.path.exists(path) and not os.path.exists(os.path.join(top, name)):
            copy(path, os.path.join(top, name))
            wanted += imports(path, objdump)
    link = ['-static', '-s', '-mwindows', '-Wl,--stack,67108864'] + ['{builder}/lib/' + x for x in (
        'debug_panel.o', 'resources.o', 'libps2_runtime.a', 'librlImGui.a', 'libimgui.a', *(x + '.lib' for x in video),
        'libps2_iop.a', 'libraylib.a')] + ['-l' + x for x in SYSTEM]
    with open(os.path.join(builder, 'link.txt'), 'w') as f:
        f.write('\n'.join(link) + '\n')

    # A trial link of the stand-ins tells which system libraries and compiler programs are needed.
    objects = []
    for i, source in enumerate(sources):
        objects.append(os.path.join(build, 'trial%d.o' % i))
        run(gxx, *local, '-c', source, '-o', objects[-1])
    trace = run(gxx, *objects, *(x.replace('{builder}', builder) for x in link), '-Wl,--trace', '-o', os.path.join(build, 'trial.exe'))
    for line in trace.splitlines():
        path = re.sub(r'^\((.*)\).*|^(.*\.a)\(.*$', lambda m: m.group(1) or m.group(2), line.strip())
        if os.path.exists(path) and inside(path, gcc):
            copy(path, os.path.join(builder, 'ucrt64', os.path.relpath(os.path.abspath(path), gcc)))
    programs = [gxx, os.path.join(gcc, 'bin', 'as.exe'), os.path.join(gcc, 'bin', 'ld.exe')] + [
        run(gxx, '-print-prog-name=' + x).strip() for x in ('cc1plus.exe', 'collect2.exe')]
    programs += glob.glob(os.path.join(os.path.dirname(programs[3]), 'liblto_plugin.dll'))
    while programs:
        path = os.path.abspath(programs.pop())
        target = os.path.join(builder, 'ucrt64', os.path.relpath(path, gcc))
        if inside(path, gcc) and not os.path.exists(target):
            copy(path, target)
            programs += [p for p in (os.path.join(gcc, 'bin', n) for n in imports(path, objdump)) if os.path.exists(p)]

    print('4/4 Licences and zip', flush=True)
    for folder in glob.glob(os.path.join(gcc, 'share', 'licenses', '*')):
        if os.path.basename(folder) not in ('yaml-cpp', 'tzdata'):
            shutil.copytree(folder, os.path.join(top, 'licenses', os.path.basename(folder)))
    shutil.copytree(os.path.join(ffmpeg, 'licenses'), os.path.join(top, 'licenses', 'ffmpeg'))
    for name, path in (('raylib', deps['raylib']), ('imgui', deps['imgui']), ('rlimgui', deps['rlimgui']), ('re-siren-forbidden', ROOT)):
        for file in glob.glob(os.path.join(path, 'LICENSE*')) + glob.glob(os.path.join(path, 'COPYING*')):
            copy(file, os.path.join(top, 'licenses', name, os.path.basename(file)))
    copy(os.path.join(ROOT, 'docs', 'PACKAGE.md'), os.path.join(top, 'README.md'))
    size = 0
    archive = top + '-windows-x64.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for folder, _, files in os.walk(top):
            for name in files:
                path = os.path.join(folder, name)
                size += os.path.getsize(path)
                z.write(path, os.path.relpath(path, os.path.dirname(top)))
    print('%s: %.0f MB, %.0f MB unpacked' % (archive, os.path.getsize(archive) / 1e6, size / 1e6))


if __name__ == '__main__':
    main()
