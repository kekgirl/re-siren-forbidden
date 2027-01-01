<div align="center">
<img src="assets/icon.png" alt="Re-Siren Forbidden" width="160">
</div>

<h1 align="center">Re-Siren Forbidden</h1>

<p align="center"><b>Forbidden Siren</b> (PlayStation 2, Europe) as a native PC program: recompiled, not emulated</p>

<p align="center">Made possible by <a href="https://github.com/ran-j/PS2Recomp"><b>PS2Recomp</b></a> by <b>ran-j</b> and its contributors</p>

<p align="center">
<a href="https://github.com/kekgirl/re-siren-forbidden/actions/workflows/build.yml"><img alt="Build" src="https://github.com/kekgirl/re-siren-forbidden/actions/workflows/build.yml/badge.svg"></a>
<a href="LICENSE"><img alt="Licence: GPL-3.0" src="https://img.shields.io/badge/licence-GPL--3.0-c01020"></a>
<a href="https://github.com/ran-j/PS2Recomp"><img alt="Built on PS2Recomp" src="https://img.shields.io/badge/built%20on-PS2Recomp-e6a528"></a>
</p>

The console's machine code is translated to C++ ahead of time, and that C++ is compiled for your computer. Around it
are a launcher, a graphics-card renderer, sound, films, saves and controllers.

> [!IMPORTANT]
> **No game files are included.** You need your own copy of the European disc (SCES-51920), as an `.iso`. The tools
> read it and build the game on your computer. Do not share the result: it contains the game's code.

## Screenshots

| Launcher | Graphics | Controls |
|:---:|:---:|:---:|
| ![Launcher](docs/launcher.png) | ![Graphics](docs/launcher-graphics.png) | ![Controls](docs/launcher-controls.png) |

Only the launcher is shown here, because pictures of the game belong to its owners.

## Contents

[Getting it running](#getting-it-running) · [Where the game files come from](#where-the-game-files-come-from) ·
[Features](#features) · [Graphics settings](#graphics-settings) · [Compatibility](#compatibility) · [Controls](#controls) ·
[Settings and saves](#settings-and-saves) · [If something goes wrong](#if-something-goes-wrong) ·
[How it works](#how-it-works) · [Testing options](#testing-options) · [Credits](#credits-and-licence)

## Getting it running

### Windows, without installing anything

1. Download `re-siren-forbidden-windows-x64.zip` from the
   [latest release](https://github.com/kekgirl/re-siren-forbidden/releases/latest) and unzip all of it into a folder.
2. Start `re-siren-forbidden.exe` and drop your own `.iso` of the European disc (SCES-51920) onto the window.
3. Press Enter. The game is built from your disc, once. This took 6 minutes on the PC it was tested on, and needs 3 GB
   free. Then press Enter again to play.

The program is not signed, so Windows may ask before it starts. [More about this package](docs/PACKAGE.md).

### From the source: Windows and Linux

1. **Your own game.** An `.iso` image of the European disc, SCES-51920. The program on it, `SCES_519.20`, is
   1,774,256 bytes (MD5 `a372e93d227a2fdc38650e843d4d8763`), and `setup.py` checks it before translating anything.
2. **The tools for your system**: Python, Git, CMake and a C++ compiler. The exact steps are here for
   [Windows](docs/BUILDING.md#windows) and [Linux](docs/BUILDING.md#linux).
3. **Build it once**, from this folder. On Linux the command is `python3`:

   ```sh
   python setup.py "path/to/Forbidden Siren (Europe).iso"
   ```

   It works in four steps: read the disc, build the recompiler, translate the game, build the game. The last one is
   the long part, with nearly 3000 translated files. If it is interrupted, run the same command again.
4. **Play.** Start `re-siren-forbidden` in the new `play` folder. The launcher opens in a window, already knows your
   disc image, and the game starts in fullscreen.

If you move the `.iso` later, drop it onto the launcher window and it will remember the new place.

## Where the game files come from

Everything from the game comes from your own image, on your own computer:

- **The program** is translated to C++, then compiled. The translated files stay in this folder, and `.gitignore`
  keeps them out of Git.
- **The small files** of the disc are copied into `play`.
- **The large files**, with the levels, films, voices and music, are not copied. The game reads them from the `.iso`
  while you play, so keep it.

The Windows download holds the translator, a compiler and the engine, but nothing from the game: a finished build would
contain the game's code, so your PC makes it from your disc. Only the European version
works: the corrections are tied to the addresses of that exact program, so the Japanese and American versions
would each need their own.

## Features

- **Native code.** The main processor's functions are translated ahead of time and run as ordinary compiled code.
  The graphics program of the console's vector unit is translated too. No console BIOS is needed.
- **High resolution.** The scene is drawn by the graphics card at 1280x720, 1600x900, 1920x1080, 2560x1440,
  3840x2160 or the size of an ultra-wide screen, not enlarged afterwards.
- **Sharp text.** The game's writing is redrawn smoothly at the chosen resolution.
- **Widescreen and ultra-wide, with a switch.** The view follows the shape of your screen, 16:9, 21:9, up to 32:9: the
  wider the screen, the more of the scene you see. Menus, maps, texts and films keep the shape they were drawn for. 4:3
  keeps the original view with black sides.
- **60 pictures a second.** The game makes 25. The others are drawn in between, with everything part of the way from one
  place to the next, so the game, its animations and its sound keep their own speed. It can be turned off.
- **Launcher.** Graphics, disc and controls, before the game starts. It works with the mouse, the keyboard or a
  controller, and stays in a window. Every picture setting is on its [Graphics](#graphics-settings) page.
- **Fullscreen without a border.** F11 switches it while playing.
- **VSync, brightness, smoother edges and a speed display**, each with its own setting.
- **CRT look.** Optional scanlines and dark edges. F2 switches it while playing.
- **Controllers.** Any pad the system knows. PS3 and Switch Pro controllers are also read directly. If the buttons of
  a pad are wrong, the launcher asks for them one by one and remembers them.
- **The right buttons on screen.** The game's messages name the buttons of what you play with: Xbox, PlayStation or
  Switch controller, or the keys you chose on the keyboard. They change as soon as you pick up the other one, or stay
  the same if you prefer. The map's help and the game's own Option page are pictures, and keep the PlayStation names.
- **Any keys you like.** Every button and stick direction can be moved to another key in the launcher.
- **Films.** All 84 films of the disc were run to the end and their sound compared with the disc.
- **Saves.** The memory card is an ordinary folder, easy to copy.
- **Crash reports.** If the game stops, it leaves a text file to attach to an issue. Nothing is sent by itself.

## Graphics settings

| Setting | Choices | What it does |
|---|---|---|
| Display | Fullscreen, window | Fullscreen has no border |
| Resolution | 1280x720 to 3840x2160, ultra-wide up to 5120x1440 and the size of your screen | The size of the picture |
| Picture | Fit the screen (up to 32:9), wide 16:9, original 4:3 | Wide shows more of the scene |
| Frame rate | 60, original | 60 pictures a second in the scenes, or the 25 of the PS2. 60 asks more of the graphics card |
| VSync | On, off | On, the picture does not tear. Off, the game answers a little faster |
| Smooth edges | On, off | Draws twice as finely, then shrinks. Asks more of the graphics card |
| Brightness | 50 % to 200 % | 100 % is the original |
| CRT look | On, off | Scanlines and dark edges |
| Show speed | On, off | Pictures per second of the game (50 is normal) and of the screen |

## Compatibility

| System | Builds | Played |
|---|---|---|
| Windows 10 and 11, 64-bit | Yes | Every mission started and walked in, first three finished |
| Linux, x86-64 | Yes, and the launcher starts (Ubuntu 24.04) | **Not yet** |
| macOS | **Not supported yet**: never built on a Mac | No |

The build badge covers everything except the game's own code, which cannot be on GitHub.

The graphics card, from any maker, needs a driver with OpenGL 3.3. The game tries OpenGL 4.5, then 4.1, then 3.3, and
checks that each one really draws. If none does, the processor draws the game at the original resolution. A card that is
too slow for the chosen resolution gets fewer pixels while you play. Only an NVIDIA card has been tested for real, so
reports from AMD and Intel owners are welcome.

Every mission, film and in-game scene has been opened and looked at, but only the first three missions have been played
from start to finish, so surprises are still possible later on. Known problems are in [BUGS.md](BUGS.md).

## Controls

The keys to start with, as named on an English (QWERTY) keyboard. The launcher's Controls page shows their names on
yours, and changes any of them: choose a line, then press the new key.

| PlayStation | Key | PlayStation | Key |
|---|---|---|---|
| D-pad | Arrows | L1 / R1 | Q / E |
| Left stick | W A S D | L2 / R2 | 1 / 3 |
| Cross | X | L3 / R3 | Left / Right Ctrl |
| Circle | C | Start | Enter |
| Square | Z | Select (map) | Right Shift or Tab |
| Triangle | V | Right stick | I J K L |

Space, Esc, Left Shift, and 0 and 1 on the number pad also work as Cross, Circle, L2, Square and Triangle, as long as
you give them no other use.

| Key | While playing |
|---|---|
| F11 | Fullscreen or window |
| F2 | CRT look on or off |
| F12 | Writes a bug report, and saves a picture |

Start (Enter) skips any film or scene.

Controllers can be plugged in at any time. On Windows, a PS3 controller needs the free DsHidMini driver.

## Settings and saves

Everything is in the `play` folder, or in `data` with the Windows download:

| File | What it holds |
|---|---|
| `siren.cfg` | The launcher's settings and the path of the disc image |
| `mc0` | The memory card. Copy this folder to back up your saves |
| `log.txt` | The messages of the last session |
| `crash-....txt`, `report-....txt` | Bug reports. They stay on your computer until you send them |

`siren.cfg` is plain text. Delete it to go back to the default settings, then drop the `.iso` onto the launcher again.

## If something goes wrong

| What you see | What to do |
|---|---|
| "This is not the European Forbidden Siren" | The image is another version, or not a plain `.iso` |
| The Windows download stops while building | Send `data\build-log.txt`: [how to](BUGS.md#reporting-a-problem) |
| "CMake was not found" | Finish the [installation steps](docs/BUILDING.md) for your system |
| "Filename too long" on Windows | Move this folder to a short path, such as `C:\re-siren` |
| The compiler runs out of memory | Add `--jobs 2` to the command |
| "No disc image yet" in the launcher | Drop your `.iso` onto the launcher window |
| The game stops by itself | Send the newest `crash-....txt` of the `play` folder: [how to](BUGS.md#reporting-a-problem) |
| The game behaves oddly | Press F12 when you see it, then send `report-....txt`: [how to](BUGS.md#reporting-a-problem) |

## How it works

```text
your .iso ──► setup.py ──► ps2xRecomp ──► tools/generate.py ──► C++ compiler ──► play/re-siren-forbidden
              reads it     translates     corrects                               + ps2xRuntime, ps2xIOP
```

| Path | What it does |
|---|---|
| `setup.py` | Runs every step, from the image to the finished game |
| `ps2xRecomp` | Translates the console's machine code to C++ |
| `config` | The list of the game's functions, and the recompiler's settings |
| `tools/package.py` | Makes the Windows download |
| `tools/generate.py` | Runs the translation and applies the corrections this game needs |
| `tools/vu2cpp.py` | Translates the vector unit's graphics program |
| `tools/ci_stubs.py` | Empty stand-ins, so that GitHub can compile the rest without the game |
| `ps2xRuntime` | Launcher, graphics, sound, films, saves and controllers |
| `ps2xIOP` | The console's second processor, which handles sound and the disc |

## Testing options

These environment variables are for testing and reports. None is needed to play.

| Variable | Effect |
|---|---|
| `PS2X_CRASH=read` | Crashes on purpose while a film plays, to test the reports. Also `abort`, `throw` and `stack` |
| `PS2X_PERF_LOG=1` | Writes the speed of the game to the log |
| `PS2X_GL41=1` | Uses the OpenGL 4.1 path, as on macOS, on any system |
| `PS2X_GL33=1` | Uses the OpenGL 3.3 path, as on old cards |
| `PS2X_KEEP_SCALE=1` | Keeps the chosen resolution even if the graphics card is too slow |

## Credits and licence

Built on [PS2Recomp](https://github.com/ran-j/PS2Recomp) by ran-j and its contributors: see [CREDITS.md](CREDITS.md).
Released under the [GPL-3.0](LICENSE), like PS2Recomp.

Unofficial fan project, not linked to or approved by Sony Interactive Entertainment. Names belong to their owners.
