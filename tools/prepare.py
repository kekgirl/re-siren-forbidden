#!/usr/bin/env python3
"""prepare.py --game=<disc image> --data=<folder> : builds the game on the player's PC with the compiler that comes
in the package (made by package.py). Started by re-siren-forbidden.exe.

Prints "progress <0-1> <text>" lines, and "wrong-input game <reason>" when the disc image is not the right one.
"""
import argparse, concurrent.futures, ctypes, glob, hashlib, os, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
BUILDER = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import disc

BELOW_NORMAL = 0x4000  # the PC stays usable meanwhile
UNITY = 8


def progress(value, text):
    print('progress %.3f %s' % (value, text), flush=True)


def fail(text):
    print(text, flush=True)
    sys.exit(1)


def command(*parts, folder=None):
    done = subprocess.run(parts, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=BELOW_NORMAL)
    if done.returncode:
        raise RuntimeError(done.stdout.decode('utf-8', 'replace')[-1500:] + '\nThis step failed: %s (code %d)' % (
            os.path.basename(parts[0]), done.returncode))


def free_memory():
    class Status(ctypes.Structure):
        _fields_ = [('size', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in 'abcdefg']
    status = Status(size=ctypes.sizeof(Status))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
    return status.b  # ullAvailPhys


def link(build, count):
    """The linker reads the list in the system's code page, so the paths in it are relative and plain."""
    libraries = os.path.join(build, 'lib')
    shutil.copytree(os.path.join(BUILDER, 'lib'), libraries, dirs_exist_ok=True)
    with open(os.path.join(BUILDER, 'link.txt')) as f:
        options = [x.replace('{builder}/', '') for x in f.read().split('\n') if x]
    with open(os.path.join(build, 'list.txt'), 'w') as f:
        f.write('\n'.join(['obj/%d.o' % i for i in range(count)] + options))
    command(os.path.join(BUILDER, 'ucrt64', 'bin', 'g++.exe'), '@list.txt', '-o', 're-siren-game.exe.new', folder=build)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--game', required=True)
    parser.add_argument('--data', required=True)
    parser.add_argument('--jobs', type=int, default=0)
    args = parser.parse_args()
    started = time.time()
    with open(os.path.join(BUILDER, 'version.txt')) as f:
        version = f.read().strip()
    data = os.path.abspath(args.data)
    build, stamp = os.path.join(data, 'build'), os.path.join(data, 'build', 'version.txt')
    program = os.path.join(build, 're-siren-game.exe')
    if os.path.exists(stamp) and os.path.exists(program) and open(stamp).read().strip() == version:
        return progress(1, 'Already built')

    try:
        (BUILDER + build).encode('mbcs', 'strict')
    except UnicodeEncodeError:
        fail('The compiler cannot read this folder name. Move everything to a folder with plain letters, such as C:\\Games.')
    progress(0, 'Reading the disc')
    if not os.path.isfile(args.game):
        print('wrong-input game This file does not exist.')
        fail('The disc image was not found: ' + args.game)
    shutil.rmtree(build, ignore_errors=True)
    source, objects = os.path.join(build, 'src'), os.path.join(build, 'obj')
    os.makedirs(objects, exist_ok=True)
    if shutil.disk_usage(build).free < 1_500_000_000:
        fail('Not enough room: 1.5 GB must be free on this drive while the game is built.')
    try:
        disc.extract(args.game, data)
        elf = os.path.join(data, 'SCES_519.20')
        with open(elf, 'rb') as f:
            import generate
            if hashlib.md5(f.read()).hexdigest() != generate.ELF_MD5:
                raise disc.BadDisc('This is not the European Forbidden Siren (SCES-51920).')
    except (disc.BadDisc, OSError, IndexError, ValueError) as error:
        print('wrong-input game %s' % error)
        fail(str(error))

    progress(0.02, 'Translating the game')
    shutil.copytree(os.path.join(BUILDER, 'engine'), source)
    runtime = os.path.join(source, 'ps2xRuntime')
    command(sys.executable, os.path.join(HERE, 'generate.py'), os.path.join(BUILDER, 'ps2_recomp.exe'), elf,
            os.path.join(build, 'translated'), runtime)

    # One header compiled first, then the translated files, eight at a time; the big ones on their own.
    progress(0.07, 'Building the game')
    compiler = os.path.join(BUILDER, 'ucrt64', 'bin', 'g++.exe')
    os.environ['PATH'] = os.path.dirname(compiler) + os.pathsep + os.environ.get('PATH', '')  # its own libraries
    with open(os.path.join(BUILDER, 'flags.txt')) as f:
        flags = [x.replace('{src}', source) for x in f.read().split('\n') if x]
    header = os.path.join(objects, 'all.h')
    with open(header, 'w') as f:
        f.write(''.join('#include "%s"\n' % x for x in ('ps2_runtime_macros.h', 'ps2_runtime.h', 'ps2_recompiled_functions.h',
                                                        'ps2_recompiled_stubs.h', 'ps2_syscalls.h', 'ps2_stubs.h')))
    command(compiler, *flags, '-x', 'c++-header', header, '-o', header + '.gch')
    files = sorted(glob.glob(os.path.join(runtime, 'src', 'runner', '*.cpp')), key=os.path.getsize, reverse=True)
    groups = [[f] for f in files if os.path.getsize(f) > 200_000]
    rest = files[len(groups):]
    count = max(1, len(rest) // UNITY)
    groups += [rest[i::count] for i in range(count)]  # evenly mixed sizes
    groups += [[os.path.join(runtime, 'src', 'main.cpp')], [os.path.join(runtime, 'src', 'lib', 'vu', 'ps2_vu1_core.cpp')]]
    weights = [sum(map(os.path.getsize, g)) + 40_000 for g in groups]
    order = sorted(range(len(groups)), key=lambda i: -weights[i])

    def build_group(i):
        # Paths relative to the source folder keep the lines short.
        unit, out = os.path.join(objects, '%d.cpp' % i), os.path.join(objects, '%d.o' % i)
        with open(unit, 'w', encoding='utf-8') as f:
            f.write(''.join('#include "%s"\n' % os.path.relpath(x, objects).replace('\\', '/') for x in groups[i]))
        shared = ['-include', header] if 'runner' in groups[i][0] else []
        command(compiler, *flags, *shared, '-c', unit, '-o', out)
        return i

    jobs = args.jobs or max(1, min((os.cpu_count() or 2) * 3 // 4, int(free_memory() // 900_000_000)))
    print('%d files, %d compilers at once' % (len(files), jobs), flush=True)
    done = 0
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        tasks = [pool.submit(build_group, i) for i in order]
        try:
            for task in concurrent.futures.as_completed(tasks):
                done += weights[task.result()]
                progress(0.08 + 0.89 * done / sum(weights), 'Building the game')
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise

    progress(0.98, 'Putting it together')
    link(build, len(groups))
    os.replace(program + '.new', program)
    for folder in (source, objects, os.path.join(build, 'translated'), os.path.join(build, 'lib')):
        shutil.rmtree(folder, ignore_errors=True)
    with open(stamp, 'w') as f:
        f.write(version)
    print('Built in %d seconds' % (time.time() - started))
    progress(1, 'Ready')


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    try:
        main()
    except (RuntimeError, OSError, AssertionError) as error:
        fail(str(error))
