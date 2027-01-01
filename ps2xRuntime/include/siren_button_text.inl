#include "siren_caps.h"
// The game's texts name the PS2's buttons. Here they get those of the controller or keyboard in use instead.
//
// A text is a list of 16-bit codes: width - 1 in the top four bits, place in the font below (each mission has its own
// font, with its letters in another order, so letters are known by a hash of their picture). Before drawing, the game
// copies each letter of the texts on screen to a cell of a page, 20 x 20 points of 4 bits.
namespace
{
    struct ButtonText
    {
        struct Found
        {
            int at, codes, button, width;
        };
        std::vector<std::pair<int, std::pair<uint16_t, uint16_t>>> edits; // place, game's own code, ours
        std::vector<Found> found;
        unsigned version = 0;
        int style = -1;
    };
    std::map<uint32_t, ButtonText> g_buttonTexts; // by address; only the game's thread comes here

    uint32_t word(uint8_t *rdram, uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x1FFFFFFu), 4); return v; }
    uint16_t &half(uint8_t *rdram, uint32_t a) { return *reinterpret_cast<uint16_t *>(rdram + (a & 0x1FFFFFEu)); }

    char letterOf(const uint8_t *glyph)
    {
        uint32_t h = 0x811C9DC5u;
        for (int i = 0; i < 200; ++i)
            h = (h ^ glyph[i]) * 0x1000193u;
        switch (h)
        {
        case 0x00E86789u: return 'L';
        case 0xADEE9C8Bu: return 'R';
        case 0x7CB03AACu: return '1';
        case 0x78788CB3u: return '2';
        case 0xC6A99D8Bu: return '3';
        case 0x7C8847A1u: return 'S';
        case 0xB20A4825u: return 'T';
        case 0x9FF533FBu: return 'A';
        case 0xF798A854u: return 'E';
        case 0xF93D4A4Bu: return 'C';
        case 0xC2A8D5D1u: return 'o';
        case 0x5B7C68D5u: return 'x';
        case 0xB1AF75F6u: return 't';
        case 0x4EAD6C2Eu: return 's';
        default: return ' ';
        }
    }

    void editButtonText(uint8_t *rdram, uint32_t text, uint32_t font)
    {
        ButtonText &t = g_buttonTexts[text & 0x1FFFFFFu];
        const int style = siren::g_capStyle;
        const int length = std::clamp<int>(half(rdram, text), 0, 2000);
        auto code = [&](int i) -> uint16_t & { return half(rdram, text + 2 + 2 * i); };
        const bool ours = std::all_of(t.edits.begin(), t.edits.end(), [&](const auto &e) { return e.first < length && code(e.first) == e.second.second; });
        if (ours && t.version == siren::g_capVersion && t.style == style && !t.edits.empty())
            return;
        if (ours) // otherwise the game has put another text there
            for (const auto &[at, codes] : t.edits)
                code(at) = codes.first;
        t = {};
        t.version = siren::g_capVersion, t.style = style;
        if (style == siren::PlayStationCaps)
            return;
        std::string s;
        for (int i = 0; i < length && code(i) != 0x7FFFu; ++i)
            s += code(i) >= 0x7FFDu && code(i) <= 0x7FFEu ? ' ' : letterOf(rdram + ((font + (code(i) & 0xFFFu) * 200u) & 0x1FFFFFFu));
        static const std::pair<const char *, int> words[] = {{"SELECT", siren::Select}, {"START", siren::Start}, {"L1", siren::L1}, {"R1", siren::R1}, {"L2", siren::L2},
            {"R2", siren::R2}, {"L3", siren::L3}, {"R3", siren::R3}, {"o", siren::Circle}, {"x", siren::Cross}, {"t", siren::Triangle}, {"s", siren::Square}};
        for (int i = 0; i < int(s.size()); ++i)
            for (const auto &[w, button] : words)
            {
                const int n = int(std::strlen(w));
                if (s.compare(i, n, w) != 0)
                    continue;
                const siren::Cap cap = siren::capFor(style, button);
                // A cell holds 16 points: one for a letter or picture, two for a word.
                const int width = n == 1 || cap.wide.size() == 1 ? 14 : cap.wide.size() == 2 ? 22 : 31;
                for (int k = 0; k < n; ++k)
                {
                    const int left = std::clamp(width + 1 - 16 * k, 1, 16);
                    const uint16_t mine = uint16_t((left - 1) << 12 | (code(i + k) & 0xFFFu));
                    t.edits.push_back({i + k, {code(i + k), mine}});
                    code(i + k) = mine;
                }
                t.found.push_back({i, n, button, width});
                i += n - 1;
                break;
            }
    }

    // One more text for this picture: a0 the texts, a1 the new one.
    void sirenTextAdd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // 0x1938b0
    {
        const uint32_t list = getRegU32(ctx, 4), sizes = word(rdram, list + 0x2868u), count = word(rdram, list + 0x8068u);
        if (count < 256u && word(rdram, getRegU32(ctx, 28) - 0x7BD4u) == 0u && word(rdram, sizes + 0x2Cu) != 0u)
            editButtonText(rdram, getRegU32(ctx, 5), word(rdram, list + 84u * count + 0x28B8u));
        sub_001938B0_0x1938b0(rdram, ctx, runtime);
    }

    // The page of letters is complete and about to be sent: a0 the texts, a1 the page.
    void sirenTextPage(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // 0x193dc0
    {
        const uint32_t list = getRegU32(ctx, 4), page = getRegU32(ctx, 5), count = std::min(word(rdram, list + 0x8068u), 256u);
        const uint32_t cells = 0x1EA5130u + ((word(rdram, 0x2CD814u) & 1u) << 17) + (page << 16);
        for (uint32_t n = 0; n < count; ++n)
        {
            const uint8_t *slot = rdram + ((list + 0x1C68u + 12u * n) & 0x1FFFFFFu);
            const uint32_t text = word(rdram, list + 0x7C68u + 4u * n);
            const auto it = g_buttonTexts.find(text & 0x1FFFFFFu);
            if (slot[9] != page || it == g_buttonTexts.end())
                continue;
            int part = int(word(rdram, list + 4u * slot[8] + 0x64u)), from = 0; // only this part of the text is shown
            for (; part > 0 && from < half(rdram, text); ++from)
                part -= half(rdram, text + 2u + 2u * from) == 0x7FFDu;
            for (const ButtonText::Found &f : it->second.found)
            {
                static std::map<std::tuple<unsigned, int, int, int>, std::vector<uint8_t>> drawn;
                auto &cap = drawn[{it->second.version, it->second.style, f.button, f.width}];
                if (cap.empty())
                {
                    const siren::Cap c = siren::capFor(it->second.style, f.button);
                    cap = siren::drawCap(f.codes > 1 ? c.wide : c.small, c.round, f.width, 16);
                }
                const int wide = f.width;
                for (int k = 0; k < f.codes; ++k)
                {
                    const int cell = slot[10] + f.at + k - from;
                    if (f.at < from || cell >= 0xF2)
                        break;
                    for (int y = 0; y < 20; ++y)
                        for (int x = 0; x < 20; ++x)
                        {
                            const int cx = x - 2 + 16 * k; // one point shared with the next cell, or the join shows
                            const uint8_t v = x >= (k ? 1 : 2) && x < 19 && cx < wide && y < 16 ? cap[size_t(y) * wide + cx] : 0;
                            uint8_t &two = rdram[(cells + uint32_t((cell / 11 * 20 + y) * 128 + cell % 11 * 10 + x / 2)) & 0x1FFFFFFu];
                            two = x & 1 ? uint8_t((two & 0x0F) | v << 4) : uint8_t((two & 0xF0) | v);
                        }
                }
            }
        }
        sub_00193DC0_0x193dc0(rdram, ctx, runtime);
    }
}

static void registerSirenButtonText(PS2Runtime &runtime)
{
    runtime.registerFunction(0x1938b0u, sirenTextAdd);
    runtime.registerFunction(0x193dc0u, sirenTextPage);
}
