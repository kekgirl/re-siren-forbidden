// The program in the Windows package (tools/package.py). It holds nothing of the game: it has builder/ make the
// game from the player's disc image the first time, and starts the result every time after that.
//
//   re-siren-forbidden.exe                                 the launcher
//   re-siren-forbidden.exe --play [--game=<image>]         straight to the game
//   re-siren-forbidden.exe --prepare --game=<image>        builds without a window, for other launchers
//
// Everything goes in --data=<folder>, else %RECOMPLAUNCHER_DATA%, else "data" next to this program.
#include "siren_graphics.h"
#include "siren_launcher.h"
#include <atomic>
#include <fstream>
#include <mutex>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER // raylib has functions with the same names
#include <windows.h>
#include <shellapi.h>

namespace fs = std::filesystem;

namespace
{
    std::string utf8(const fs::path &p)
    {
        const std::u8string s = p.u8string();
        return {s.begin(), s.end()};
    }

    fs::path fromUtf8(const std::string &s) { return fs::path(std::u8string(s.begin(), s.end())); }

    std::string firstLine(const fs::path &file)
    {
        std::ifstream in(file);
        std::string line;
        std::getline(in, line);
        return line.substr(0, line.find_last_not_of("\r\n ") + 1);
    }

    struct Child
    {
        PROCESS_INFORMATION info{};
        HANDLE job = nullptr; // closing it ends the compilers too

        bool start(std::wstring command, const fs::path &folder, HANDLE output, bool background)
        {
            STARTUPINFOW si{sizeof(si)};
            if (output)
            {
                si.dwFlags = STARTF_USESTDHANDLES;
                si.hStdOutput = si.hStdError = output;
            }
            if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, output != nullptr, CREATE_SUSPENDED | (background ? CREATE_NO_WINDOW : 0),
                                nullptr, folder.c_str(), &si, &info))
                return false;
            if (background)
            {
                job = CreateJobObjectW(nullptr, nullptr);
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
                limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
                AssignProcessToJobObject(job, info.hProcess);
            }
            ResumeThread(info.hThread);
            return true;
        }

        int wait()
        {
            WaitForSingleObject(info.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(info.hProcess, &code);
            return int(code);
        }
    };

    fs::path g_here, g_data;

    std::wstring prepareCommand(const fs::path &disc)
    {
        const fs::path builder = g_here / "builder";
        return L"\"" + (builder / "python" / "python.exe").wstring() + L"\" -u \"" + (builder / "tools" / "prepare.py").wstring() +
               L"\" \"--game=" + disc.wstring() + L"\" \"--data=" + g_data.wstring() + L"\"";
    }

    fs::path game() { return g_data / "build" / "re-siren-game.exe"; }

    bool built()
    {
        const std::string made = firstLine(g_data / "build" / "version.txt");
        return !made.empty() && made == firstLine(g_here / "builder" / "version.txt") && fs::exists(game());
    }

    int play(const fs::path &disc, bool direct)
    {
        std::wstring path(32768, L'\0');
        path.resize(GetEnvironmentVariableW(L"PATH", path.data(), DWORD(path.size())));
        SetEnvironmentVariableW(L"PATH", (g_here.wstring() + L";" + path).c_str()); // the video libraries
        SetEnvironmentVariableW(L"SIREN_PLAY", direct ? L"1" : nullptr);
        std::wstring command = L"\"" + game().wstring() + L"\" \"" + (g_data / "SCES_519.20").wstring() + L"\"";
        if (!disc.empty())
            command += L" \"" + disc.wstring() + L"\"";
        Child child;
        return child.start(command, g_data, nullptr, false) ? child.wait() : 1;
    }

    // Runs prepare.py behind the launcher and keeps what it prints.
    struct Builder
    {
        std::mutex lock;
        siren::BuildState state;
        std::string last;
        Child child;
        std::thread reader;

        void start(const std::string &disc)
        {
            if (reader.joinable())
                reader.join();
            HANDLE read = nullptr, write = nullptr;
            SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
            CreatePipe(&read, &write, &inherit, 0);
            SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
            child = Child{};
            const bool ok = child.start(prepareCommand(fromUtf8(disc)), g_here, write, true);
            CloseHandle(write);
            state = siren::BuildState{};
            state.running = ok;
            if (!ok)
            {
                state.error = "The builder folder is missing. Unzip everything again";
                CloseHandle(read);
                return;
            }
            reader = std::thread([this, read] {
                std::ofstream log(g_data / "build-log.txt", std::ios::binary);
                std::string line;
                char c[4096];
                DWORD n = 0;
                while (ReadFile(read, c, sizeof(c), &n, nullptr) && n)
                {
                    log.write(c, n);
                    log.flush();
                    for (DWORD i = 0; i < n; ++i)
                    {
                        if (c[i] != '\n')
                        {
                            if (c[i] != '\r')
                                line += c[i];
                            continue;
                        }
                        std::lock_guard<std::mutex> hold(lock);
                        float value = 0;
                        int used = 0;
                        if (std::sscanf(line.c_str(), "progress %f %n", &value, &used) == 1)
                            state.progress = value, state.text = line.substr(size_t(used));
                        else if (!line.empty())
                            last = line;
                        line.clear();
                    }
                }
                CloseHandle(read);
                const int code = child.wait();
                std::lock_guard<std::mutex> hold(lock);
                state.running = false;
                state.ready = code == 0 && built();
                if (!state.ready)
                    state.error = last.empty() ? "See build-log.txt in the data folder" : last;
            });
        }

        siren::BuildState poll()
        {
            std::lock_guard<std::mutex> hold(lock);
            return state;
        }

        void stop()
        {
            if (child.job)
                TerminateJobObject(child.job, 1);
            if (reader.joinable())
                reader.join();
        }
    };
}

int main()
{
    int count = 0;
    wchar_t **words = CommandLineToArgvW(GetCommandLineW(), &count);
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    g_here = fs::path(self).parent_path();
    fs::path disc;
    bool prepare = false, direct = false;
    if (const wchar_t *given = _wgetenv(L"RECOMPLAUNCHER_DATA"); given && *given)
        g_data = given;
    for (int i = 1; i < count; ++i)
    {
        const std::wstring word = words[i];
        if (word == L"--prepare")
            prepare = true;
        else if (word == L"--play")
            direct = true;
        else if (word.rfind(L"--game=", 0) == 0)
            disc = word.substr(7);
        else if (word.rfind(L"--data=", 0) == 0)
            g_data = word.substr(7);
        else if (word.rfind(L"--", 0) != 0)
            disc = word; // an image dropped on the program
    }
    g_data = fs::absolute(g_data.empty() ? g_here / "data" : g_data);
    if (!disc.empty())
        disc = fs::absolute(disc);
    std::error_code ignored;
    fs::create_directories(g_data, ignored);

    if (prepare)
    {
        Child child;
        HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output && output != INVALID_HANDLE_VALUE)
            SetHandleInformation(output, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        else
            output = nullptr;
        return child.start(prepareCommand(disc), g_here, output, true) ? child.wait() : 1;
    }
    if (built())
        return play(disc, direct);

    Builder builder;
    siren::g_build.start = [&](const std::string &image) { builder.start(image); };
    siren::g_build.poll = [&] { return builder.poll(); };
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    if (!siren::graphicsReady())
        return 1;
    InitWindow(1100, 620, "Re-Siren Forbidden");
    SetTargetFPS(60);
    const bool go = siren::runLauncher(utf8(g_data), utf8(disc));
    CloseWindow();
    if (!go)
        builder.stop();
    else if (builder.reader.joinable())
        builder.reader.join();
    return go ? play({}, true) : 0; // the player has just pressed Play
}
