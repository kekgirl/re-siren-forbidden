# Building

You need about 10 GB of free space, 16 GB of memory and Python 3.9 or newer. An internet connection is needed the
first time, for the libraries. The compilation is long: there are nearly 3000 translated files.

## Windows

1. Install [Git](https://git-scm.com/download/win), [Python](https://www.python.org/downloads/) and
   [Visual Studio 2022 Build Tools](https://aka.ms/vs/17/release/vs_BuildTools.exe) with "Desktop development with C++".
2. Put this folder somewhere with a short path, such as `C:\re-siren`.
3. Run `python setup.py "path\to\Forbidden Siren (Europe).iso"`

A PS3 controller needs the free DsHidMini driver.

## Linux

Debian and Ubuntu. Other distributions have the same packages under close names.

```sh
sudo apt install git cmake g++ pkg-config libavcodec-dev libavformat-dev libavutil-dev libswresample-dev libswscale-dev libasound2-dev libx11-dev libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev libgl1-mesa-dev libwayland-dev libxkbcommon-dev
python3 setup.py "path/to/Forbidden Siren (Europe).iso"
```

## macOS

**Not supported yet.** These steps have never been tried on a Mac. If you try them, please report what happens.

```sh
xcode-select --install
brew install cmake ffmpeg pkg-config
python3 setup.py "path/to/Forbidden Siren (Europe).iso"
```

## If it stops

- **Memory runs out**: add `--jobs 2`.
- **"Filename too long"**: move the folder to a shorter path.
- **The disc is refused**: only the European version, SCES-51920, is supported.
- Running the same command again continues where it stopped.

## The Windows package

`tools/package.py` makes a zip for players who have none of these tools. It holds a small program, a part of GCC, the engine
already compiled, and nothing from the game: the player's PC still translates and builds everything from the disc.

It needs CMake, Ninja, Git, Python and the [MSYS2](https://www.msys2.org) package `mingw-w64-ucrt-x86_64-gcc`. Use a fresh
copy of the repository, because it refuses a folder that holds a translated game:

```sh
python tools/package.py --gcc C:/msys64/ucrt64
```

[PACKAGE.md](PACKAGE.md) is the page players get, and `tools/recomplauncher.json` describes the package to other launchers.
