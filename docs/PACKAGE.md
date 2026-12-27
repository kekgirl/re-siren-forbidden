# Re-Siren Forbidden for Windows

You need your own disc image (.iso) of **Forbidden Siren, European version (SCES-51920)**. No game files are included.

1. Unzip everything into a folder, for example `C:\Games`. Keep 3 GB free.
2. Start `re-siren-forbidden.exe`.
3. Drop your .iso onto the window and press Enter. The game is built from your disc. This happens once, and again after an
   update.
4. Press Enter again to play. From then on the program opens the game's launcher.

Your saves (`mc0`), settings (`siren.cfg`) and crash reports are in the `data` folder. If the building stops, the reason is
in `data\build-log.txt`: please add it to your report at https://github.com/kekgirl/re-siren-forbidden/issues

For other launchers: `--prepare --game=<image>` builds without a window, `--play` skips the launcher, and `--data=<folder>`
moves the data folder. `recomplauncher.json` describes all of it.

## Other people's work in this package

- The game is translated with [PS2Recomp](https://github.com/ran-j/PS2Recomp).
- `builder/ucrt64` is a part of GCC 16.2 and binutils from MSYS2 (GPL-3.0, with the runtime library exception), unchanged.
  Their sources: https://repo.msys2.org/mingw/sources/ (mingw-w64-gcc, mingw-w64-binutils, mingw-w64-crt-git,
  mingw-w64-headers-git, mingw-w64-winpthreads-git, mingw-w64-gmp, mingw-w64-mpfr, mingw-w64-mpc, mingw-w64-isl,
  mingw-w64-zlib, mingw-w64-zstd, mingw-w64-libiconv, mingw-w64-gettext).
- `builder/python` is a part of Python (PSF licence).
- FFmpeg (LGPL), raylib, Dear ImGui and rlImGui. The licences are in the `licenses` folder.
