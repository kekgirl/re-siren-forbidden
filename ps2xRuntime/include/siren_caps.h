#pragma once
// Small pictures of the buttons of the controller or keyboard in use, for the game's texts.
#include "siren_launcher.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace siren
{
    inline Cap capFor(int style, int button)
    {
        static const char icon[][2] = {{IconMenu}, {IconView}, {IconPlus}, {IconMinus}, {IconUp}, {IconDown}, {IconLeft}, {IconRight}};
        if (style == KeyboardCaps)
        {
            std::lock_guard lock(g_capLock);
            return g_keyCaps[button];
        }
        static const char *const names[2][LeftStickUp] = {
            {icon[4], icon[5], icon[6], icon[7], "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", icon[1], icon[0]},
            {icon[4], icon[5], icon[6], icon[7], "B", "A", "Y", "X", "L", "R", "ZL", "ZR", "LS", "RS", icon[3], icon[2]}};
        const char *n = names[style == SwitchCaps][button];
        return {n, n, button >= Cross && button <= Triangle};
    }

    // Letters drawn large, trimmed to their ink. The font is one of the computer's own.
    struct Ink
    {
        int w = 0, h = 0;
        std::vector<uint8_t> a;
        float at(float x, float y) const
        {
            const int i = int(x), j = int(y);
            return x >= 0 && y >= 0 && i < w && j < h ? a[size_t(j) * w + i] / 255.0f : 0.0f;
        }
    };
    inline Ink inkOf(const std::string &s)
    {
        static std::vector<unsigned char> file = [] {
            std::vector<unsigned char> d;
            for (const char *n : {"arialbd.ttf", "segoeuib.ttf", "Arial Bold.ttf", "LiberationSans-Bold.ttf", "DejaVuSans-Bold.ttf", "NotoSans-Bold.ttf"})
            {
                const std::string path = findFont(n);
                int bytes = 0;
                if (unsigned char *data = path.empty() ? nullptr : LoadFileData(path.c_str(), &bytes))
                {
                    d.assign(data, data + bytes);
                    UnloadFileData(data);
                    break;
                }
            }
            return d;
        }();
        Ink ink;
        int count = 0;
        int *points = LoadCodepoints(s.c_str(), &count);
        constexpr int size = 64;
        GlyphInfo *g = file.empty() || !count ? nullptr : LoadFontData(file.data(), int(file.size()), size, points, count, FONT_DEFAULT);
        if (g)
        {
            const int W = size * 2 * count, H = size * 2;
            std::vector<uint8_t> page(size_t(W) * H);
            int pen = size / 2, x0 = W, x1 = 0, y0 = H, y1 = 0;
            for (int i = 0; i < count; ++i)
            {
                const Image &m = g[i].image;
                for (int y = 0; m.data && y < m.height; ++y)
                    for (int x = 0; x < m.width; ++x)
                    {
                        const int X = pen + g[i].offsetX + x, Y = g[i].offsetY + y + size / 4;
                        const uint8_t v = static_cast<const uint8_t *>(m.data)[y * m.width + x];
                        if (v < 16 || X < 0 || X >= W || Y < 0 || Y >= H)
                            continue;
                        page[size_t(Y) * W + X] = std::max(page[size_t(Y) * W + X], v);
                        x0 = std::min(x0, X), x1 = std::max(x1, X + 1), y0 = std::min(y0, Y), y1 = std::max(y1, Y + 1);
                    }
                pen += g[i].advanceX;
            }
            UnloadFontData(g, count);
            for (int y = y0; y < y1; ++y)
                ink.a.insert(ink.a.end(), page.begin() + ptrdiff_t(y) * W + x0, page.begin() + ptrdiff_t(y) * W + x1);
            if (y1 > y0)
                ink.w = x1 - x0, ink.h = y1 - y0;
        }
        UnloadCodepoints(points);
        return ink;
    }

    inline bool iconAt(int icon, float x, float y) // both from 0 to 1
    {
        auto box = [&](float x0, float y0, float x1, float y1) { return x >= x0 && x < x1 && y >= y0 && y < y1; };
        switch (icon)
        {
        case IconEnter: return box(0.82f, 0.05f, 1, 0.72f) || box(0.3f, 0.54f, 1, 0.72f) || (x < 0.4f && std::fabs(y - 0.63f) < x * 0.85f);
        case IconSpace: return box(0, 0.45f, 0.15f, 0.85f) || box(0.85f, 0.45f, 1, 0.85f) || box(0, 0.68f, 1, 0.85f);
        case IconShift: return (y < 0.55f && std::fabs(x - 0.5f) < y * 0.9f) || box(0.3f, 0.5f, 0.7f, 1);
        case IconUp: return y > 0.1f && y < 0.9f && std::fabs(x - 0.5f) < (y - 0.1f) * 0.62f;
        case IconDown: return y > 0.1f && y < 0.9f && std::fabs(x - 0.5f) < (0.9f - y) * 0.62f;
        case IconLeft: return x > 0.1f && x < 0.9f && std::fabs(y - 0.5f) < (x - 0.1f) * 0.62f;
        case IconRight: return x > 0.1f && x < 0.9f && std::fabs(y - 0.5f) < (0.9f - x) * 0.62f;
        case IconMenu: return box(0, 0.1f, 1, 0.26f) || box(0, 0.42f, 1, 0.58f) || box(0, 0.74f, 1, 0.9f);
        case IconView: return box(0.35f, 0.35f, 1, 1) || (box(0, 0, 0.65f, 0.65f) && !(box(0.15f, 0.15f, 0.65f, 0.65f)));
        case IconPlus: return box(0.38f, 0, 0.62f, 1) || box(0, 0.38f, 1, 0.62f);
        case IconMinus: return box(0, 0.38f, 1, 0.62f);
        default: return false;
        }
    }

    // A filled cap with its name cut out: w x h values from 0 to 15.
    inline std::vector<uint8_t> drawCap(const std::string &name, bool round, int w, int h)
    {
        std::vector<uint8_t> out(size_t(w) * h);
        const bool picture = name.size() == 1 && name[0] > 0 && name[0] < 32;
        const Ink ink = picture ? Ink{} : inkOf(name);
        constexpr int N = 8;
        const float corner = round ? std::min(w, h) / 2.0f : 3.0f;
        // The name keeps its shape where it can, and is narrowed where it cannot.
        const float roomW = w - (round ? 6.0f : name.size() > 1 ? 3.0f : 5.0f), roomH = h - (round ? 5.5f : name.size() > 2 ? 7.0f : 5.0f);
        float nw = roomW, nh = roomH;
        if (picture)
            nw = nh = std::min(roomW, roomH);
        else if (ink.h)
            nh = roomH * std::min(1.0f, ink.h / 46.0f), nw = std::min(roomW, nh * ink.w / ink.h); // 46: a capital letter of a 64 font
        const float nx = (w - nw) / 2, ny = (h - nh) / 2;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                float sum = 0;
                for (int j = 0; j < N; ++j)
                    for (int i = 0; i < N; ++i)
                    {
                        const float px = x + (i + 0.5f) / N, py = y + (j + 0.5f) / N;
                        const float cx = std::max({corner - px, px - (w - corner), 0.0f}), cy = std::max({corner - py, py - (h - corner), 0.0f});
                        if (cx * cx + cy * cy > corner * corner)
                            continue;
                        const float ix = (px - nx) / nw, iy = (py - ny) / nh;
                        const bool inside = ix >= 0 && ix < 1 && iy >= 0 && iy < 1;
                        sum += 1 - (!inside ? 0.0f : picture ? float(iconAt(name[0], ix, iy)) : ink.at(ix * ink.w, iy * ink.h));
                    }
                out[size_t(y) * w + x] = uint8_t(std::lround(sum * 15 / (N * N)));
            }
        return out;
    }
}
