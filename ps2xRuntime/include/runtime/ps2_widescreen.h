#pragma once
#include <atomic>

// Horizontal scale of the game's 3D projection: 0.75 squeezes a 16:9 view into the 4:3 picture that is then
// stretched over the whole screen, 1 leaves the original view.
inline float g_ps2WideScale = 1.0f;
// Host clock (ms) of the last movie frame; films were made for 4:3 and stay that way.
inline std::atomic<long long> g_ps2LastMovieFrame{-10000};
