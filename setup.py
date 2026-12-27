#!/usr/bin/env python3
"""Re-Siren Forbidden: builds the game from your own disc image.

    python setup.py "path/to/Forbidden Siren (Europe).iso"

Needs Python 3.9+, CMake 3.21+, Git and a C++20 compiler (see README.md). The result is in the play folder.
"""
import argparse, os, shutil, struct, subprocess, sys

ROOT = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == 'nt'


def extract(iso, out):
    """Copies the disc's files except the big SIREN.0xx ones, which the game reads from the image itself."""
    with open(iso, 'rb') as f:
        def sectors(at, size):
            f.seek(at * 2048)
            return f.read(size)

        def walk(at, size, path, depth=0):
            data, i = sectors(at, size), 0
            while i < size:
                length = data[i]
                if length == 0:  # records never cross a sector
                    i = (i // 2048 + 1) * 2048
                    continue
                record = data[i:i + length]
                i += length
                name = record[33:33 + record[32]]
                if name in (b'\0', b'\1'):
                    continue
                name = name.decode('ascii').split(';')[0]
                if not name.replace('.', '').replace('_', '').isalnum():
                    sys.exit('Unexpected file name on the disc: %r' % name)
                start, = struct.unpack_from('<I', record, 2)
                bytes_, = struct.unpack_from('<I', record, 10)
                if record[25] & 2:
                    if depth < 8:
                        walk(start, bytes_, os.path.join(path, name), depth + 1)
                elif bytes_ < 50_000_000:
                    os.makedirs(path, exist_ok=True)
                    with open(os.path.join(path, name), 'wb') as target:
                        target.write(sectors(start, bytes_))

        volume = sectors(16, 2048)
        if volume[1:6] != b'CD001':
            sys.exit('%s is not a disc image (.iso).' % iso)
        walk(struct.unpack_from('<I', volume, 158)[0], struct.unpack_from('<I', volume, 166)[0], out)


def find_cmake():
    found = shutil.which('cmake')
    if not found and WINDOWS:  # the copy that comes with Visual Studio
        for base in (os.environ.get('ProgramFiles(x86)', ''), os.environ.get('ProgramFiles', '')):
            for edition in ('BuildTools', 'Community', 'Professional', 'Enterprise'):
                path = os.path.join(base, 'Microsoft Visual Studio', '2022', edition, 'Common7', 'IDE', 'CommonExtensions',
                                    'Microsoft', 'CMake', 'CMake', 'bin', 'cmake.exe')
                if os.path.exists(path):
                    return path
    return found or sys.exit('CMake was not found. See README.md.')


def run(*command):
    print('>', ' '.join(command), flush=True)
    if subprocess.run(command).returncode:
        sys.exit('This step failed: ' + ' '.join(command))


def built(folder, name):
    """Visual Studio adds a Release folder, the other generators do not."""
    name += '.exe' if WINDOWS else ''
    for path in (os.path.join(folder, 'Release', name), os.path.join(folder, name)):
        if os.path.exists(path):
            return path
    sys.exit(name + ' was not built.')


def main():
    parser = argparse.ArgumentParser(description='Builds Re-Siren Forbidden from your own disc image.')
    parser.add_argument('iso', help='Forbidden Siren (Europe, SCES-51920), .iso')
    parser.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2), help='compilers at once (each may need 1 to 2 GB)')
    parser.add_argument('--build', default=os.path.join(ROOT, 'build'))
    parser.add_argument('--play', default=os.path.join(ROOT, 'play'))
    args = parser.parse_args()
    iso, cmake, runtime = os.path.abspath(args.iso), find_cmake(), os.path.join(ROOT, 'ps2xRuntime')
    jobs = str(args.jobs)

    print('1/4 Reading the disc')
    os.makedirs(args.play, exist_ok=True)
    extract(iso, args.play)
    elf = os.path.join(args.play, 'SCES_519.20')
    if not os.path.exists(elf):
        sys.exit('This is not the European Forbidden Siren (SCES-51920).')

    print('2/4 Building the recompiler')
    tool = os.path.join(args.build, 'r')  # short: Windows limits path length
    run(cmake, '-S', ROOT, '-B', tool, '-DPS2X_BUILD_RUNTIME=OFF', '-DCMAKE_BUILD_TYPE=Release')
    run(cmake, '--build', tool, '--config', 'Release', '--target', 'ps2_recomp', '--parallel', jobs)

    print('3/4 Translating the game')
    run(sys.executable, os.path.join(ROOT, 'tools', 'generate.py'), built(os.path.join(tool, 'ps2xRecomp'), 'ps2_recomp'), elf,
        os.path.join(args.build, 'translated'), runtime)

    print('4/4 Building the game (this is the long part)')
    game = os.path.join(args.build, 'g')
    run(cmake, '-S', ROOT, '-B', game, '-DPS2X_BUILD_RECOMP=OFF', '-DCMAKE_BUILD_TYPE=Release')
    run(cmake, '--build', game, '--config', 'Release', '--target', 'ps2EntryRunner', '--parallel', jobs)
    program = built(os.path.join(game, 'ps2xRuntime'), 're-siren-forbidden')
    shutil.copy2(program, args.play)
    for name in os.listdir(os.path.dirname(program)):
        if name.lower().endswith('.dll'):
            shutil.copy2(os.path.join(os.path.dirname(program), name), args.play)
    settings = os.path.join(args.play, 'siren.cfg')
    if not os.path.exists(settings):
        with open(settings, 'w', encoding='utf-8', newline='\n') as f:
            f.write('1920x1080 fullscreen=1 crt=1 wide=1 vsync=1\n%s\n' % iso)
    print('Done. Start', os.path.join(args.play, os.path.basename(program)))


if __name__ == '__main__':
    main()
