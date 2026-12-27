#pragma once
// Switch Pro over USB and PS3 pads behind a Sony-compatible driver: neither works as a normal Windows joystick.
// Report layouts follow SDL's hidapi drivers.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <utility>

namespace siren
{
    enum class HidKind { None, SwitchPro, Ps3 };

    // Bit n is raylib's GamepadButton n; axes are left x/y, right x/y with down positive.
    struct HidState
    {
        uint32_t buttons = 0;
        std::array<float, 4> axes{};
    };

    // Shared with the reader thread.
    inline std::atomic<HidKind> g_hidKind{HidKind::None};
    inline std::atomic<uint32_t> g_hidButtons{0};
    inline std::array<std::atomic<float>, 4> g_hidAxes{};
    inline std::atomic<bool> g_ps3NeedsDriver{false};

    void startHidPads(); // siren_hid.cpp; safe to call more than once

    namespace btn // raylib GamepadButton numbers
    {
        enum { Up = 1, Right, Down, Left, North, East, South, West, L1, L2, R1, R2, Select, Home, Start, L3, R3 };
    }

    using ButtonBit = std::pair<uint8_t, int>;
    inline uint32_t gather(uint8_t byte, std::initializer_list<ButtonBit> bits)
    {
        uint32_t out = 0;
        for (auto [mask, button] : bits)
            if (byte & mask)
                out |= 1u << button;
        return out;
    }

    // centre holds the stick rest positions, taken from the first report.
    inline bool parseSwitch(const uint8_t *d, size_t n, std::array<int, 4> &centre, HidState &s)
    {
        if (n < 12 || d[0] != 0x30)
            return false;
        s.buttons = gather(d[3], {{0x01, btn::West}, {0x02, btn::North}, {0x04, btn::South}, {0x08, btn::East}, {0x40, btn::R1}, {0x80, btn::R2}}) |
                    gather(d[4], {{0x01, btn::Select}, {0x02, btn::Start}, {0x04, btn::R3}, {0x08, btn::L3}, {0x10, btn::Home}}) |
                    gather(d[5], {{0x01, btn::Down}, {0x02, btn::Up}, {0x04, btn::Right}, {0x08, btn::Left}, {0x40, btn::L1}, {0x80, btn::L2}});
        const int raw[4] = {d[6] | (d[7] & 0x0F) << 8, d[7] >> 4 | d[8] << 4, d[9] | (d[10] & 0x0F) << 8, d[10] >> 4 | d[11] << 4};
        for (int i = 0; i < 4; ++i)
        {
            if (centre[i] == 0) // ignore a stick already held over when plugged in
                centre[i] = raw[i] > 1700 && raw[i] < 2400 ? raw[i] : 2048;
            const float v = std::clamp((raw[i] - centre[i]) / 1400.0f, -1.0f, 1.0f);
            s.axes[i] = i % 2 ? -v : v; // up is positive on the wire
        }
        return true;
    }

    // Feature report 0 from sixaxis.sys or a driver that imitates it.
    inline bool parsePs3(const uint8_t *d, size_t n, HidState &s)
    {
        if (n < 21 || d[0] != 0x01)
            return false;
        s.buttons = gather(d[3], {{0x01, btn::Select}, {0x02, btn::L3}, {0x04, btn::R3}, {0x08, btn::Start}, {0x10, btn::Up}, {0x20, btn::Right}, {0x40, btn::Down}, {0x80, btn::Left}}) |
                    gather(d[4], {{0x01, btn::L2}, {0x02, btn::R2}, {0x04, btn::L1}, {0x08, btn::R1}, {0x10, btn::North}, {0x20, btn::East}, {0x40, btn::South}, {0x80, btn::West}}) |
                    gather(d[5], {{0x01, btn::Home}});
        for (int i = 0; i < 4; ++i)
            s.axes[i] = std::clamp((d[7 + i] - 128) / 127.0f, -1.0f, 1.0f);
        return true;
    }

    // Wakes a Switch Pro on USB. send(report, length); waitAck(command) is true once 0x81 <command> arrives.
    inline bool wakeSwitch(const std::function<bool(const uint8_t *, size_t)> &send, const std::function<bool(uint8_t)> &waitAck)
    {
        auto command = [&](uint8_t id, bool ack) {
            for (int attempt = 0; attempt < 5; ++attempt)
            {
                const uint8_t p[2] = {0x80, id};
                if (send(p, 2) && (!ack || waitAck(id)))
                    return true;
            }
            return false;
        };
        if (!command(0x02, true)) // handshake
            return false;
        command(0x03, true); // faster link; some 8BitDo pads never answer this
        command(0x02, true);
        if (!command(0x04, false)) // stay on USB
            return false;
        const uint8_t fullReports[12] = {0x01, 0x00, 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40, 0x03, 0x30}; // neutral rumble, input mode 0x30
        return send(fullReports, sizeof(fullReports));
    }
}
