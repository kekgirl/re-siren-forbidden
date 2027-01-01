#pragma once
// Makes any controller Windows can see usable: built-in list, saved setups, then a standard guess.
#include "raylib.h"
#include "siren_hid.h"
#include "siren_keys.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

extern "C" // raylib links GLFW but does not expose unmapped joysticks
{
    int glfwJoystickPresent(int jid);
    int glfwJoystickIsGamepad(int jid);
    const char *glfwGetJoystickGUID(int jid);
    const char *glfwGetJoystickName(int jid);
    const float *glfwGetJoystickAxes(int jid, int *count);
    const unsigned char *glfwGetJoystickButtons(int jid, int *count);
    const unsigned char *glfwGetJoystickHats(int jid, int *count);
    int glfwUpdateGamepadMappings(const char *string);
}

namespace siren
{
    constexpr int kJoysticks = 16; // GLFW's limit
    inline std::atomic<int> g_activePad{-1}; // raylib gamepad last touched, -1 while the keyboard is in use

    constexpr int kHidPad = 4; // index after raylib's four: the pad read by siren_hid.cpp
    constexpr int kPads = 5;
    inline uint32_t g_hidNow = 0, g_hidBefore = 0; // main thread, for press edges

    // True for the broken Windows joystick twin of a pad that siren_hid.cpp handles.
    inline bool ignoredJoystick(int jid)
    {
        const char *guid = glfwJoystickPresent(jid) ? glfwGetJoystickGUID(jid) : nullptr;
        const std::string g = guid ? guid : "";
        const HidKind k = g_hidKind;
        return (k == HidKind::SwitchPro && g.compare(0, 24, "030000007e05000009200000") == 0) ||
               ((k == HidKind::Ps3 || g_ps3NeedsDriver) && g.compare(0, 24, "030000004c05000068020000") == 0);
    }
    inline bool padAvailable(int i) { return i == kHidPad ? g_hidKind != HidKind::None : IsGamepadAvailable(i) && !ignoredJoystick(i); }
    inline bool padDown(int i, int b) { return i == kHidPad ? (g_hidButtons >> b & 1u) != 0 : IsGamepadButtonDown(i, b); }
    inline bool padPressed(int i, int b) { return i == kHidPad ? ((g_hidNow & ~g_hidBefore) >> b & 1u) != 0 : IsGamepadButtonPressed(i, b); }
    inline float padAxis(int i, int a) { return i == kHidPad ? (a < 4 ? g_hidAxes[a].load() : 0.0f) : GetGamepadAxisMovement(i, a); }

    struct RawPad
    {
        std::vector<float> axes;
        std::vector<unsigned char> buttons, hats;
    };

    inline RawPad readRaw(int jid)
    {
        RawPad p;
        int n = 0;
        if (const float *a = glfwGetJoystickAxes(jid, &n))
            p.axes.assign(a, a + n);
        if (const unsigned char *b = glfwGetJoystickButtons(jid, &n))
            p.buttons.assign(b, b + n);
        if (const unsigned char *h = glfwGetJoystickHats(jid, &n))
            p.hats.assign(h, h + n);
        return p;
    }

    inline std::string mappingLine(const std::string &guid, std::string name, const std::string &binds)
    {
        for (char &c : name)
            if (c == ',' || c == '\n' || c == '\r')
                c = ' ';
        return guid + "," + (name.empty() ? "Controller" : name.substr(0, 100)) + "," + binds + "platform:Windows,";
    }

    // The order used by most DirectInput pads (PlayStation style, Logitech, generic USB).
    inline std::string standardBinds()
    {
        return "x:b0,a:b1,b:b2,y:b3,leftshoulder:b4,rightshoulder:b5,lefttrigger:b6,righttrigger:b7,back:b8,start:b9,"
               "leftstick:b10,rightstick:b11,leftx:a0,lefty:a1,rightx:a2,righty:a3,dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,";
    }

    struct SetupStep
    {
        const char *key, *prompt;
        char kind; // b button, t trigger, s stick
    };
    inline const std::vector<SetupStep> &setupSteps()
    {
        static const std::vector<SetupStep> steps = {
            {"dpup", "D-pad up", 'b'}, {"dpdown", "D-pad down", 'b'}, {"dpleft", "D-pad left", 'b'}, {"dpright", "D-pad right", 'b'},
            {"a", "Cross", 'b'}, {"b", "Circle", 'b'}, {"x", "Square", 'b'}, {"y", "Triangle", 'b'},
            {"leftshoulder", "L1", 'b'}, {"rightshoulder", "R1", 'b'}, {"lefttrigger", "L2", 't'}, {"righttrigger", "R2", 't'},
            {"leftstick", "L3 (press left stick)", 'b'}, {"rightstick", "R3 (press right stick)", 'b'}, {"back", "Select", 'b'}, {"start", "Start", 'b'},
            {"leftx", "Left stick right", 's'}, {"lefty", "Left stick down", 's'}, {"rightx", "Right stick right", 's'}, {"righty", "Right stick down", 's'}};
        return steps;
    }

    // Asks for one control at a time and builds an SDL-style mapping from what moved.
    struct Setup
    {
        int jid = -1;
        size_t step = 0;
        bool waitRelease = true;
        RawPad rest;
        std::string binds;

        bool finished() const { return step >= setupSteps().size(); }

        static std::string detect(const RawPad &rest, const RawPad &now, char kind)
        {
            // Hats first: GLFW repeats them as extra buttons.
            if (kind != 's')
            {
                for (size_t i = 0; i < now.hats.size(); ++i)
                    for (int bit : {1, 2, 4, 8})
                        if (now.hats[i] == bit && (i >= rest.hats.size() || rest.hats[i] == 0))
                            return "h" + std::to_string(i) + "." + std::to_string(bit);
                // Real buttons beat axes: many pads report a trigger as both.
                const size_t real = now.buttons.size() - std::min(now.buttons.size(), now.hats.size() * 4);
                for (size_t i = 0; i < real; ++i)
                    if (now.buttons[i] && !(i < rest.buttons.size() && rest.buttons[i]))
                        return "b" + std::to_string(i);
            }
            for (size_t i = 0; i < now.axes.size() && i < rest.axes.size(); ++i)
            {
                const float d = now.axes[i] - rest.axes[i];
                if (std::fabs(d) < 0.6f)
                    continue;
                const std::string a = "a" + std::to_string(i);
                const bool fullRange = std::fabs(rest.axes[i]) > 0.5f; // a trigger that rests at one end
                if (kind == 's')
                    return d > 0 ? a : a + "~";
                if (d > 0)
                    return fullRange ? a : "+" + a;
                return kind == 'b' ? "-" + a : fullRange ? a + "~" : "-" + a + "~";
            }
            return "";
        }

        void feed(const RawPad &now)
        {
            if (finished())
                return;
            const std::string any = detect(rest, now, 'b');
            if (waitRelease)
            {
                waitRelease = !any.empty();
                return;
            }
            const std::string bind = detect(rest, now, setupSteps()[step].kind);
            if (bind.empty())
                return;
            binds += std::string(setupSteps()[step].key) + ":" + bind + ",";
            ++step;
            waitRelease = true;
        }
    };

    inline std::string g_padFile; // saved setups, one SDL mapping per line

    // Replaces any earlier setup for the same controller.
    inline void savePadSetup(const std::string &line)
    {
        std::ifstream in(g_padFile);
        std::string kept, old;
        while (std::getline(in, old))
            if (!old.empty() && old.substr(0, 32) != line.substr(0, 32))
                kept += old + "\n";
        in.close();
        std::ofstream(g_padFile) << kept << line << "\n";
        glfwUpdateGamepadMappings(line.c_str());
    }

    // Also accepts the community gamecontrollerdb.txt if one is put next to the game.
    inline void loadPads(const std::string &dir)
    {
        startHidPads();
        g_padFile = dir + "/controllers.txt";
        for (const std::string &f : {dir + "/gamecontrollerdb.txt", g_padFile})
        {
            std::ifstream in(f);
            std::stringstream s;
            s << in.rdbuf();
            if (!s.str().empty())
                glfwUpdateGamepadMappings(s.str().c_str());
        }
    }

    inline std::atomic<int> g_capChoice{0}; // the launcher's "Buttons shown": 0 follows what is in use, else 1 + a CapStyle

    // By the maker's number in the joystick's id, then by its name. Most other PC pads carry Xbox letters.
    inline int capsOf(const std::string &guid, const std::string &name)
    {
        auto has = [&](const char *s) { return name.find(s) != std::string::npos; };
        if (guid.compare(8, 4, "4c05") == 0 || has("PS3") || has("PS4") || has("PS5") || has("DualS") || has("PLAYSTATION") || has("PlayStation"))
            return PlayStationCaps;
        if (guid.compare(8, 4, "7e05") == 0 || has("Switch") || has("Nintendo"))
            return SwitchCaps;
        return XboxCaps;
    }
    inline void updateCaps()
    {
        int style = g_capChoice - 1;
        if (const int i = g_activePad; style < 0 && i == kHidPad)
            style = g_hidKind == HidKind::Ps3 ? PlayStationCaps : SwitchCaps;
        else if (style < 0 && i >= 0)
        {
            const char *guid = glfwJoystickPresent(i) ? glfwGetJoystickGUID(i) : nullptr, *name = guid ? glfwGetJoystickName(i) : nullptr;
            style = capsOf(guid && std::string(guid).size() == 32 ? guid : std::string(32, '0'), name ? name : "");
        }
        g_capStyle = style < 0 ? int(KeyboardCaps) : style;
    }

    // Main thread, once per frame: maps newly plugged pads and tracks which device is in use.
    inline void updatePads()
    {
        updateCaps(); // as of the frame before
        g_hidBefore = g_hidNow;
        g_hidNow = g_hidButtons;
        for (int j = 0; j < kJoysticks; ++j)
            if (glfwJoystickPresent(j) && !glfwJoystickIsGamepad(j))
            {
                const char *guid = glfwGetJoystickGUID(j), *name = glfwGetJoystickName(j);
                if (guid && std::string(guid).size() == 32)
                    glfwUpdateGamepadMappings(mappingLine(guid, name ? name : "", standardBinds()).c_str());
            }
        for (int i = 0; i < kPads; ++i)
        {
            if (!padAvailable(i))
            {
                int gone = i;
                g_activePad.compare_exchange_strong(gone, -1);
                continue;
            }
            bool used = false;
            for (int b = GAMEPAD_BUTTON_LEFT_FACE_UP; b <= GAMEPAD_BUTTON_RIGHT_THUMB; ++b)
                used |= padDown(i, b);
            for (int a = GAMEPAD_AXIS_LEFT_X; a <= GAMEPAD_AXIS_RIGHT_Y; ++a)
                used |= std::fabs(padAxis(i, a)) > 0.5f;
            if (used)
            {
                g_activePad = i;
                return;
            }
        }
        for (int k = KEY_SPACE; k <= KEY_KB_MENU; ++k)
            if (IsKeyDown(k))
            {
                g_activePad = -1;
                return;
            }
    }
}
