// rng.hpp - small, fast, reproducible pseudo-random number generator.
//
// xoshiro256++ (Blackman & Vigna) with splitmix64 seeding.
// Header-only, no dependencies beyond the standard library, C++17 or later.
//
// NOT CRYPTOGRAPHICALLY SECURE. The full internal state is recoverable from a
// handful of outputs. For keys, nonces, tokens or anything an adversary sees,
// use getrandom(2), BCryptGenRandom, or libsodium's randombytes_buf instead.
//
// Satisfies UniformRandomBitGenerator, so it drops into <random> and <algorithm>:
//
//     rng::Random r(12345);
//     std::shuffle(v.begin(), v.end(), r);
//     std::normal_distribution<double> gauss(0.0, 1.0);
//     double x = gauss(r);
//
// Unlike std::mt19937 + std::uniform_int_distribution, the sequence produced by
// the members below is identical on every platform and standard library.

#ifndef RNG_HPP
#define RNG_HPP

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <limits>
#include <random>

namespace rng {

class Random {
public:
    using result_type = std::uint64_t;

    // Seeds from std::random_device. Two default-constructed generators are
    // (almost certainly) independent, but the sequence is not reproducible.
    Random() { seed(entropy()); }

    // Seeds deterministically. Any seed value is fine, including 0.
    explicit Random(std::uint64_t s) { seed(s); }

    void seed(std::uint64_t s) {
        for (auto& v : s_) v = splitmix64(s);
        half_ = false;
    }

    // ---- raw output ------------------------------------------------------

    std::uint64_t next() {
        const std::uint64_t result = rotl(s_[0] + s_[3], 23) + s_[0];
        const std::uint64_t t = s_[1] << 17;
        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];
        s_[2] ^= t;
        s_[3] = rotl(s_[3], 45);
        return result;
    }

    // Two 32-bit values per 64-bit draw.
    std::uint32_t next_u32() {
        if (half_) {
            half_ = false;
            return static_cast<std::uint32_t>(cache_ >> 32);
        }
        cache_ = next();
        half_ = true;
        return static_cast<std::uint32_t>(cache_);
    }

    std::uint16_t next_u16() { return static_cast<std::uint16_t>(next_u32()); }
    std::uint8_t  next_u8()  { return static_cast<std::uint8_t>(next_u32()); }

    // UniformRandomBitGenerator interface.
    result_type operator()() { return next(); }
    static constexpr result_type min() { return 0; }
    static constexpr result_type max() { return std::numeric_limits<result_type>::max(); }

    // ---- bounded integers ------------------------------------------------
    // Lemire's multiply-shift with rejection: exactly uniform, and the division
    // in the rejection path is reached with probability < n / 2^32.

    // Uniform in [0, n). Returns 0 if n == 0.
    std::uint32_t below(std::uint32_t n) {
        if (n == 0) return 0;
        std::uint64_t m = static_cast<std::uint64_t>(next_u32()) * n;
        auto lo = static_cast<std::uint32_t>(m);
        if (lo < n) {
            const std::uint32_t thresh = (0u - n) % n;
            while (lo < thresh) {
                m = static_cast<std::uint64_t>(next_u32()) * n;
                lo = static_cast<std::uint32_t>(m);
            }
        }
        return static_cast<std::uint32_t>(m >> 32);
    }

    // Uniform in [0, n) for 64-bit bounds. Returns 0 if n == 0.
    std::uint64_t below64(std::uint64_t n) {
        if (n == 0) return 0;
        if (n <= 0xFFFFFFFFull) return below(static_cast<std::uint32_t>(n));
        const std::uint64_t thresh = (0ull - n) % n;
        for (;;) {
            const std::uint64_t x = next();
            if (x >= thresh) return x % n;
        }
    }

    // Uniform in [lo, hi], inclusive at both ends. All arithmetic is done in
    // unsigned so that a full-width span cannot overflow.
    std::int64_t range(std::int64_t lo, std::int64_t hi) {
        if (hi <= lo) return lo;
        const auto ulo = static_cast<std::uint64_t>(lo);
        const std::uint64_t span = static_cast<std::uint64_t>(hi) - ulo + 1;
        if (span == 0) return static_cast<std::int64_t>(next());  // full int64 range
        return static_cast<std::int64_t>(ulo + below64(span));
    }

    // ---- floating point --------------------------------------------------
    // Multiples of 2^-53 (double) / 2^-24 (float) in [0, 1). Never returns 1.0.

    double unit() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
    float  unitf() { return static_cast<float>(next_u32() >> 8) * 0x1.0p-24f; }

    double uniform(double lo, double hi) { return lo + unit() * (hi - lo); }

    // ---- convenience -----------------------------------------------------

    bool flip() { return (next() >> 63) != 0; }

    // True with probability p. p <= 0 never, p >= 1 always.
    bool chance(double p) { return unit() < p; }

    void fill_u32(std::uint32_t* p, std::size_t n) {
        std::size_t i = 0;
        for (; i + 2 <= n; i += 2) {
            const std::uint64_t v = next();
            p[i]     = static_cast<std::uint32_t>(v);
            p[i + 1] = static_cast<std::uint32_t>(v >> 32);
        }
        if (i < n) p[i] = static_cast<std::uint32_t>(next());
    }

    void fill_bytes(void* dst, std::size_t n) {
        auto* p = static_cast<unsigned char*>(dst);
        while (n >= 8) {
            const std::uint64_t v = next();
            std::memcpy(p, &v, 8);
            p += 8;
            n -= 8;
        }
        if (n) {
            const std::uint64_t v = next();
            std::memcpy(p, &v, n);
        }
    }

    // ---- independent streams ---------------------------------------------
    // jump() advances the state by 2^128 draws, long_jump() by 2^192. Use them
    // to hand each thread or work chunk a non-overlapping stream from one seed.

    void jump() {
        static constexpr std::uint64_t J[4] = {
            0x180ec6d33cfd0abaull, 0xd5a61266f0c9392cull,
            0xa9582618e03fc9aaull, 0x39abdc4529b1661cull};
        advance(J);
    }

    void long_jump() {
        static constexpr std::uint64_t J[4] = {
            0x76e15d3efefdcbbfull, 0xc5004e441c522fb3ull,
            0x77710069854ee241ull, 0x39109bb02acbe635ull};
        advance(J);
    }

    // Returns a generator on an independent stream and advances this one past it.
    Random split() {
        Random child(0);  // state overwritten below; avoids a random_device read
        child.s_[0] = s_[0];
        child.s_[1] = s_[1];
        child.s_[2] = s_[2];
        child.s_[3] = s_[3];
        child.half_ = false;
        jump();
        return child;
    }

private:
    static std::uint64_t rotl(std::uint64_t x, int k) {
        return (x << k) | (x >> (64 - k));
    }

    static std::uint64_t splitmix64(std::uint64_t& x) {
        x += 0x9E3779B97F4A7C15ull;
        std::uint64_t z = x;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    static std::uint64_t entropy() {
        std::random_device rd;
        return (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
    }

    void advance(const std::uint64_t (&poly)[4]) {
        std::uint64_t t[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i)
            for (int b = 0; b < 64; ++b) {
                if (poly[i] & (1ull << b))
                    for (int k = 0; k < 4; ++k) t[k] ^= s_[k];
                next();
            }
        for (int k = 0; k < 4; ++k) s_[k] = t[k];
        half_ = false;
    }

    std::uint64_t s_[4]{};
    std::uint64_t cache_ = 0;
    bool half_ = false;
};

// Per-thread generator for casual use. Seeded from std::random_device on first
// use, so it is not reproducible; construct your own Random for that.
inline Random& global() {
    static thread_local Random r;
    return r;
}

}  // namespace rng

#endif  // RNG_HPP
