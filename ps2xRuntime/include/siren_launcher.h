#pragma once
// Launcher: tabs, settings and disc picker drawn with raylib. Returns true to start the game.
#include "raylib.h"
#include "siren_pads.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace siren
{
    struct Settings
    {
        int width = 1920, height = 1080, fullscreen = 1, crt = 1, wide = 1;
        std::string disc; // UTF-8 path of the disc image
    };

    inline Settings g_settings; // the running game reads crt from here

    // Line 1: "WxH fullscreen=N crt=N wide=N", line 2: disc path. Anything malformed keeps the defaults.
    inline Settings parseSettings(const std::string &text)
    {
        Settings s, r;
        const size_t eol = text.find('\n');
        if (std::sscanf(text.c_str(), "%dx%d fullscreen=%d crt=%d wide=%d", &r.width, &r.height, &r.fullscreen, &r.crt, &r.wide) >= 3 &&
            r.width >= 640 && r.width <= 7680 && r.height >= 480 && r.height <= 4320)
        {
            s = r;
            s.fullscreen = r.fullscreen != 0;
            s.crt = r.crt != 0;
            s.wide = r.wide != 0;
        }
        if (eol != std::string::npos)
            s.disc = text.substr(eol + 1, text.find_first_of("\r\n", eol + 1) - eol - 1);
        return s;
    }

    inline std::string formatSettings(const Settings &s)
    {
        return std::to_string(s.width) + "x" + std::to_string(s.height) + " fullscreen=" + std::to_string(s.fullscreen) +
               " crt=" + std::to_string(s.crt) + " wide=" + std::to_string(s.wide) + "\n" + s.disc + "\n";
    }

    inline void applyWindow(const Settings &s)
    {
        if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE))
            ToggleBorderlessWindowed();
        const int m = GetCurrentMonitor();
        // Leaving fullscreen must give a window whose title bar is reachable, so it stays smaller than the screen.
        const float fit = std::min({1.0f, GetMonitorWidth(m) * 0.8f / s.width, GetMonitorHeight(m) * 0.8f / s.height});
        const int w = s.fullscreen ? int(s.width * fit) : s.width, h = s.fullscreen ? int(s.height * fit) : s.height;
        SetWindowSize(w, h);
        const Vector2 o = GetMonitorPosition(m);
        SetWindowPosition(int(o.x) + std::max(0, (GetMonitorWidth(m) - w) / 2),
                          int(o.y) + std::max(30, (GetMonitorHeight(m) - h) / 2));
        if (s.fullscreen)
            ToggleBorderlessWindowed();
    }

    // Scanlines and dark edges, shared by the launcher and the game picture.
    inline void drawCrt()
    {
        const int W = GetScreenWidth(), H = GetScreenHeight(), pitch = std::max(3, H / 270);
        for (int y = 0; y < H; y += pitch)
            DrawRectangle(0, y, W, std::max(1, pitch / 3), {0, 0, 0, 60});
        const Color dark{0, 0, 0, 130};
        DrawRectangleGradientH(0, 0, W / 6, H, dark, BLANK);
        DrawRectangleGradientH(W - W / 6, 0, W / 6 + 1, H, BLANK, dark);
        DrawRectangleGradientV(0, 0, W, H / 6, dark, BLANK);
        DrawRectangleGradientV(0, H - H / 6, W, H / 6 + 1, BLANK, dark);
    }

    // Full path of a font installed on this computer, or "".
    inline std::string findFont(const std::string &name)
    {
#if defined(_WIN32)
        const std::string path = "C:/Windows/Fonts/" + name;
        return FileExists(path.c_str()) ? path : "";
#else
        namespace fs = std::filesystem;
        static const std::vector<fs::path> files = [] {
            std::vector<fs::path> found;
            const char *home = std::getenv("HOME");
            for (const std::string &root : {std::string("/usr/share/fonts"), std::string("/usr/local/share/fonts"), std::string("/run/current-system/sw/share/X11/fonts"),
                                            std::string(home ? home : "") + "/.local/share/fonts", std::string("/System/Library/Fonts"), std::string("/Library/Fonts")})
            {
                std::error_code error;
                for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
                    found.push_back(it->path());
            }
            return found;
        }();
        for (const fs::path &file : files)
            if (file.filename() == name)
                return file.string();
        return "";
#endif
    }

    inline Font loadFont(std::initializer_list<const char *> names, int size)
    {
        std::string chars = "\xC2\xA9\xC2\xB7\xE3\x82\xB5\xE3\x82\xA4\xE3\x83\xAC\xE3\x83\xB3"; // (c), middle dot, サイレン
        for (int c = 32; c < 127; ++c)
            chars += char(c);
        for (int c = 0x80; c < 0xC0; ++c) // accented Latin, for file names
            (chars += '\xC3') += char(c);
        int count = 0;
        int *cps = LoadCodepoints(chars.c_str(), &count);
        Font font = GetFontDefault();
        for (const char *n : names)
        {
            const std::string path = findFont(n);
            int bytes = 0;
            unsigned char *data = !path.empty() ? LoadFileData(path.c_str(), &bytes) : nullptr;
            if (!data)
                continue;
            if (bytes > 16 && std::memcmp(data, "ttcf", 4) == 0) // raylib only reads plain TTF: move font 0's table directory to the front
            {
                const size_t off = size_t(data[12]) << 24 | data[13] << 16 | data[14] << 8 | data[15];
                const size_t len = off + 6 <= size_t(bytes) ? 12 + 16 * (data[off + 4] << 8 | data[off + 5]) : 0;
                if (len && off + len <= size_t(bytes))
                    std::memmove(data, data + off, len);
            }
            font = LoadFontFromMemory(".ttf", data, bytes, size, cps, count);
            UnloadFileData(data);
            SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
            break;
        }
        UnloadCodepoints(cps);
        return font;
    }

    // A tuner: the needle slides between stations, with static in between. The window stays small here;
    // resolution and fullscreen are applied when the game starts.
    // onFrame(frame) runs before input is read; returning false closes the launcher. Used by the test.
    inline bool runLauncher(const std::string &dir, const std::string &discArg = "", std::function<bool(int)> onFrame = {})
    {
        const std::string cfg = dir + "/siren.cfg";
        Settings &set = g_settings;
        if (char *saved = FileExists(cfg.c_str()) ? LoadFileText(cfg.c_str()) : nullptr)
        {
            set = parseSettings(saved);
            UnloadFileText(saved);
        }
        if (!discArg.empty())
            set.disc = discArg;

        const int mon = GetCurrentMonitor();
        std::vector<std::pair<int, int>> modes;
        for (auto m : {std::pair{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}})
            if (m.first <= GetMonitorWidth(mon) && m.second <= GetMonitorHeight(mon))
                modes.push_back(m);
        if (modes.empty())
            modes.push_back({1280, 720});
        int mode = int(modes.size()) - 1;
        for (int i = 0; i < int(modes.size()); ++i)
            if (modes[i] == std::pair{set.width, set.height})
                mode = i;
        std::tie(set.width, set.height) = modes[mode];
        Settings small;
        small.fullscreen = 0; // the launcher always stays a window; only the game goes fullscreen
        small.width = 1100;
        small.height = 620;
        applyWindow(small);

        loadPads(dir);
        Setup setup;
        bool setupOn = false, stickCentred = true;

        Font serif = loadFont({"pala.ttf", "georgia.ttf", "Georgia.ttf", "LiberationSerif-Regular.ttf", "DejaVuSerif.ttf", "NotoSerif-Regular.ttf"}, 180);
        Font ui = loadFont({"seguibli.ttf", "arialbi.ttf", "Arial Bold Italic.ttf", "LiberationSans-BoldItalic.ttf", "DejaVuSans-BoldOblique.ttf", "NotoSans-BoldItalic.ttf"}, 56); // heavy slanted menu type
        Font plain = loadFont({"arial.ttf", "Arial.ttf", "LiberationSans-Regular.ttf", "DejaVuSans.ttf", "NotoSans-Regular.ttf"}, 40);
        Font kana = loadFont({"YuGothB.ttc", "msgothic.ttc", "Arial Unicode.ttf", "NotoSansCJK-Bold.ttc", "NotoSansCJKjp-Bold.otf", "NotoSansCJK-Regular.ttc", "DroidSansFallbackFull.ttf"}, 72);
        Image img = GenImagePerlinNoise(512, 512, 0, 0, 4.0f);
        ImageColorContrast(&img, 40);
        Texture2D smoke = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(smoke, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(smoke, TEXTURE_WRAP_MIRROR_REPEAT);
        img = GenImageWhiteNoise(256, 256, 0.5f);
        Texture2D grain = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureWrap(grain, TEXTURE_WRAP_REPEAT);
        const std::string shotPath = dir + "/last_frame.png";
        Texture2D shot{};
        if (FileExists(shotPath.c_str()))
        {
            shot = LoadTexture(shotPath.c_str());
            SetTextureFilter(shot, TEXTURE_FILTER_BILINEAR);
        }
        RenderTexture2D sky{};

        const Color white{240, 240, 238, 255}, grey{176, 176, 176, 255}, gold{214, 160, 24, 255}, red{170, 12, 26, 255};
        enum Station { Play, Resolution, Shape, Fullscreen, Crt, Disc, Controls, Quit, Count };
        const char *names[] = {"Play", "Resolution", "Picture", "Fullscreen", "CRT look", "Disc", "Controls", "Quit"};
        auto stationX = [](float s) { return 130 + s * 120; };
        int at = Play, frame = 0;
        float needle = Play;
        bool start = false, done = false;

        while (!done && !WindowShouldClose())
        {
            if (onFrame && !onFrame(frame++))
                break;
            if (IsFileDropped())
            {
                FilePathList files = LoadDroppedFiles();
                if (files.count && IsFileExtension(files.paths[0], ".iso;.bin"))
                    set.disc = files.paths[0], at = Disc;
                UnloadDroppedFiles(files);
            }
            const bool discOk = !set.disc.empty() && FileExists(set.disc.c_str());

            updatePads();

            // Everything below is laid out in 1100x620 units.
            const float W = float(GetScreenWidth()), H = float(GetScreenHeight());
            const float u = std::min(W / 1100, H / 620), ox = (W - 1100 * u) / 2, oy = (H - 620 * u) / 2;
            const float t = float(GetTime()), horizon = 318;
            auto X = [&](float x) { return ox + x * u; };
            auto Y = [&](float y) { return oy + y * u; };
            auto text = [&](Font &f, const std::string &s, float x, float y, float size, Color c, float align = 0.5f, float spacing = 0) {
                const float w = MeasureTextEx(f, s.c_str(), size * u, spacing * u).x;
                DrawTextEx(f, s.c_str(), {X(x) - w * align, Y(y)}, size * u, spacing * u, c);
            };
            // Centred letters with the title screen's golden halo.
            auto glow = [&](const std::string &str, float x, float y, float size) {
                const float a = 27 + 5 * std::sin(t * 2.3f) * std::sin(t * 7.1f);
                BeginBlendMode(BLEND_ADDITIVE);
                for (int ring = 1; ring <= 4; ++ring)
                    for (int i = 0; i < 12; ++i)
                        text(serif, str, x + std::cos(i * PI / 6) * ring * 1.5f, y + std::sin(i * PI / 6) * ring * 1.5f, size, {230, 160, 20, (unsigned char)(a / ring)});
                EndBlendMode();
                text(serif, str, x, y, size, {255, 251, 236, 255});
            };
            auto rule = [&](float y, float x0, float x1) { // red line fading at both ends
                const int h = std::max(1, int(2 * u)), half = int((x1 - x0) * u / 2);
                DrawRectangleGradientH(int(X(x0)), int(Y(y)), half, h, {60, 0, 8, 0}, red);
                DrawRectangleGradientH(int(X(x0)) + half, int(Y(y)), half, h, red, {60, 0, 8, 0});
            };
            auto over = [&](float x, float y, float w, float h) {
                return CheckCollisionPointRec(GetMousePosition(), {X(x), Y(y), w * u, h * u});
            };

            // ---- input
            const bool wasSetup = setupOn;
            auto pad = [&](int b) {
                bool any = false;
                for (int i = 0; i < kPads && !wasSetup; ++i)
                    any |= padAvailable(i) && padPressed(i, b);
                return any;
            };
            const float stick = g_activePad >= 0 && !setupOn ? padAxis(g_activePad, GAMEPAD_AXIS_LEFT_X) : 0;
            const int flick = stickCentred && std::fabs(stick) > 0.6f ? (stick > 0 ? 1 : -1) : 0;
            stickCentred = std::fabs(stick) < 0.3f;
            const int turn = int(IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_TAB) || pad(GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) -
                             int(IsKeyPressed(KEY_LEFT) || pad(GAMEPAD_BUTTON_LEFT_FACE_LEFT));
            int change = int(IsKeyPressed(KEY_UP) || pad(GAMEPAD_BUTTON_LEFT_FACE_UP)) - int(IsKeyPressed(KEY_DOWN) || pad(GAMEPAD_BUTTON_LEFT_FACE_DOWN));
            bool act = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || pad(GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
            at = std::clamp(at + turn + flick, 0, Count - 1);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                for (int i = 0; i < Count; ++i)
                    if (over(stationX(float(i)) - 58, 508, 116, 84))
                    {
                        act = at == i || i == Play || i == Quit; // on a setting the first click shows it, the next ones change it
                        at = i;
                    }
                if (over(300, 385, 500, 75))
                {
                    act = true;
                    if (at == Resolution && GetMousePosition().x < X(550))
                        change = -1;
                }
            }
            if (at == Resolution && (act || change))
            {
                mode = (mode + (change ? change : 1) + int(modes.size())) % int(modes.size());
                std::tie(set.width, set.height) = modes[mode];
            }
            else if (at == Fullscreen && (act || change))
                set.fullscreen = !set.fullscreen;
            else if (at == Crt && (act || change))
                set.crt = !set.crt;
            else if (at == Shape && (act || change))
                set.wide = !set.wide;
            else if (at == Controls && act && !setupOn)
            {
                setup = Setup{};
                setupOn = true;
                act = false;
            }
            else if (act && (at == Play || at == Quit))
                start = at == Play, done = true;

            // ---- controller setup
            if (setupOn)
            {
                if (at != Controls || IsKeyPressed(KEY_BACKSPACE) || (setup.jid >= 0 && !glfwJoystickPresent(setup.jid)))
                    setupOn = false;
                else if (setup.jid < 0) // whichever pad is pressed first is the one to set up
                {
                    for (int j = 0; j < kJoysticks && setup.jid < 0; ++j)
                        if (glfwJoystickPresent(j) && !ignoredJoystick(j))
                        {
                            const RawPad raw = readRaw(j);
                            if (std::any_of(raw.buttons.begin(), raw.buttons.end(), [](unsigned char b) { return b != 0; }))
                            {
                                setup.jid = j;
                                setup.rest = raw;
                                std::fill(setup.rest.buttons.begin(), setup.rest.buttons.end(), (unsigned char)0);
                                std::fill(setup.rest.hats.begin(), setup.rest.hats.end(), (unsigned char)0);
                            }
                        }
                }
                else
                {
                    if (act)
                        ++setup.step, setup.waitRelease = true; // skip a control this pad does not have
                    setup.feed(readRaw(setup.jid));
                    if (setup.finished())
                    {
                        const char *guid = glfwGetJoystickGUID(setup.jid), *name = glfwGetJoystickName(setup.jid);
                        if (guid && !setup.binds.empty())
                            savePadSetup(mappingLine(guid, name ? name : "", setup.binds));
                        setupOn = false;
                    }
                }
            }

            needle += (at - needle) * std::min(1.0f, GetFrameTime() * 9);
            const float detune = std::min(1.0f, 2 * std::fabs(needle - std::round(needle)) + 0.5f * std::min(1.0f, std::fabs(at - needle)));

            // ---- the sky goes to a texture so the sea can mirror it
            if (sky.texture.width != int(W) || sky.texture.height != int(H))
            {
                if (sky.id)
                    UnloadRenderTexture(sky);
                sky = LoadRenderTexture(int(W), int(H));
                SetTextureWrap(sky.texture, TEXTURE_WRAP_CLAMP);
            }
            BeginTextureMode(sky);
            ClearBackground({3, 3, 3, 255});
            if (shot.id) // last seen picture, faint, as if through someone else's eyes
                DrawTexturePro(shot, {0, shot.height * 0.15f, float(shot.width), shot.height * 0.7f}, {0, 0, W, Y(horizon)}, {0, 0}, 0, {105, 105, 105, 255});
            BeginBlendMode(BLEND_ADDITIVE);
            DrawTexturePro(smoke, {t * 5, t * 2, 512, 200}, {0, 0, W, Y(horizon)}, {0, 0}, 0, {33, 33, 34, 255});
            DrawTexturePro(smoke, {200 - t * 4, t * 3, 380, 150}, {0, 0, W, Y(horizon)}, {0, 0}, 0, {27, 27, 28, 255});
            EndBlendMode();
            if (at == Controls)
            {
                const char *keys[][2] = {{"D-pad", "Arrow keys"}, {"Left stick", "W A S D"}, {"Cross", "X"}, {"Circle", "C"},
                                         {"Square", "Z"}, {"Triangle", "V"}, {"Start", "Enter"}, {"Select", "Right Shift"},
                                         {"L1 / R1", "Q / E"}, {"L2 / R2", "1 / 3"}, {"L3 / R3", "Left / Right Ctrl"}, {"Fullscreen", "F11"}, {"CRT look", "F2"}};
                for (int i = 0; i < 13; ++i)
                {
                    const float x = i < 7 ? 190.0f : 590.0f, y = 50 + (i % 7) * 33.0f;
                    text(ui, keys[i][0], x, y, 21, grey, 0);
                    text(ui, keys[i][1], x + 320, y, 21, gold, 1);
                }
            }
            else
            {
                rule(86, 130, 970);
                const std::string word = "RE-SIREN", below = "FORBIDDEN"; // Re-Siren Forbidden
                for (int i = 0; i < 9; ++i)
                    glow(below.substr(i, 1), 550 + (i - 4) * 88.0f, 250, 50);
                const char *ks[] = {"\xE3\x82\xB5", "\xE3\x82\xA4", "\xE3\x83\xAC", "\xE3\x83\xB3"};
                for (int i = 0; i < 4 && kana.texture.id != GetFontDefault().texture.id; ++i) // no Japanese font: no katakana
                    text(kana, ks[i], 550 + i * 103.0f, 152, 30, {28, 105, 210, (unsigned char)(165 + 60 * std::sin(t + i))});
                // Letters drift apart slightly while the needle is between stations.
                for (int i = 0; i < 8; ++i)
                {
                    const float x = 550 + (i - 3.5f) * 103.0f, d = detune * 7;
                    const std::string c = word.substr(i, 1);
                    if (d > 0.3f)
                    {
                        text(serif, c, x - d, 98, 140, {190, 24, 34, 150});
                        text(serif, c, x + d, 98, 140, {28, 105, 210, 130});
                    }
                    i == 5 ? glow(c, x, 98, 140) : text(serif, c, x, 98, 140, white);
                }
            }
            EndTextureMode();

            // ---- drawing
            BeginDrawing();
            ClearBackground(BLACK);
            const float hy = Y(horizon);
            DrawTexturePro(sky.texture, {0, H - hy, W, -hy}, {0, 0, W, hy}, {0, 0}, 0, WHITE);
            for (float d = 0; d < H - hy; d += 2) // black water: mirrored rows that sway more the closer they are
            {
                const float k = d / (H - hy), srcY = std::max(0.0f, hy - 2 - d * 1.05f);
                const float sway = (std::sin(d * 0.16f / u - t * 1.6f) * 5 + std::sin(d * 0.05f / u + t * 0.9f) * 7) * k * 2.2f * u;
                DrawTexturePro(sky.texture, {sway, H - srcY - 2, W, -2}, {0, hy + d, W, 2}, {0, 0}, 0,
                               ColorBrightness({115, 115, 118, 255}, -k * 0.75f));
            }
            DrawRectangleGradientV(0, int(hy), int(W), int(H - hy) + 1, {0, 0, 0, 40}, {0, 0, 0, 225});
            BeginScissorMode(0, int(hy), int(W), int(H - hy));
            for (int i = 0; i < 6; ++i) // the siren's call, spreading over the water
            {
                const float r = std::fmod(t * 46 + i * 120, 720.0f);
                DrawEllipseLines(int(X(550)), int(Y(horizon + 6)), r * u, r * 0.22f * u, Fade(i % 2 ? grey : gold, 0.30f * (1 - r / 720)));
            }
            EndScissorMode();
            rule(horizon, 60, 1040);

            // The tuned station
            std::string value, hint;
            switch (at)
            {
            case Play:
                value = "Begin";
                hint = discOk ? "Press Enter or click" : "No disc image yet. Drop your .iso onto this window";
                break;
            case Resolution:
                value = std::to_string(set.width) + " x " + std::to_string(set.height);
                hint = "The game is drawn at this size or finer, by the graphics card";
                break;
            case Fullscreen:
                value = set.fullscreen ? "On" : "Off";
                hint = "Applies when the game starts. F11 switches it while playing";
                break;
            case Shape:
                value = set.wide ? "Wide 16:9" : "Original 4:3";
                hint = set.wide ? "Fills the screen and shows more of the scene. Films stay 4:3" : "As on the PS2, with black sides on a wide screen";
                break;
            case Crt:
                value = set.crt ? "On" : "Off";
                hint = "Scanlines and dark edges, here and in the game. F2 switches it while playing";
                break;
            case Disc:
                value = discOk ? GetFileName(set.disc.c_str()) : "None";
                hint = discOk ? "Drop another .iso here to change it" : "Drop your .iso onto this window";
                break;
            case Controls:
            {
                const HidKind direct = g_hidKind;
                int pads = direct != HidKind::None;
                std::string padName = direct == HidKind::Ps3 ? "PS3 controller" : "Switch Pro Controller";
                for (int j = 0; j < kJoysticks; ++j)
                    if (glfwJoystickPresent(j) && !ignoredJoystick(j) && ++pads == 1 && glfwGetJoystickName(j))
                        padName = glfwGetJoystickName(j);
                if (setupOn)
                {
                    value = setup.jid < 0 ? "Press any button" : setupSteps()[setup.step].prompt;
                    hint = setup.jid < 0 ? "on the controller you want to set up. Backspace cancels"
                                         : TextFormat("%d of %d. Enter skips, Backspace cancels", int(setup.step) + 1, int(setupSteps().size()));
                }
                else
                {
                    value = pads ? padName : "Keyboard";
                    hint = pads == 1 && direct != HidKind::None ? "Ready"
                           : pads ? "Ready. Buttons wrong? Press Enter to set them up" : "Plug in a controller at any time";
                    if (!pads && g_ps3NeedsDriver)
                    {
                        value = "PS3 controller";
                        hint = "Windows needs the free DsHidMini driver before this pad can work";
                    }
                }
            }
                break;
            default:
                value = "Quit";
                hint = "Press Enter or click";
            }
            const unsigned char clear = (unsigned char)(255 * (1 - detune * 0.8f));
            float size = 46;
            while (size > 18 && MeasureTextEx(ui, value.c_str(), size * u, 0).x > 800 * u)
                size -= 2;
            text(ui, value, 550, 412 - size / 2, size, {gold.r, gold.g, gold.b, clear});
            text(plain, hint, 550, 444, 17, {200, 200, 200, clear});
            if (at == Resolution)
            {
                DrawPoly({X(400), Y(413)}, 3, 9 * u, 180, white);
                DrawPoly({X(700), Y(413)}, 3, 9 * u, 0, white);
            }

            // Dial
            DrawRectangleGradientV(0, int(Y(492)), int(W), int(H - Y(492)) + 1, {0, 0, 0, 0}, {0, 0, 0, 230});
            for (int i = -10; i <= 80; ++i)
            {
                const bool station = i >= 0 && i <= 70 && i % 10 == 0;
                const float x = stationX(i / 10.0f), len = station ? 20.0f : i % 5 == 0 ? 13.0f : 8.0f;
                const float near = std::max(0.0f, 1 - std::fabs(needle - i / 10.0f));
                DrawRectangleRec({X(x), Y(566 - len), std::max(1.0f, u), len * u}, Fade(grey, 0.25f + 0.6f * near));
            }
            for (int i = 0; i < Count; ++i)
                text(ui, names[i], stationX(float(i)), 516, 20, at == i ? gold : over(stationX(float(i)) - 58, 508, 116, 84) ? white : grey);
            for (int i = 0; i <= Count; ++i) // the slashes between menu items
                DrawLineEx({X(stationX(i - 0.5f) + 5), Y(515)}, {X(stationX(i - 0.5f) - 3), Y(541)}, 2 * u, grey);
            const float nx = X(stationX(needle));
            BeginBlendMode(BLEND_ADDITIVE);
            DrawRectangleGradientH(int(nx - 26 * u), int(Y(541)), int(26 * u), int(36 * u), BLANK, {130, 88, 8, 150});
            DrawRectangleGradientH(int(nx), int(Y(541)), int(26 * u), int(36 * u), {130, 88, 8, 150}, BLANK);
            EndBlendMode();
            DrawRectangleRec({nx - u, Y(540), 2.5f * u, 40 * u}, {255, 205, 80, 255});

            // Static: a trace always, a burst while tuning
            DrawTexturePro(grain, {float(GetRandomValue(0, 255)), float(GetRandomValue(0, 255)), W / 2, H / 2}, {0, 0, W, H}, {0, 0}, 0,
                           {255, 255, 255, (unsigned char)(7 + 48 * detune)});
            if (set.crt)
                drawCrt();
            EndDrawing();
        }

        SaveFileText(cfg.c_str(), const_cast<char *>(formatSettings(set).c_str()));
        for (Texture2D x : {smoke, grain, shot})
            UnloadTexture(x);
        UnloadRenderTexture(sky);
        UnloadFont(serif);
        UnloadFont(ui);
        UnloadFont(plain);
        UnloadFont(kana);
        if (start)
            applyWindow(set);
        return start;
    }
}
