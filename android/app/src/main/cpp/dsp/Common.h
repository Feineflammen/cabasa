#pragma once
// Shared types and small DSP helpers for the percussion engines.
// No allocation, no locks: safe for an audio callback.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cabasa {

// Inputs of every instrument. Each engine documents which fields it uses.
struct Controls {
    float ax = 0, ay = 0, az = 0; // m/s^2 without gravity (meaning of the axes depends on the engine)
    float gx = 0, gy = 0, gz = 0; // gravity as the accelerometer reads it (points up), device frame, m/s^2
    float twist = 0;              // rad/s
    float pressure = .3f;         // 0..1, hand on the instrument
    float volume = .7f;           // 0..1
};

struct Stereo { float left = 0, right = 0; };

namespace dsp {

inline float clean(float x, float limit) noexcept { return std::isfinite(x) ? std::clamp(x, -limit, limit) : 0.f; }
inline float flush(float x) noexcept { return std::abs(x) < 1e-15f ? 0.f : x; }
inline uint32_t hash(uint32_t h) noexcept { h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16; return h; }
inline float unit(uint32_t h) noexcept { return float(h >> 8) * (1.f / 16777216.f); } // [0,1) from the high bits

struct Random {
    uint32_t state = 0x6d2b79f5u;
    uint32_t next() noexcept { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
    float uniform() noexcept { return unit(next()); }
};

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void highpass(float fs, float hz, float q) noexcept {
        const float w = 6.2831853f * hz / fs, c = std::cos(w), alpha = std::sin(w) / (2 * q), n = 1 / (1 + alpha);
        b0 = (1 + c) * .5f * n; b1 = -(1 + c) * n; b2 = b0; a1 = -2 * c * n; a2 = (1 - alpha) * n; reset();
    }
    void bandpass(float fs, float hz, float q) noexcept {
        const float w = 6.2831853f * hz / fs, c = std::cos(w), alpha = std::sin(w) / (2 * q), n = 1 / (1 + alpha);
        b0 = alpha * n; b1 = 0; b2 = -alpha * n; a1 = -2 * c * n; a2 = (1 - alpha) * n; reset();
    }
    void reset() noexcept { z1 = z2 = 0; }
    float process(float x) noexcept { const float y = b0 * x + z1; z1 = flush(b1 * x - a1 * y + z2); z2 = flush(b2 * x - a2 * y); return y; }
};

// Decaying sine resonance (body/shell mode), excited by an input signal.
struct Mode {
    float a1 = 0, a2 = 0, y1 = 0, y2 = 0;
    void set(float fs, float hz, float tau) noexcept { const float r = std::exp(-1 / (fs * tau)); a1 = 2 * r * std::cos(6.2831853f * std::min(hz, .45f * fs) / fs); a2 = -r * r; }
    float process(float x) noexcept { const float y = a1 * y1 + a2 * y2 + x; y2 = y1; y1 = flush(y); return y; }
    void reset() noexcept { y1 = y2 = 0; }
};

// Very short clicks at a given density (velvet noise). One click stands for one
// grain hitting something. Power per sample ~ amplitude^2, independent of density.
// Clicks go to both channels or to one only, so left/right stay partly independent.
struct ClickStream {
    void emit(Random& rng, float amplitude, float density, float dt, float pan, float shared, float& left, float& right) noexcept {
        if (amplitude < 1e-7f) return;
        const float chance = std::min(.4f, density * dt);
        if (rng.uniform() >= chance) return;
        const uint32_t h = rng.next();
        const float a = amplitude * (.45f + .55f * unit(h)) / std::sqrt(chance) * ((h & 1) ? 1.f : -1.f);
        const float route = unit(hash(h)), single = (1 - shared) * .5f;
        const float l = route < shared ? (1 - .5f * pan) : (route < shared + single ? 1.4f * (1 - .5f * pan) : 0.f);
        const float r = route < shared ? (1 + .5f * pan) : (route >= shared + single ? 1.4f * (1 + .5f * pan) : 0.f);
        left += a * l; right += a * r;
    }
};

} // namespace dsp
} // namespace cabasa
