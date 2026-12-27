// SIREN_DIAG=1: list the calls that led to a stack overflow (offsets, to look up in the linker map).
#if defined(_WIN32)
// No <windows.h>: it clashes with raylib, so only what is needed is declared.
extern "C" {
struct _EXCEPTION_POINTERS;
__declspec(dllimport) void *__stdcall AddVectoredExceptionHandler(unsigned long, long(__stdcall *)(_EXCEPTION_POINTERS *));
__declspec(dllimport) void *__stdcall GetModuleHandleW(const wchar_t *);
}
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <thread>
namespace siren_overflow
{
inline std::atomic<const uint8_t *> g_context{nullptr};
inline std::atomic<bool> g_done{false};
inline long __stdcall onException(_EXCEPTION_POINTERS *info)
{
    void **p = reinterpret_cast<void **>(info); // { EXCEPTION_RECORD*, CONTEXT* }
    if (*static_cast<uint32_t *>(p[0]) == 0xC00000FDu && !g_context.load())
    {
        g_context.store(static_cast<const uint8_t *>(p[1]));
        while (!g_done.load()) {}
    }
    return 0; // continue search
}
inline void install()
{
    std::thread([]
    {
        while (!g_context.load()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const uint8_t *c = g_context.load();
        const uint64_t base = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
        const uint64_t rip = *reinterpret_cast<const uint64_t *>(c + 0xF8), rsp = *reinterpret_cast<const uint64_t *>(c + 0x98);
        std::fprintf(stderr, "[overflow] rip=+%llx rsp=%llx\n[overflow] stack:", (unsigned long long)(rip - base), (unsigned long long)rsp);
        // Every value on the lowest 256 KB that points into the program: return addresses, plus a few strays.
        int n = 0;
        for (uint64_t a = rsp & ~7ull; a < rsp + 0x40000 && n < 400; a += 8)
        {
            const uint64_t v = *reinterpret_cast<const uint64_t *>(a);
            if (v > base + 0x1000 && v < base + 0x10000000) { std::fprintf(stderr, " %llx", (unsigned long long)(v - base)); ++n; }
        }
        std::fprintf(stderr, "\n"); std::fflush(stderr);
        g_done.store(true);
    }).detach();
    AddVectoredExceptionHandler(1, onException);
}
}
#endif
