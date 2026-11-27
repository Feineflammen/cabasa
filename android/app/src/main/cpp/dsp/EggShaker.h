#pragma once
// EggShaker: plastic egg shaker filled with fine granulate.
//
// The fill is simulated as four grain clouds inside an ellipsoidal shell
// (38 x 26 x 26 mm inside). Each cloud is moved by the phone's acceleration and
// by gravity, hits the shell (dense bursts of grain impacts), rolls along the
// wall when pressed against it (soft hiss) and rattles gently in flight.
// Contacts become very dense click streams (thousands of fine grains, no single
// "balls") through a bright plastic-shell filter. Impact loudness grows with
// (speed - 0.25 m/s)^1.5, so gentle motions stay soft and hard shakes get loud;
// slow tilting does not make the grains hiss.
// A hand cupped around the egg (pressure) damps the shell and the highs.
//
// Uses Controls: ax, ay, az (linear acceleration, device frame) and gx, gy, gz
// (gravity reading, device frame), pressure, volume. Long egg axis = device Y.
// Tuning is by ear and plausibility (bright, dense "chk" at reversals), not
// measured against a reference recording.
#include "Common.h"

namespace cabasa {

class EggShaker {
public:
    static constexpr int Clouds = 4;

    bool prepare(double sampleRate) noexcept {
        if (!std::isfinite(sampleRate) || sampleRate < 22050 || sampleRate > 192000) return false;
        fs = float(sampleRate); dt = 1.f / fs;
        inputSmooth = 1 - std::exp(-1 / (fs * .004f));
        controlSmooth = 1 - std::exp(-1 / (fs * .010f));
        rollSmooth = 1 - std::exp(-1 / (fs * .002f));
        impactDecay = std::exp(-dt / .012f); // the grains of a cloud arrive spread over ~10-20 ms
        uint32_t seed = 0x51ed27u;
        for (int i = 0; i < Clouds; ++i) {
            Cloud& c = clouds[i]; c = {};
            seed = dsp::hash(seed + 0x9e3779b9u * uint32_t(i + 1));
            c.restitution = .14f + .16f * dsp::unit(seed);
            c.shrink = .86f + .12f * dsp::unit(dsp::hash(seed + 3)); // grain size: effective room in the shell
            c.drag = .9990f + .0008f * dsp::unit(dsp::hash(seed + 5));
        }
        for (auto& t : tone) { t.highpass.highpass(fs, 3000.f, .70710678f); t.presence.bandpass(fs, std::min(8000.f, .42f * fs), .8f); t.air = 0; }
        const float hz[3] = {5800.f, 7900.f, 10400.f}, tau[3] = {.0006f, .0005f, .0004f}; // thin plastic: high, barely ringing
        for (int m = 0; m < 3; ++m) { modeHz[m] = hz[m]; modeTau[m] = tau[m]; modes[m].set(fs, hz[m], tau[m]); }
        in = {}; level = {}; rng = {}; settled = false; quiet = false; tap = 0; coefPressure = -1;
        ready = true;
        return true;
    }

    void strike(float velocity) noexcept { if (std::isfinite(velocity)) tap += std::clamp(velocity, 0.f, 1.f); }

    Stereo process(const Controls& c) noexcept {
        if (!ready) return {};
        in.ax += inputSmooth * (dsp::clean(c.ax, 150) - in.ax); in.ay += inputSmooth * (dsp::clean(c.ay, 150) - in.ay); in.az += inputSmooth * (dsp::clean(c.az, 150) - in.az);
        in.gx += inputSmooth * (dsp::clean(c.gx, 20) - in.gx); in.gy += inputSmooth * (dsp::clean(c.gy, 20) - in.gy); in.gz += inputSmooth * (dsp::clean(c.gz, 20) - in.gz);
        level.pressure += controlSmooth * (std::clamp(dsp::clean(c.pressure, 1), 0.f, 1.f) - level.pressure);
        level.volume += controlSmooth * (std::clamp(dsp::clean(c.volume, 1), 0.f, 1.f) - level.volume);
        const float P = level.pressure;
        if (std::abs(P - coefPressure) > .002f) updatePressure(P);
        if (!settled) settle(c);

        // Acceleration of the grains relative to the shell.
        const float accX = -(in.ax + in.gx), accY = -(in.ay + in.gy), accZ = -(in.az + in.gz);
        float clickL = 0, clickR = 0, impactL = 0, impactR = 0, activity = 0, sumRoll = 0, sumImpact = 0;
        const float tapNow = tap; tap = 0;
        for (Cloud& k : clouds) {
            if (tapNow > 0) {
                const float j = .7f * tapNow;
                k.vx += j * (rng.uniform() - .5f); k.vy += j * (rng.uniform() - .5f); k.vz += j * (rng.uniform() - .5f);
                k.impact += .5f * tapNow;
            }
            k.vx = (k.vx + accX * dt) * k.drag; k.vy = (k.vy + accY * dt) * k.drag; k.vz = (k.vz + accZ * dt) * k.drag;
            k.x += k.vx * dt; k.y += k.vy * dt; k.z += k.vz * dt;
            const float rx = Rx * k.shrink, ry = Ry * k.shrink, rz = Rx * k.shrink;
            const float f = sq(k.x / rx) + sq(k.y / ry) + sq(k.z / rz);
            float impact = 0, rolling = 0, flight = 0;
            if (f > 1) {
                const float s = 1 / std::sqrt(f); k.x *= s; k.y *= s; k.z *= s;
                float nx = k.x / (rx * rx), ny = k.y / (ry * ry), nz = k.z / (rz * rz);
                const float nl = std::sqrt(nx * nx + ny * ny + nz * nz); nx /= nl; ny /= nl; nz /= nl;
                const float vn = k.vx * nx + k.vy * ny + k.vz * nz;
                if (vn > 0) {
                    if (vn > .25f) { const float e = vn - .25f; impact = e * std::sqrt(e); } // gentle motions stay soft, hard shakes get loud
                    const float bounce = (1 + (vn > .02f ? k.restitution : 0.f)) * vn;
                    k.vx -= bounce * nx; k.vy -= bounce * ny; k.vz -= bounce * nz;
                }
                // Grains pressed against the wall roll and slide: hiss, and friction slows them.
                const float load = std::max(0.f, accX * nx + accY * ny + accZ * nz);
                const float vdotn = k.vx * nx + k.vy * ny + k.vz * nz;
                const float tx = k.vx - vdotn * nx, ty = k.vy - vdotn * ny, tz = k.vz - vdotn * nz;
                const float vt = std::sqrt(tx * tx + ty * ty + tz * tz);
                rolling = std::max(0.f, vt - .12f) * std::min(1.f, load / 10.f); // slow tilting: no hiss
                const float friction = std::min(1.f, dt * (6.f + .4f * load));
                k.vx -= tx * friction; k.vy -= ty * friction; k.vz -= tz * friction;
                k.pan = std::clamp(k.x / Rx, -1.f, 1.f);
            } else {
                flight = std::sqrt(k.vx * k.vx + k.vy * k.vy + k.vz * k.vz); // loose grains bump into each other
            }
            k.impact = k.impact * impactDecay + .6f * impact * (1 - .5f * P);
            k.roll += rollSmooth * (rolling - k.roll);
            const float rollA = .35f * k.roll, flightA = .008f * flight;
            const float amplitude = k.impact + rollA + flightA;
            sumRoll += rollA + flightA; sumImpact += k.impact;
            activity += amplitude + std::abs(k.vx) + std::abs(k.vy) + std::abs(k.vz);
            const float density = 3000.f + 200000.f * k.impact + 30000.f * k.roll + 8000.f * flight; // fine granulate: very many tiny hits
            const float beforeL = clickL, beforeR = clickR;
            clicks.emit(rng, amplitude, density, dt, .7f * k.pan, .3f, clickL, clickR);
            const float share = k.impact / (amplitude + 1e-9f);
            impactL += (clickL - beforeL) * share; impactR += (clickR - beforeR) * share;
        }
        meterA = std::max(meterA, sumRoll); meterB = std::max(meterB, sumImpact);
        const float mx = in.ax, my = in.ay, mz = in.az; // strongest linear component, signed
        const float motion = std::abs(mx) >= std::abs(my) && std::abs(mx) >= std::abs(mz) ? mx : (std::abs(my) >= std::abs(mz) ? my : mz);
        if (std::abs(motion) > std::abs(meterMotion)) meterMotion = motion;

        float shell = 0; const float impact = .5f * (impactL + impactR);
        for (auto& m : modes) shell += m.process(impact);
        shell *= .015f;
        const float gain = 1.6f * level.volume * level.volume * (1 - .3f * P);
        float out[2] = {clickL + shell, clickR + shell};
        for (int ch = 0; ch < 2; ++ch) {
            Tone& t = tone[ch];
            const float hp = t.highpass.process(out[ch]);
            const float bright = hp + (1.3f - 1.1f * level.pressure) * t.presence.process(hp);
            t.air = dsp::flush(airCoef * t.air + (1 - airCoef) * bright);
            out[ch] = gain * t.air;
        }
        quiet = activity < 1e-4f && std::abs(out[0]) + std::abs(out[1]) < 1e-6f;
        if (quiet) { for (auto& t : tone) { t.highpass.reset(); t.presence.reset(); t.air = 0; } for (auto& m : modes) m.reset(); return {}; }
        return {out[0], out[1]};
    }

    bool idle() const noexcept { return quiet; }
    // activity A (rolling / rattling), activity B (impacts), motion signal (m/s^2), maxima since last call
    void takeMeters(float& a, float& b, float& motion) noexcept { a = meterA; b = meterB; motion = meterMotion; meterA = meterB = meterMotion = 0; }

private:
    struct Cloud { float x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, impact = 0, roll = 0, pan = 0, restitution = .2f, shrink = 1, drag = .9995f; };
    struct Tone { dsp::Biquad highpass, presence; float air = 0; };
    struct Inputs { float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0; };
    struct Levels { float pressure = 0, volume = .7f; };
    static constexpr float Rx = .013f, Ry = .019f; // inner half axes of the shell, m
    static float sq(float x) noexcept { return x * x; }

    // Start with the grains resting at the bottom of the shell, so starting is silent.
    void settle(const Controls& c) noexcept {
        const float g = std::sqrt(c.gx * c.gx + c.gy * c.gy + c.gz * c.gz);
        if (!(g > 1)) return;
        const float dx = -c.gx / g, dy = -c.gy / g, dz = -c.gz / g;
        for (Cloud& k : clouds) {
            const float rx = Rx * k.shrink, ry = Ry * k.shrink;
            const float t = 1 / std::sqrt(sq(dx / rx) + sq(dy / ry) + sq(dz / rx));
            k.x = dx * t; k.y = dy * t; k.z = dz * t; k.vx = k.vy = k.vz = 0;
        }
        in.gx = c.gx; in.gy = c.gy; in.gz = c.gz; settled = true;
    }
    void updatePressure(float P) noexcept {
        coefPressure = P;
        airCoef = std::exp(-6.2831853f * std::min(.45f * fs, 15000.f - 11500.f * P) / fs); // cupped hand: darker
        for (int m = 0; m < 3; ++m) modes[m].set(fs, modeHz[m], modeTau[m] * (1 - .6f * P));  // and a damped shell
    }

    std::array<Cloud, Clouds> clouds{};
    std::array<Tone, 2> tone{};
    std::array<dsp::Mode, 3> modes{};
    float modeHz[3]{}, modeTau[3]{};
    dsp::Random rng{}; dsp::ClickStream clicks{};
    Inputs in{}; Levels level{};
    float fs = 48000, dt = 1.f / 48000, inputSmooth = 0, controlSmooth = 0, rollSmooth = 0, impactDecay = 0, airCoef = 0, coefPressure = -1, tap = 0;
    float meterA = 0, meterB = 0, meterMotion = 0;
    bool ready = false, quiet = false, settled = false;
};

} // namespace cabasa
