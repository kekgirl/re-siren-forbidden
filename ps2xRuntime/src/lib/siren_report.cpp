#include "siren_report.h"
#include "ps2_runtime.h"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <execinfo.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif

#ifndef SIREN_COMMIT
#define SIREN_COMMIT "unknown"
#endif

namespace
{
    std::filesystem::path g_dir;
    bool g_ownLog = false; // log.txt is ours: a player started the game, not a test
    const std::atomic<uint32_t> *g_pc = nullptr, *g_ra = nullptr;

    // The crashed thread fills these, then waits while a healthy thread writes the report.
    void *g_frames[62];
    int g_frameCount = 0;
    char g_reason[160];
    std::atomic<int> g_state{0}; // 0 nothing, 1 being filled, 2 to write, 3 written

    // A path such as C:/Users/name/... must not tell who the player is.
    std::string withoutHome(std::string text)
    {
        const char *home = std::getenv(
#ifdef _WIN32
            "USERPROFILE"
#else
            "HOME"
#endif
        );
        const std::string plain = home ? home : "";
        if (plain.size() < 4)
            return text;
        const auto same = [](char a, char b)
        {
            const auto fold = [](char c) { return c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c))); };
            return fold(a) == fold(b);
        };
        for (auto at = text.begin(); (at = std::search(at, text.end(), plain.begin(), plain.end(), same)) != text.end();)
            at = text.erase(at, at + plain.size()), at = text.insert(at, '~');
        return text;
    }

    std::string systemName()
    {
#ifdef _WIN32
        OSVERSIONINFOW v{sizeof(v)};
        if (auto get = reinterpret_cast<LONG(WINAPI *)(OSVERSIONINFOW *)>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))
            get(&v);
        return "Windows, build " + std::to_string(v.dwBuildNumber);
#else
        utsname u{};
        uname(&u);
        return std::string(u.sysname) + " " + u.release + " " + u.machine;
#endif
    }

    // Everybody builds their own program, so its addresses mean nothing to others: name the game's functions instead.
    std::string frameName(const void *frame, const std::map<uintptr_t, uint32_t> &functions)
    {
        const uintptr_t at = reinterpret_cast<uintptr_t>(frame);
        std::ostringstream o;
        auto next = functions.upper_bound(at);
        if (next != functions.begin() && next != functions.end() && at - std::prev(next)->first < 0x40000)
            o << "game function 0x" << std::hex << std::prev(next)->second << " +0x" << at - std::prev(next)->first;
        else
            o << "engine or system, " << std::hex << (functions.empty() ? at : at - functions.begin()->first);
        return o.str();
    }

    void write(const char *kind)
    {
        char when[32];
        const std::time_t now = std::time(nullptr);
        std::strftime(when, sizeof(when), "%Y%m%d-%H%M%S", std::localtime(&now));
        const std::filesystem::path path = g_dir / (std::string(kind) + "-" + when + ".txt");
        std::ofstream out(path, std::ios::binary);
        out << "Re-Siren Forbidden report\n\nWhat happened: " << withoutHome(g_reason) << "\nVersion: " SIREN_COMMIT << "\nSystem: " << systemName() << "\n";
        if (g_pc && g_ra)
            out << "Game position: pc 0x" << std::hex << g_pc->load() << ", ra 0x" << g_ra->load() << std::dec << "\n";
        if (g_frameCount)
        {
            std::map<uintptr_t, uint32_t> functions;
            for (uint32_t i = 0; i < g_ps2RecompiledFunctionTableSlotCount; ++i)
                if (g_ps2RecompiledFunctionTable[i])
                    functions.emplace(reinterpret_cast<uintptr_t>(g_ps2RecompiledFunctionTable[i]), g_ps2RecompiledFunctionTableBase + i * 4u);
            out << "\nCalls, latest first:\n";
            for (int i = 0; i < g_frameCount; ++i)
                out << "  " << frameName(g_frames[i], functions) << "\n";
        }
        out.flush(); // whatever happens next, this much is saved

        std::fflush(stdout);
        std::ifstream in(g_dir / "log.txt", std::ios::binary);
        std::stringstream all;
        if (g_ownLog && in)
            all << in.rdbuf();
        std::string log = withoutHome(all.str());
        if (log.size() > 60000)
            log = log.substr(0, 15000) + "\n[...]\n" + log.substr(log.size() - 45000);
        out << "\nLog:\n" << log;
        out.close();
        std::fprintf(stderr, "[report] saved %s\n", path.filename().string().c_str());
#ifdef _WIN32
        if (g_ownLog && std::strcmp(kind, "crash") == 0)
            MessageBoxW(nullptr, (L"The game has stopped. A report was saved next to the game:\n\n" + path.filename().wstring() +
                                  L"\n\nTo help fix it, attach this file to an issue on the project's GitHub page.").c_str(),
                        L"Re-Siren Forbidden", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
#endif
    }

    bool claim()
    {
        int none = 0;
        return g_state.compare_exchange_strong(none, 1);
    }

    [[noreturn]] void crashed()
    {
        g_state = 2;
        g_state.notify_all();
        while (g_state != 3)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        std::_Exit(3);
    }

    [[noreturn]] void waitForEnd() // another thread is already reporting
    {
        for (;;)
            std::this_thread::sleep_for(std::chrono::seconds(1));
    }

#ifdef _WIN32
    LONG WINAPI onException(EXCEPTION_POINTERS *info)
    {
        if (!claim())
            waitForEnd();
        const EXCEPTION_RECORD &r = *info->ExceptionRecord;
        std::snprintf(g_reason, sizeof(g_reason), "exception 0x%08lx%s, address 0x%llx", r.ExceptionCode,
                      r.ExceptionCode == 0xC0000005 ? " (bad memory access)" : r.ExceptionCode == 0xC00000FD ? " (stack full)" : "",
                      r.NumberParameters > 1 ? static_cast<unsigned long long>(r.ExceptionInformation[1]) : 0ull);
        g_frameCount = CaptureStackBackTrace(0, 62, g_frames, nullptr);
        crashed();
    }
#endif

    void onSignal(int number)
    {
        if (!claim())
            waitForEnd();
        std::snprintf(g_reason, sizeof(g_reason), "signal %d%s", number, number == SIGABRT ? " (the program gave up)" : number == SIGSEGV ? " (bad memory access)" : "");
#ifdef _WIN32
        g_frameCount = CaptureStackBackTrace(0, 62, g_frames, nullptr);
#else
        g_frameCount = backtrace(g_frames, 62);
#endif
        crashed();
    }
}

namespace siren
{
    void reportThread()
    {
#ifdef _WIN32
        ULONG room = 128 * 1024;
        SetThreadStackGuarantee(&room);
#else
        static thread_local std::vector<char> room(256 * 1024);
        stack_t s{};
        s.ss_sp = room.data();
        s.ss_size = room.size();
        sigaltstack(&s, nullptr);
#endif
    }

    void reportStart(const std::filesystem::path &dir)
    {
        g_dir = dir;
#ifdef _WIN32
        // Keep the output of a test that sends it to a file; otherwise it goes to log.txt.
        const auto kept = [](DWORD which) { const HANDLE h = GetStdHandle(which); return h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_CHAR && GetFileType(h) != FILE_TYPE_UNKNOWN; };
        if (!kept(STD_OUTPUT_HANDLE) && !kept(STD_ERROR_HANDLE))
        {
            const std::wstring log = (dir / "log.txt").wstring();
            FILE *f = nullptr;
            g_ownLog = !_wfopen_s(&f, log.c_str(), L"w") && f;
            if (f)
                std::fclose(f);
            g_ownLog = g_ownLog && _wfreopen(log.c_str(), L"a", stdout) && _wfreopen(log.c_str(), L"a", stderr);
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
        SetUnhandledExceptionFilter(onException);
        std::signal(SIGABRT, onSignal);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#else
        const std::string log = (dir / "log.txt").string();
        struct stat to{};
        const bool kept = fstat(STDOUT_FILENO, &to) == 0 && S_ISREG(to.st_mode); // a test sends it to a file
        if (FILE *f = kept ? nullptr : std::fopen(log.c_str(), "w"))
        {
            std::fclose(f);
            std::fprintf(stderr, "Messages go to log.txt, next to the game.\n");
            g_ownLog = std::freopen(log.c_str(), "a", stdout) && std::freopen(log.c_str(), "a", stderr);
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
        void *warm[1];
        backtrace(warm, 1); // loads what it needs now, not in the middle of a crash
        struct sigaction a{};
        a.sa_handler = onSignal;
        a.sa_flags = SA_ONSTACK;
        for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT})
            sigaction(s, &a, nullptr);
#endif
        reportThread();
        std::thread([]
                    {
                        for (int s; (s = g_state) != 2;)
                            g_state.wait(s);
                        write("crash");
                        g_state = 3; }).detach();
    }

    void reportWatch(const std::atomic<uint32_t> *pc, const std::atomic<uint32_t> *ra)
    {
        g_pc = pc;
        g_ra = ra;
    }

    void writeReport(const char *kind, const char *reason)
    {
        if (!claim())
            return;
        std::snprintf(g_reason, sizeof(g_reason), "%s", reason);
        g_frameCount = 0;
        write(kind);
        g_state = 0;
        g_state.notify_all();
    }

    void crashTest()
    {
        static const char *const how = std::getenv("PS2X_CRASH");
        if (!how)
            return;
        const std::string way = how;
        if (way == "read")
            *reinterpret_cast<volatile int *>(uintptr_t(16)) = 1;
        if (way == "abort")
            std::abort();
        if (way == "throw")
            throw std::runtime_error("crash test");
        if (way == "stack")
        {
            struct Deep { static int go(volatile int n) { volatile char fill[4096]; fill[n & 4095] = char(n); return n < 0 ? 0 : go(n + 1) + fill[n & 4095]; } };
            std::fprintf(stderr, "%d\n", Deep::go(0));
        }
    }
}
