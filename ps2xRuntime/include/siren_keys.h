#pragma once
// The keyboard: one key for each PS2 button and stick direction, all of them the player's to change.
#include "raylib.h"
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <mutex>
#include <string>

extern "C" const char *glfwGetKeyName(int key, int scancode); // the letter printed on that key in the computer's own layout

namespace siren
{
    enum Button { Up, Down, Left, Right, Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, R3, Select, Start,
                  LeftStickUp, LeftStickDown, LeftStickLeft, LeftStickRight, RightStickUp, RightStickDown, RightStickLeft, RightStickRight, Buttons };
    inline const char *const kButtonNames[Buttons] = {"D-pad up", "D-pad down", "D-pad left", "D-pad right", "Cross", "Circle", "Square", "Triangle",
        "L1", "R1", "L2", "R2", "L3", "R3", "Select", "Start", "Left stick up", "Left stick down", "Left stick left", "Left stick right",
        "Right stick up", "Right stick down", "Right stick left", "Right stick right"};

    using Keys = std::array<int, Buttons>;
    inline constexpr Keys kDefaultKeys = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_X, KEY_C, KEY_Z, KEY_V, KEY_Q, KEY_E, KEY_ONE, KEY_THREE,
        KEY_LEFT_CONTROL, KEY_RIGHT_CONTROL, KEY_TAB, KEY_ENTER, KEY_W, KEY_S, KEY_A, KEY_D, KEY_I, KEY_K, KEY_J, KEY_L};
    // Second keys, for as long as the player gives them no other use.
    inline constexpr Keys kSpareKeys = {0, 0, 0, 0, KEY_SPACE, KEY_ESCAPE, KEY_KP_0, KEY_KP_1, 0, 0, KEY_LEFT_SHIFT, 0, 0, 0, KEY_RIGHT_SHIFT};
    inline Keys g_keys = kDefaultKeys;

    inline bool keyAllowed(int k) { return k >= KEY_SPACE && k <= KEY_KB_MENU && k != KEY_F2 && k != KEY_F11 && k != KEY_F12; }
    inline int buttonOf(const Keys &keys, int k)
    {
        for (int b = 0; b < Buttons; ++b)
            if (keys[b] == k)
                return b;
        return -1;
    }
    // A key already in use changes places with the old one, so that no button is ever left without a key.
    inline void setKey(Keys &keys, int button, int k)
    {
        if (const int other = buttonOf(keys, k); other >= 0)
            keys[other] = keys[button];
        keys[button] = k;
    }
    inline bool buttonDown(int b)
    {
        // The left stick's keys also press the D-pad, as menus only listen to that one.
        return IsKeyDown(g_keys[b]) || (kSpareKeys[b] && buttonOf(g_keys, kSpareKeys[b]) < 0 && IsKeyDown(kSpareKeys[b])) ||
               (b <= Right && IsKeyDown(g_keys[LeftStickUp + b]));
    }
    inline float keyAxis(int less, int more) { return float(int(IsKeyDown(g_keys[more])) - int(IsKeyDown(g_keys[less]))); }

    inline std::string formatKeys(const Keys &keys)
    {
        std::string s;
        for (int k : keys)
            s += (s.empty() ? "" : ",") + std::to_string(k);
        return s;
    }
    // Anything malformed, forbidden or given twice keeps the defaults.
    inline Keys parseKeys(const char *s)
    {
        Keys keys{};
        for (int b = 0, n = 0; b < Buttons; ++b, s += n)
            if (std::sscanf(s, b ? ",%d%n" : "%d%n", &keys[b], &n) != 1 || !keyAllowed(keys[b]) || buttonOf(keys, keys[b]) != b)
                return kDefaultKeys;
        return keys;
    }

    // Pictures on the key caps, as letters of their own (see siren_caps.h).
    enum Icon : char { IconEnter = 1, IconSpace, IconShift, IconUp, IconDown, IconLeft, IconRight, IconMenu, IconView, IconPlus, IconMinus };

    struct KeyName
    {
        std::string full, cap; // as written in the launcher, and in three letters or a picture
    };
    inline KeyName keyName(int k) // main thread
    {
        struct Named { int key; const char *full, *cap; };
        static const char icons[][2] = {{0}, {IconEnter}, {IconSpace}, {IconShift}, {IconUp}, {IconDown}, {IconLeft}, {IconRight}};
        static const Named named[] = {
            {KEY_SPACE, "Space", icons[IconSpace]}, {KEY_ENTER, "Enter", icons[IconEnter]}, {KEY_KP_ENTER, "Num Enter", icons[IconEnter]},
            {KEY_LEFT_SHIFT, "Left Shift", icons[IconShift]}, {KEY_RIGHT_SHIFT, "Right Shift", icons[IconShift]},
            {KEY_UP, "Up", icons[IconUp]}, {KEY_DOWN, "Down", icons[IconDown]}, {KEY_LEFT, "Left", icons[IconLeft]}, {KEY_RIGHT, "Right", icons[IconRight]},
            {KEY_ESCAPE, "Esc", "ESC"}, {KEY_TAB, "Tab", "TAB"}, {KEY_BACKSPACE, "Backspace", "BSP"}, {KEY_INSERT, "Insert", "INS"}, {KEY_DELETE, "Delete", "DEL"},
            {KEY_PAGE_UP, "Page Up", "PGU"}, {KEY_PAGE_DOWN, "Page Down", "PGD"}, {KEY_HOME, "Home", "HOM"}, {KEY_END, "End", "END"},
            {KEY_CAPS_LOCK, "Caps Lock", "CAP"}, {KEY_SCROLL_LOCK, "Scroll Lock", "SCR"}, {KEY_NUM_LOCK, "Num Lock", "NUM"}, {KEY_PRINT_SCREEN, "Print Screen", "PRT"}, {KEY_PAUSE, "Pause", "PAU"},
            {KEY_LEFT_CONTROL, "Left Ctrl", "CTL"}, {KEY_RIGHT_CONTROL, "Right Ctrl", "CTL"}, {KEY_LEFT_ALT, "Left Alt", "ALT"}, {KEY_RIGHT_ALT, "Right Alt", "ALT"},
            {KEY_LEFT_SUPER, "Left Windows", "WIN"}, {KEY_RIGHT_SUPER, "Right Windows", "WIN"}, {KEY_KB_MENU, "Menu", "MNU"},
            {KEY_KP_DECIMAL, "Num .", "N."}, {KEY_KP_DIVIDE, "Num /", "N/"}, {KEY_KP_MULTIPLY, "Num *", "N*"}, {KEY_KP_SUBTRACT, "Num -", "N-"}, {KEY_KP_ADD, "Num +", "N+"}, {KEY_KP_EQUAL, "Num =", "N="}};
        for (const Named &n : named)
            if (n.key == k)
                return {n.full, n.cap};
        if (k >= KEY_F1 && k <= KEY_F1 + 24)
            return {"F" + std::to_string(k - KEY_F1 + 1), "F" + std::to_string(k - KEY_F1 + 1)};
        if (k >= KEY_KP_0 && k <= KEY_KP_9)
            return {"Num " + std::to_string(k - KEY_KP_0), "N" + std::to_string(k - KEY_KP_0)};
        if (k >= KEY_ZERO && k <= KEY_NINE) // a French keyboard says & for 1, but 1 is printed there too
            return {std::string(1, char(k)), std::string(1, char(k))};
        std::string s;
        if (const char *own = glfwGetKeyName(k, 0))
            s = own;
        if (s.empty())
            s = k > 32 && k < 127 ? std::string(1, char(k)) : "Key " + std::to_string(k);
        for (char &c : s)
            if (static_cast<unsigned char>(c) < 128)
                c = char(std::toupper(c));
        return {s, s.rfind("Key ", 0) == 0 || s.rfind("KEY ", 0) == 0 ? "?" : s};
    }

    // What the buttons are called on the controller or keyboard in use.
    enum CapStyle { XboxCaps, PlayStationCaps, SwitchCaps, KeyboardCaps };
    inline std::atomic<int> g_capStyle{KeyboardCaps};

    struct Cap
    {
        std::string wide, small; // wide: where there is room for a word
        bool round = false;
    };
    inline std::mutex g_capLock;
    inline std::array<Cap, LeftStickUp> g_keyCaps; // under g_capLock
    inline std::atomic<unsigned> g_capVersion{1};

    // Main thread, whenever the keys may have changed.
    inline void nameKeyCaps()
    {
        std::array<Cap, LeftStickUp> caps;
        for (int b = 0; b < LeftStickUp; ++b)
        {
            const KeyName n = keyName(g_keys[b]);
            const size_t space = n.full.find(' ');
            const bool side = n.full.rfind("Left ", 0) == 0 || n.full.rfind("Right ", 0) == 0;
            const std::string word = side ? n.full.substr(space + 1) : n.full;
            caps[b] = {word.size() <= 5 ? word : n.cap, n.cap, false};
        }
        std::lock_guard lock(g_capLock);
        g_keyCaps = caps;
        ++g_capVersion;
    }
}
