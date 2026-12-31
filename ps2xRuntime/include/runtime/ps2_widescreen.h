#pragma once
#include <atomic>
#include <cstdint>

// Horizontal scale of the game's 3D projection: 0.75 squeezes a 16:9 view into the 4:3 picture that is then
// stretched over the whole screen, 1 leaves the original view. Set once, before the game starts: it only makes its
// view when the camera changes.
inline float g_ps2WideScale = 1.0f;
// Pieces of 3D sent to the vector unit. None at all: a menu, a map or a text alone, drawn for 4:3.
inline std::atomic<uint32_t> g_ps2Pieces3D{0};
// The picture shown has 3D in it: it is stretched to the wide shape, and texts over it are drawn narrower to match.
inline std::atomic<bool> g_ps2Scene{false};
// Host clock (ms) of the last movie frame; films were made for 4:3 and stay that way.
inline std::atomic<long long> g_ps2LastMovieFrame{-10000};
