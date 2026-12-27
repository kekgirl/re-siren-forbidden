#include "runtime/ee_scheduler.h"
#include "siren_report.h"
// The game reads "film finished" straight from the library's own memory, which the engine's film player
// never fills in: after the last picture it waited for ever on a black screen.
namespace ps2_stubs { void notifyMpegCdStreamEof(PS2Runtime *runtime); }

static void sirenMpegIsEnd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // 0x10e0e8
{
    siren::crashTest();
    ps2_stubs::sceMpegIsEnd(rdram, ctx, runtime);
    ctx->pc = getRegU32(ctx, 31);
}

// Polled by the film's reading thread once the whole file has been handed over (+0xA8 == 2).
static void sirenFilmDrained(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // 0x1fe6f0
{
    if (*reinterpret_cast<const uint32_t *>(rdram + ((getRegU32(ctx, 4) + 0xA8u) & 0x1FFFFFFu)) == 2u)
        ps2_stubs::notifyMpegCdStreamEof(runtime);
    sub_001FE6F0_0x1fe6f0(rdram, ctx, runtime);
}

// Automatic test, SIREN_FILM=<first sector, hex>:<bytes>: plays that film in place of the first one, then quits.
static void sirenFilmTestFind(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // 0x1d8f10
{
    unsigned lbn = 0, size = 0;
    if (getRegU32(ctx, 31) != 0x1fd2fcu || std::sscanf(std::getenv("SIREN_FILM"), "%x:%u", &lbn, &size) != 2)
        return sub_001D8F10_0x1d8f10(rdram, ctx, runtime);
    std::memcpy(rdram + (getRegU32(ctx, 5) & 0x1FFFFFFu), &lbn, 4);
    std::memcpy(rdram + (getRegU32(ctx, 6) & 0x1FFFFFFu), &size, 4);
    setReturnU32(ctx, 0u);
    ctx->pc = 0x1fd2fcu;
}
// Films also carry the next mission's data; the first film's caller has no room for it, so the test drops it.
static void sirenFilmTestData(uint8_t *, R5900Context *ctx, PS2Runtime *) // 0x1fce80
{
    setReturnU32(ctx, 1u);
    ctx->pc = getRegU32(ctx, 31);
}
static void sirenFilmTestDone(uint8_t *, R5900Context *, PS2Runtime *) // 0x1fcad0
{
    std::fprintf(stderr, "[film] finished\n");
    std::fflush(nullptr);
    std::_Exit(0);
}

// "Has this transfer to the sound chip arrived?", asked in tight loops while loading. At 64 cycles a question the
// PC had to answer 92000 of them per picture and fell to a third of the speed; 2000 cycles is 7 microseconds.
static void sirenTransferPoll(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // 0x1d9fa8
{
    runtime->eeScheduler().accountCycles(2000u);
    sub_001D9FA8_0x1d9fa8(rdram, ctx, runtime);
}

static void registerSirenFilmEnd(PS2Runtime &runtime)
{
    runtime.registerFunction(0x1d9fa8u, sirenTransferPoll);
    runtime.registerFunction(0x10e0e8u, sirenMpegIsEnd);
    runtime.registerFunction(0x1fe6f0u, sirenFilmDrained);
    if (std::getenv("SIREN_FILM"))
    {
        runtime.registerFunction(0x1d8f10u, sirenFilmTestFind);
        runtime.registerFunction(0x1fce80u, sirenFilmTestData);
        runtime.registerFunction(0x1fcad0u, sirenFilmTestDone);
    }
}
