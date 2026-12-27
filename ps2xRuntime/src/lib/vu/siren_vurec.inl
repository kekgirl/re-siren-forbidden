// SIREN_VUREC=<file>: records real VU1 runs (inputs, outputs, GIF packets) so pt/vubench can replay them without the game.
#include <vector>
void (*g_sirenKickHook)(const uint8_t *, uint32_t) = nullptr; // set by vubench instead of drawing
struct SirenVuRec
{
    std::FILE *file = nullptr;
    uint32_t seen = 0, kept = 0;
    bool active = false;
    uint64_t startCycle = 0;
    std::vector<uint8_t> code, kicks;
    void put(const void *p, uint32_t n) { std::fwrite(p, 1, n, file); }
    void begin(const uint8_t *vuCode, const uint8_t *vuData, const VU1State &s, uint32_t clip, uint64_t cycle)
    {
        ++seen;
        active = kept < 1200u && (seen < 200u || seen % 23u == 0u);
        if (!active)
            return;
        const uint32_t newCode = code.empty() || std::memcmp(code.data(), vuCode, 0x4000) != 0;
        put(&newCode, 4);
        if (newCode)
        {
            code.assign(vuCode, vuCode + 0x4000);
            put(vuCode, 0x4000);
        }
        put(&clip, 4);
        put(&s, sizeof(s));
        put(vuData, 0x4000);
        kicks.clear();
        startCycle = cycle;
    }
    void kick(const uint8_t *p, uint32_t n)
    {
        if (!active)
            return;
        kicks.insert(kicks.end(), reinterpret_cast<uint8_t *>(&n), reinterpret_cast<uint8_t *>(&n) + 4);
        kicks.insert(kicks.end(), p, p + n);
    }
    void end(const uint8_t *vuData, const VU1State &s, uint64_t cycle)
    {
        if (!active)
            return;
        const uint32_t cycles = static_cast<uint32_t>(cycle - startCycle), n = static_cast<uint32_t>(kicks.size());
        put(&cycles, 4);
        put(&s, sizeof(s));
        put(vuData, 0x4000);
        put(&n, 4);
        put(kicks.data(), n);
        std::fflush(file);
        ++kept;
        active = false;
    }
};
static SirenVuRec *sirenVuRec()
{
    static SirenVuRec rec;
    static const bool on = []
    {
        const char *name = std::getenv("SIREN_VUREC");
        return name && (rec.file = std::fopen(name, "wb")) != nullptr;
    }();
    return on ? &rec : nullptr;
}
