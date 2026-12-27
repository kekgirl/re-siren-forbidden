#pragma once

#include <atomic>
#include <cstdint>

// The television standard the game selected through GsSetCrt. Everything that counts vertical blanks needs it:
// a PAL game run on 60 Hz blanks plays a fifth too fast, and its sound cannot keep up.
inline std::atomic<bool> g_ps2PalVideo{false};

struct Ps2FieldRate
{
    uint64_t numerator;
    uint64_t denominator;
};

inline Ps2FieldRate ps2FieldRate() { return g_ps2PalVideo.load(std::memory_order_relaxed) ? Ps2FieldRate{50u, 1u} : Ps2FieldRate{60000u, 1001u}; }
inline uint32_t ps2VBlankMicroseconds() { return g_ps2PalVideo.load(std::memory_order_relaxed) ? 20000u : 16667u; }
