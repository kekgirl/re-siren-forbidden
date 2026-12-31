# Known problems

- Missions after the third have been opened and looked at, but not played from start to finish.
- Linux has not been played. macOS is not supported yet.
- Drawn with the processor (`PS2X_HD=0`), texts over a wide scene are stretched sideways.
- The last half second or so of a film's sound can be missing. The game itself does not send it.
- On macOS the program has no icon yet.
- The game's own "Screen Position" option does not move the picture.

# Reporting a problem

1. **Get the report file.** It is in the `play` folder (`data` with the Windows download).
   - **The game stopped by itself**: a file named `crash-<date>-<time>.txt` was written. Take the newest one.
   - **Something is wrong but the game still runs** (picture, sound, controls, or it is stuck): press **F12** when you
     see it. This writes `report-<date>-<time>.txt`, and a picture named `screenshot000.png`.
   - **No file at all**: take `log.txt` before starting the game again, because each start replaces it.
2. **[Open an issue](https://github.com/kekgirl/re-siren-forbidden/issues/new/choose)**, choose the right form and drag
   the file into it.
3. **Say where you were**: character, day and time, place, and what you were doing. Say whether it happens again.

**What a report contains**: what went wrong, the version, your system and graphics card, where the game's program was,
and the messages of that session. Your user folder is replaced by `~`. It is plain text, so you can read it first.
Nothing is ever sent by itself.

**Please do not attach** the disc image, `SCES_519.20` or `re-siren-forbidden`: they contain the game.
