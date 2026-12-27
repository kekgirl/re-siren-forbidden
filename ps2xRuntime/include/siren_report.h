#pragma once
// Reports for bug hunting: log.txt for every run, and crash-*.txt when the game stops by itself (or F12 is pressed).
#include <atomic>
#include <cstdint>
#include <filesystem>

namespace siren
{
    void reportStart(const std::filesystem::path &dir);                                       // first thing in main
    void reportThread();                                                                      // in threads that may run out of stack
    void reportWatch(const std::atomic<uint32_t> *pc, const std::atomic<uint32_t> *ra);       // where the game is
    void writeReport(const char *kind, const char *reason);                                   // kind: file name prefix
    void crashTest();                                                                         // PS2X_CRASH=read|abort|throw|stack
}
