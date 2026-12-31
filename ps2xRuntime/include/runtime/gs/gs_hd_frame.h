#pragma once

#include <cstdint>

// HD drawing: the GS thread draws with the graphics card, at `scale` times the PS2 resolution.
// gsHdPrepare runs on the window's thread and makes a second, hidden OpenGL context for the GS thread;
// false (or scale 0) keeps the CPU renderer.
bool gsHdPrepare(int scale, bool between = false); // between: 60 pictures a second from the game's 25

struct GSHdFrame
{
    unsigned texture = 0; // RGBA8, top row first; 0 when there is none
    int width = 0, height = 0;             // texture size
    int displayWidth = 0, displayHeight = 0; // PS2 picture size
    uint64_t serial = 0;
};
// Newest finished picture. It stays untouched until the next call, so call it once per host frame.
GSHdFrame gsHdAcquireFrame();

// Later backends draw with the processor (tests).
void gsHdDisable();
