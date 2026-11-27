#pragma once
// CabasaLite: lightweight cabasa model for realtime use on phones.
//
// Ten chain rings are simulated as small masses with radial and axial play
// around the cylinder. Per audio sample each ring is moved by the phone's
// acceleration and by the hand pressure, hits the cylinder (slaps) or the end
// caps, and scrapes along the ridges when the cylinder is twisted.
// Every contact produces a stream of very short clicks ("velvet noise"):
// one click stands for one bead touching a ridge, another bead or the shell.
// Click density follows the contact activity, the clicks pass through a
// metallic high-frequency filter and a few short shell resonances.
//
// Tuning targets come from a 4.5 s recording of a real cabasa (Duke Sonic
// Dictionary, "Cabasa Playing"): spectral centroid ~11 kHz, ~75 % of the
// energy between 8 and 16 kHz, crest factor ~11 dB in 10 ms windows, low
// left/right correlation. Parameters are effective values, not measurements
// of a specific instrument.
//
// No allocation, no locks, no system calls: safe for an audio callback.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cabasa {

struct Controls {
    float ax = 0, ay = 0, az = 0; // m/s^2 without gravity; x,y across the cylinder, z along its axis
    float twist = 0;              // rad/s, rotation of the cylinder relative to the hand
    float pressure = .3f;         // 0..1, hand pressure on the chain
    float volume = .7f;           // 0..1
};

struct Stereo { float left = 0, right = 0; };

class CabasaLite {
public:
    static constexpr int Rings = 10;

    bool prepare(double sampleRate) noexcept {
        if (!std::isfinite(sampleRate) || sampleRate < 22050 || sampleRate > 192000) return false;
        fs = float(sampleRate); dt = 1.f / fs;
        inputSmooth = 1 - std::exp(-1 / (fs * .008f)); // hides the 100 Hz steps of phone sensors
        controlSmooth = 1 - std::exp(-1 / (fs * .010f));
        scrapeSmooth = 1 - std::exp(-1 / (fs * .002f));
        uint32_t seed = 0x2545f491u;
        for (int i = 0; i < Rings; ++i) {
            Ring& r = rings[i]; r = {};
            seed = hash(seed + uint32_t(i) * 0x9e3779b9u);
            const float spread = unit(seed);                 // 0..1, ring-to-ring variation
            r.slack = (0.8f + .45f * spread) * 1.1e-3f;      // radial play of the chain, m
            r.axialPlay = (0.35f + .3f * unit(hash(seed))) * 1e-3f;
            r.restitution = .18f + .14f * unit(hash(seed + 7));
            r.ridgePhase = unit(hash(seed + 11));
            r.axialPan = Rings == 1 ? 0 : 2.f * i / (Rings - 1) - 1;
            r.p = {0.f, r.slack}; // resting on the cylinder, pressed by the hand
        }
        // Shell resonances: short, metallic, only excited by impacts.
        const float modeHz[3] = {5400.f, 8150.f, 11700.f}, modeTau[3] = {.0016f, .0012f, .0009f};
        for (int m = 0; m < 3; ++m) {
            const float hz = std::min(modeHz[m], .45f * fs), radius = std::exp(-1 / (fs * modeTau[m]));
            modes[m] = {2 * radius * std::cos(6.2831853f * hz / fs), -radius * radius};
            modeState[m] = {};
        }
        for (auto& ch : tone) {
            ch.highpass.setHighpass(fs, 4600.f, .70710678f);
            ch.presence.setBandpass(fs, std::min(10500.f, .42f * fs), .9f);
            ch.air = 0;
        }
        smoothed = {}; current = {}; coefPressure = -1; noise = 0x6d2b79f5u; strikeX = strikeY = strikeZ = 0;
        ready = true; quiet = false;
        return true;
    }

    // Hand hit on the chain. velocity 0..1, direction in radians across the cylinder.
    void strike(float velocity, float direction = 0) noexcept {
        if (!std::isfinite(velocity) || !std::isfinite(direction)) return;
        const float v = std::clamp(velocity, 0.f, 1.f) * .55f;
        strikeX += v * std::cos(direction); strikeY += v * std::sin(direction); strikeZ += .25f * v;
    }

    Stereo process(const Controls& in) noexcept {
        if (!ready) return {};
        // Smooth all inputs (sensor steps, slider jumps).
        smoothed.ax += inputSmooth * (clean(in.ax, 150) - smoothed.ax);
        smoothed.ay += inputSmooth * (clean(in.ay, 150) - smoothed.ay);
        smoothed.az += inputSmooth * (clean(in.az, 150) - smoothed.az);
        smoothed.twist += inputSmooth * (clean(in.twist, 30) - smoothed.twist);
        current.pressure += controlSmooth * (std::clamp(clean(in.pressure, 1), 0.f, 1.f) - current.pressure);
        current.volume += controlSmooth * (std::clamp(clean(in.volume, 1), 0.f, 1.f) - current.volume);

        const bool kicked = strikeX != 0 || strikeY != 0 || strikeZ != 0;
        const float inputLevel = std::abs(smoothed.ax) + std::abs(smoothed.ay) + std::abs(smoothed.az) + 4 * std::abs(smoothed.twist);
        if (quiet && !kicked && inputLevel < .3f) return {};

        const float P = current.pressure;
        // Inertial acceleration in the instrument frame plus the hand pushing the
        // chain onto the cylinder from the -y side.
        const float axIn = -smoothed.ax, ayIn = -smoothed.ay + 35.f * P + 2.f, azIn = -smoothed.az;
        const float omega = smoothed.twist;
        if (std::abs(P - coefPressure) > .002f) updatePressureCoefficients(P);

        float clickL = 0, clickR = 0, impactL = 0, impactR = 0, activity = 0, scrapeSum = 0, slapSum = 0;
        for (int i = 0; i < Rings; ++i) {
            Ring& r = rings[i];
            if (kicked) {
                const float jitter = .7f + .6f * unit(next());
                r.v.x += strikeX * jitter; r.v.y += strikeY * jitter; r.vz += strikeZ * (unit(next()) - .5f);
            }
            // Radial motion with play r.slack.
            r.v.x += axIn * dt; r.v.y += ayIn * dt;
            const float handDamp = 1.f - dt * 260.f * P; // the hand on the chain damps free rattling
            r.v.x *= .9996f * handDamp; r.v.y *= .9996f * handDamp;
            r.p.x += r.v.x * dt; r.p.y += r.v.y * dt;
            const float dist = std::sqrt(r.p.x * r.p.x + r.p.y * r.p.y);
            float load = 0, slap = 0;
            if (dist >= r.slack && dist > 0) {
                const float nx = r.p.x / dist, ny = r.p.y / dist;
                const float vn = r.v.x * nx + r.v.y * ny;
                if (vn > 0) {
                    if (vn > .012f) slap = vn;
                    // Real bounce only for clear impacts; resting contact stays at rest
                    // (otherwise the hand force would cause endless micro-bouncing).
                    const float bounce = (1 + (vn > .006f ? r.restitution * (1 - .7f * P) : 0.f)) * vn;
                    r.v.x -= bounce * nx; r.v.y -= bounce * ny;
                }
                r.p.x = nx * r.slack; r.p.y = ny * r.slack;
                load = std::max(0.f, axIn * nx + ayIn * ny); // pressing acceleration, m/s^2
                r.contactX = -nx; // contact point on the cylinder, seen from the axis
            }
            // Axial play against the end caps.
            r.vz += azIn * dt; r.vz *= .9996f; r.z += r.vz * dt;
            float endHit = 0;
            if (std::abs(r.z) > r.axialPlay) {
                const float side = r.z > 0 ? 1.f : -1.f, vn = side * r.vz;
                if (vn > 0) { if (vn > .012f) endHit = vn; r.vz -= (1 + (vn > .006f ? .25f : 0.f)) * vn * side; }
                r.z = side * r.axialPlay;
            }
            // The cylinder turns under the chain; friction drags the ring along,
            // the hand holds it back. The difference is the scraping speed.
            // Without a hand the loose chain mostly turns along (~20 % slip, soft rustle);
            // a hand on the chain holds it (~70-80 % slip, full scrape).
            const float drag = 60.f * std::min(1.f, (load + 3.f) / 25.f), hold = 3.f + 200.f * P;
            r.spin += dt * (drag * (omega - r.spin) - hold * r.spin);
            const float slip = (omega - r.spin) * .040f; // m/s at the cylinder surface
            r.ridgePhase += std::abs(slip) * dt / .00175f; // 72 ridges on a 40 mm radius
            r.ridgePhase -= std::floor(r.ridgePhase);
            const float ridge = .88f + .12f * std::cos(6.2831853f * r.ridgePhase); // 60 beads cross the ridges staggered: weak ripple only
            float scrapeTarget = 0;
            if (load > 0) { const float s = std::min(4.f, std::abs(slip) / .12f); scrapeTarget = s * std::sqrt(s) * (1.f / (1.f + .35f * s)) * std::sqrt(load / 30.f) * ridge; } // grows clearly with twist speed
            r.scrape += scrapeSmooth * (scrapeTarget - r.scrape);
            r.slap = r.slap * slapDecay + (1.6f * slap + 1.1f * endHit) * (1.f - .75f * P);

            // Click stream of this ring.
            const float amplitude = .8f * r.scrape + 2.2f * r.slap;
            scrapeSum += .8f * r.scrape; slapSum += 2.2f * r.slap;
            activity += amplitude + std::abs(r.v.x) + std::abs(r.v.y) + std::abs(r.vz);
            if (amplitude < 1e-6f) continue;
            const float density = std::clamp(1200.f + 14000.f * r.scrape + 40000.f * r.slap, 1200.f, .35f * fs);
            const float chance = density * dt;
            if (unit(next()) < chance) {
                const uint32_t h = next();
                const float a = amplitude * (.45f + .55f * unit(h)) / std::sqrt(chance) * ((h & 1) ? 1.f : -1.f);
                const float pan = std::clamp(.6f * r.contactX + .4f * r.axialPan, -1.f, 1.f);
                const float route = unit(hash(h)); // shared, left only or right only
                const float l = route < .3f ? (1 - .5f * pan) : (route < .65f ? 1.4f * (1 - .5f * pan) : 0);
                const float rr = route < .3f ? (1 + .5f * pan) : (route >= .65f ? 1.4f * (1 + .5f * pan) : 0);
                clickL += a * l; clickR += a * rr;
                const float impactShare = r.slap / (amplitude + 1e-9f);
                impactL += a * l * impactShare; impactR += a * rr * impactShare;
            }
        }
        strikeX = strikeY = strikeZ = 0;

        // Shell resonances driven by impact clicks (mono source, small level).
        const float impact = .5f * (impactL + impactR);
        float ring = 0;
        for (int m = 0; m < 3; ++m) {
            auto& s = modeState[m];
            const float y = modes[m].a1 * s.y1 + modes[m].a2 * s.y2 + impact;
            s.y2 = s.y1; s.y1 = flush(y); ring += y;
        }
        ring *= .045f;

        // Metallic tone: high-pass, presence peak around 10.5 kHz, pressure darkens the top.
        const float gain = .2f * current.volume * current.volume;
        float out[2] = {clickL + ring, clickR + ring};
        for (int ch = 0; ch < 2; ++ch) {
            Tone& t = tone[ch];
            const float hp = t.highpass.process(out[ch]);
            const float bright = hp + 1.6f * t.presence.process(hp);
            t.air = flush(airCoef * t.air + (1 - airCoef) * bright);
            out[ch] = gain * t.air;
        }
        meterScrape = std::max(meterScrape, scrapeSum); meterSlap = std::max(meterSlap, slapSum);
        quiet = activity < 2e-4f && std::abs(out[0]) + std::abs(out[1]) < 1e-6f;
        if (quiet) { for (auto& t : tone) t.reset(); for (auto& s : modeState) s = {}; }
        return {out[0], out[1]};
    }

    bool idle() const noexcept { return quiet; }

    // Peak scrape and slap activity since the last call (for the on-screen curves).
    void takeMeters(float& scrape, float& slap) noexcept { scrape = meterScrape; slap = meterSlap; meterScrape = meterSlap = 0; }

private:
    void updatePressureCoefficients(float P) noexcept {
        coefPressure = P;
        slapDecay = std::exp(-dt / (.004f + .022f * (1 - .7f * P)));         // beads rattle on after a slap; firmer grip: shorter
        airCoef = std::exp(-6.2831853f * std::min(.45f * fs, 17500.f - 4500.f * P) / fs); // and a darker top
    }

    struct Vec2 { float x = 0, y = 0; };
    struct Ring {
        Vec2 p{}, v{}; float z = 0, vz = 0, spin = 0, slack = 1e-3f, axialPlay = 5e-4f, restitution = .2f;
        float ridgePhase = 0, scrape = 0, slap = 0, axialPan = 0, contactX = 0;
    };
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void setHighpass(float fs, float hz, float q) noexcept {
            const float w = 6.2831853f * hz / fs, c = std::cos(w), alpha = std::sin(w) / (2 * q), n = 1 / (1 + alpha);
            b0 = (1 + c) * .5f * n; b1 = -(1 + c) * n; b2 = b0; a1 = -2 * c * n; a2 = (1 - alpha) * n; z1 = z2 = 0;
        }
        void setBandpass(float fs, float hz, float q) noexcept {
            const float w = 6.2831853f * hz / fs, c = std::cos(w), alpha = std::sin(w) / (2 * q), n = 1 / (1 + alpha);
            b0 = alpha * n; b1 = 0; b2 = -alpha * n; a1 = -2 * c * n; a2 = (1 - alpha) * n; z1 = z2 = 0;
        }
        float process(float x) noexcept { const float y = b0 * x + z1; z1 = flush(b1 * x - a1 * y + z2); z2 = flush(b2 * x - a2 * y); return y; }
    };
    struct Tone { Biquad highpass, presence; float air = 0; void reset() noexcept { highpass.z1 = highpass.z2 = presence.z1 = presence.z2 = air = 0; } };
    struct Mode { float a1 = 0, a2 = 0; };
    struct ModeState { float y1 = 0, y2 = 0; };
    struct Inputs { float ax = 0, ay = 0, az = 0, twist = 0; };
    struct Levels { float pressure = .3f, volume = .7f; };

    std::array<Ring, Rings> rings{};
    std::array<Mode, 3> modes{}; std::array<ModeState, 3> modeState{};
    std::array<Tone, 2> tone{};
    Inputs smoothed{}; Levels current{};
    float fs = 48000, dt = 1.f / 48000, inputSmooth = 0, controlSmooth = 0, scrapeSmooth = 0;
    float strikeX = 0, strikeY = 0, strikeZ = 0, coefPressure = -1, slapDecay = 0, airCoef = 0, meterScrape = 0, meterSlap = 0;
    uint32_t noise = 1; bool ready = false, quiet = false;

    static float clean(float x, float limit) noexcept { return std::isfinite(x) ? std::clamp(x, -limit, limit) : 0.f; }
    static float flush(float x) noexcept { return std::abs(x) < 1e-15f ? 0.f : x; }
    static uint32_t hash(uint32_t h) noexcept { h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16; return h; }
    static float unit(uint32_t h) noexcept { return float(h >> 8) * (1.f / 16777216.f); }
    uint32_t next() noexcept { noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5; return noise; }
};

} // namespace cabasa
