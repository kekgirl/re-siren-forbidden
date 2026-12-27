// Native version of Forbidden Siren's only VU1 program (code in siren_vu1_code.inl, made by port/vu2cpp.py).
// Same results as the interpreter, with these known limits: MAC U/O flags are never set, tiny (denormal)
// products are flushed before the add, and the final MAC/STATUS values are not written back.
#if !defined(USE_SSE2NEON)
#include <smmintrin.h>
#endif
#if !defined(_MSC_VER) && !defined(__forceinline)
#define __forceinline inline __attribute__((always_inline))
#endif
namespace sirenvu
{
#include "siren_vu1_words.inl"
    using V = __m128;
    using I = __m128i;
    struct Flag { uint32_t at, mac, st; bool set; };
    struct Clip { uint32_t at, v; };
    struct Ctx
    {
        alignas(16) V vf[32];
        I ready[32];
        V acc;
        int32_t vi[16];
        uint32_t viReady[16];
        Flag flags[8];
        Clip clips[8];
        uint32_t nf, nc, sticky, clipWork;
        float q, qNew, p, p0, p1, i;
        uint32_t qAt, p0At, p1At, efuFree; // ~0u = nothing pending
        uint8_t *mem;
        void (*send)(void *, const uint8_t *, uint32_t);
        void *sendArg;
        bool kick, tagEop;
        uint32_t kSrc, kAt, kDone, kTagEnd;
    };
    static uint8_t s_packet[0x10000];
    constexpr uint32_t kNone = ~0u;

    static __forceinline V norm(V v) { I x = _mm_castps_si128(v); x = _mm_min_epi32(x, _mm_set1_epi32(0x7F7FFFFF)); return _mm_castsi128_ps(_mm_min_epu32(x, _mm_set1_epi32(int(0xFF7FFFFF)))); }
    // Also turns denormals into zero, for instructions where SSE would let them through.
    static __forceinline V normz(V v)
    {
        const V e = _mm_castsi128_ps(_mm_set1_epi32(0x7F800000)), s = _mm_castsi128_ps(_mm_set1_epi32(int(0x80000000)));
        const V zero = _mm_castsi128_ps(_mm_cmpeq_epi32(_mm_castps_si128(_mm_and_ps(v, e)), _mm_setzero_si128()));
        return _mm_blendv_ps(norm(v), _mm_and_ps(v, s), zero);
    }
    static __forceinline float normf(float f) { return _mm_cvtss_f32(normz(_mm_set_ss(f))); }
    template <int L> static __forceinline V splat(V v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(L, L, L, L)); }
    template <int L> static __forceinline float lane(V v) { return _mm_cvtss_f32(splat<L>(v)); }
    template <int M> static __forceinline void put(V &d, V r) { if constexpr (M == 15) d = r; else d = _mm_blend_ps(d, r, M); }
    static __forceinline V itof(V v) { return _mm_cvtepi32_ps(_mm_castps_si128(v)); }
    static __forceinline V ftoi(V v, float scale)
    {
        const V x = _mm_mul_ps(normz(v), _mm_set1_ps(scale));
        const I r = _mm_cvttps_epi32(x);
        return _mm_blendv_ps(_mm_castsi128_ps(r), _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF)), _mm_cmpge_ps(x, _mm_set1_ps(2147483648.0f)));
    }
    template <int M> static __forceinline void wait(const Ctx &c, int r, uint32_t &now)
    {
        const I t = _mm_blend_epi16(_mm_setzero_si128(), c.ready[r], (M & 1 ? 3 : 0) | (M & 2 ? 12 : 0) | (M & 4 ? 48 : 0) | (M & 8 ? 192 : 0));
        const I a = _mm_max_epu32(t, _mm_shuffle_epi32(t, 0x4E)), b = _mm_max_epu32(a, _mm_shuffle_epi32(a, 0xB1));
        const uint32_t v = uint32_t(_mm_cvtsi128_si32(b));
        if (v > now) now = v;
    }
    template <int M> static __forceinline void busy(Ctx &c, int r, uint32_t at)
    {
        c.ready[r] = _mm_blend_epi16(c.ready[r], _mm_set1_epi32(int(at)), (M & 1 ? 3 : 0) | (M & 2 ? 12 : 0) | (M & 4 ? 48 : 0) | (M & 8 ? 192 : 0));
    }
    static __forceinline void pushFlag(Ctx &c, const Flag &n)
    {
        Flag &f = c.flags[c.nf++ & 7u];
        c.sticky = f.set ? f.st : (c.sticky | f.st);
        f = n;
    }
    template <int D> static __forceinline void fmacFlags(Ctx &c, V r, uint32_t now) // D: x=8 y=4 z=2 w=1
    {
        const V b = _mm_shuffle_ps(r, r, 0x1B);
        const uint32_t z = uint32_t(_mm_movemask_ps(_mm_cmpeq_ps(b, _mm_setzero_ps()))) & D, s = uint32_t(_mm_movemask_ps(b)) & D;
        pushFlag(c, {now, z | (s << 4), (z ? 1u : 0u) | (s ? 2u : 0u), false});
    }
    static uint32_t readMac(const Ctx &c, uint32_t now)
    {
        for (uint32_t k = 1; k <= 8u; ++k)
        {
            const Flag &f = c.flags[(c.nf - k) & 7u];
            if (!f.set && f.at + 4u <= now) return f.mac;
        }
        return 0;
    }
    static uint32_t readSticky(const Ctx &c, uint32_t now)
    {
        uint32_t s = c.sticky;
        for (uint32_t k = 8; k >= 1u; --k)
        {
            const Flag &f = c.flags[(c.nf - k) & 7u];
            if (f.at + 4u <= now) s = f.set ? f.st : (s | f.st);
        }
        return s << 6;
    }
    static void setSticky(Ctx &c, uint32_t v, uint32_t now)
    {
        Flag &last = c.flags[(c.nf - 1u) & 7u];
        if (last.at == now) last.st = 0;
        pushFlag(c, {now, 0, v >> 6, true});
    }
    static uint32_t readClip(const Ctx &c, uint32_t now)
    {
        for (uint32_t k = 1; k <= 8u; ++k)
            if (c.clips[(c.nc - k) & 7u].at + 4u <= now) return c.clips[(c.nc - k) & 7u].v;
        return 0;
    }
    static void clip(Ctx &c, V fs, V ft, uint32_t now)
    {
        const uint32_t w = uint32_t(_mm_extract_epi32(_mm_castps_si128(ft), 3));
        const I lim = _mm_set1_epi32((w & 0x7F800000u) ? int(w & 0x7FFFFFFFu) : 0x007FFFFF), x = _mm_castps_si128(fs);
        const int gt = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(x, lim)));
        const int lt = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(_mm_xor_si128(x, _mm_set1_epi32(int(0x80000000))), lim)));
        const uint32_t f = (gt & 1) | (lt & 1) << 1 | (gt & 2) << 1 | (lt & 2) << 2 | (gt & 4) << 2 | (lt & 4) << 3;
        c.clipWork = ((c.clipWork << 6) | f) & 0xFFFFFFu;
        c.clips[c.nc++ & 7u] = {now, c.clipWork};
    }
    static __forceinline V getQ(Ctx &c, uint32_t now) { if (c.qAt <= now) { c.q = c.qNew; c.qAt = kNone; } return _mm_set1_ps(c.q); }
    static __forceinline void waitQ(const Ctx &c, uint32_t &now) { if (c.qAt != kNone && c.qAt > now) now = c.qAt; }
    static void setQ(Ctx &c, float v, uint32_t at, uint32_t now) { getQ(c, now); c.qNew = normf(v); c.qAt = at; }
    static __forceinline float getP(Ctx &c, uint32_t now)
    {
        if (c.p0At <= now) { c.p = c.p0; c.p0At = kNone; }
        if (c.p1At <= now) { c.p = c.p1; c.p1At = kNone; }
        return c.p;
    }
    static __forceinline void waitP(const Ctx &c, uint32_t &now)
    {
        if (c.efuFree > now) now = c.efuFree;
        if (c.p1At != kNone && c.p1At > now) now = c.p1At;
    }
    static void setP(Ctx &c, float v, uint32_t latency, uint32_t now)
    {
        getP(c, now);
        c.p0 = c.p1; c.p0At = c.p1At;
        c.p1 = normf(v); c.p1At = now + latency;
        c.efuFree = now + latency - 1u;
    }
    static float div(float n, float d)
    {
        n = normf(n); d = normf(d);
        if (d == 0.0f) return std::signbit(n) != std::signbit(d) ? -FLT_MAX : FLT_MAX;
        return _mm_cvtss_f32(_mm_div_ss(_mm_set_ss(n), _mm_set_ss(d)));
    }
    static __forceinline float root(float v) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(std::fabs(v)))); }
    static float rsqrt(float n, float d)
    {
        n = normf(n); d = root(normf(d));
        if (d == 0.0f) return std::signbit(n) ? -FLT_MAX : FLT_MAX;
        return _mm_cvtss_f32(_mm_div_ss(_mm_set_ss(n), _mm_set_ss(d)));
    }
    static float dot3(V v) { v = norm(v); const V m = _mm_mul_ps(v, v); return _mm_cvtss_f32(_mm_add_ss(_mm_add_ss(m, splat<1>(m)), splat<2>(m))); }
    static float inv(float v) { return v != 0.0f ? _mm_cvtss_f32(_mm_div_ss(_mm_set_ss(1.0f), _mm_set_ss(v))) : v; }

    // PATH1 copies one quadword every two cycles while the program keeps writing: catch up to `now`.
    static void kickTo(Ctx &c, uint32_t now)
    {
        const uint32_t due = (1u + now - c.kAt) / 2u;
        while (c.kick && c.kDone < due)
        {
            const uint32_t off = c.kDone * 16u;
            if (off > sizeof(s_packet) - 16u) { c.kick = false; return; }
            std::memcpy(s_packet + off, c.mem + ((c.kSrc + c.kDone) & 0x3FFu) * 16u, 16);
            ++c.kDone;
            if (c.kTagEnd == 0u)
            {
                uint64_t tag;
                std::memcpy(&tag, s_packet + off, 8);
                const uint32_t loops = uint32_t(tag & 0x7FFFu), fmt = uint32_t(tag >> 58) & 3u;
                const uint32_t regs = (uint32_t(tag >> 60) & 15u) ? (uint32_t(tag >> 60) & 15u) : 16u;
                c.kTagEnd = c.kDone + (fmt == 0u ? loops * regs : fmt == 1u ? (loops * regs + 1u) / 2u : loops);
                c.tagEop = (tag >> 15) & 1u;
            }
            if (c.kDone >= c.kTagEnd)
            {
                if (c.tagEop) { c.kick = false; c.send(c.sendArg, s_packet, c.kDone * 16u); }
                else c.kTagEnd = 0u;
            }
        }
    }
    static void waitKick(Ctx &c, uint32_t &now) { if (c.kick) for (kickTo(c, now); c.kick; kickTo(c, now)) ++now; }
    static void startKick(Ctx &c, int32_t a, uint32_t now) { c.kick = true; c.tagEop = false; c.kSrc = uint32_t(a) & 0x3FFu; c.kAt = now; c.kDone = 0; c.kTagEnd = 0; }
    static __forceinline float *at(Ctx &c, int32_t a) { return reinterpret_cast<float *>(c.mem + (uint32_t(a) & 0x3FFu) * 16u); }
    template <int M> static __forceinline void store(Ctx &c, int32_t a, V v, uint32_t now)
    {
        if (c.kick) kickTo(c, now);
        float *d = at(c, a);
        if constexpr (M == 15) _mm_storeu_ps(d, v); else _mm_storeu_ps(d, _mm_blend_ps(_mm_loadu_ps(d), v, M));
    }
    template <int L> static __forceinline int32_t loadInt(Ctx &c, int32_t a) { int16_t v; std::memcpy(&v, at(c, a) + L, 2); return v; }
    static __forceinline V ints(uint32_t v) { return _mm_castsi128_ps(_mm_set1_epi32(int(v))); }

    // Returns false when it had to stop early (s.pc then says where the interpreter must carry on).
    static bool code(Ctx &c, uint32_t &now, uint32_t &pc, uint32_t limit, uint32_t top, uint32_t itop)
    {
        int32_t *const vi = c.vi;
        V *const vf = c.vf;
        bool br = false;
        int32_t bv = 0, jt = 0;
        int bvr = 0;
#include "siren_vu1_code.inl"
    }

    static bool matches(const uint8_t *vuCode) { return std::memcmp(vuCode, kWords, sizeof(kWords)) == 0; }
    static bool known(uint32_t pc) { return pc < sizeof(kWords) && (pc & 7u) == 0u && (kEntry[pc / 256u] >> (pc / 8u % 32u) & 1u); }
    static bool run(VU1State &s, uint8_t *mem, uint32_t &clipWork, uint64_t &cycle, uint32_t maxCycles,
                    void (*send)(void *, const uint8_t *, uint32_t), void *arg)
    {
        Ctx c;
        const uint32_t csr = _mm_getcsr();
        _mm_setcsr(csr | 0xE040u); // towards zero, denormals are zero
        std::memcpy(c.vf, s.vf, sizeof(s.vf));
        std::memset(c.ready, 0, sizeof(c.ready));
        std::memset(c.viReady, 0, sizeof(c.viReady));
        std::memcpy(c.vi, s.vi, sizeof(s.vi));
        c.acc = _mm_loadu_ps(s.acc);
        for (Flag &f : c.flags) f = {0, s.mac, 0, false};
        for (Clip &f : c.clips) f = {0, s.clip};
        c.nf = c.nc = 8;
        c.sticky = s.status >> 6;
        c.clipWork = clipWork;
        c.q = s.q; c.p = s.p; c.i = s.i;
        c.qAt = c.p0At = c.p1At = kNone;
        c.efuFree = 0;
        c.mem = mem; c.send = send; c.sendArg = arg; c.kick = false;
        const uint32_t start = 100u;
        uint32_t now = start, pc = s.pc;
        const bool ended = code(c, now, pc, start + maxCycles, s.top & 0x3FFu, s.itop & 0x3FFu);
        waitKick(c, now);
        now = std::max({now, c.qAt == kNone ? 0u : c.qAt, c.p1At == kNone ? 0u : c.p1At, c.p0At == kNone ? 0u : c.p0At});
        getQ(c, now); getP(c, now);
        std::memcpy(s.vf, c.vf, sizeof(s.vf));
        std::memcpy(s.vi, c.vi, sizeof(s.vi));
        _mm_storeu_ps(s.acc, c.acc);
        s.q = c.q; s.p = c.p; s.i = c.i;
        s.clip = clipWork = c.clipWork;
        s.mac = readMac(c, now + 4u);
        s.status = readSticky(c, now + 4u);
        s.pc = pc;
        cycle += now - start;
        s.cycles = cycle;
        _mm_setcsr(csr);
        return ended;
    }
}
