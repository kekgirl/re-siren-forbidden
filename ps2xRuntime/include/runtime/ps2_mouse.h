#pragma once
#include <atomic>
#include <cstdint>

// Pad buttons held down through the mouse (PS2 bit positions, 1 = pressed). Set by the window, read with the pad.
inline std::atomic<uint16_t> g_ps2MouseButtons{0};
