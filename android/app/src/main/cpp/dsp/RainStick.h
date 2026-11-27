#pragma once
// RainStick: a 90 cm tube with pins inside, filled with seeds.
//
// About 120 seeds in 64 parcels. When the tube is turned over, the parcels
// slip out of the pile one after another (every ~70 ms) and fall through the
// pins at a terminal speed (~20 cm/s at vertical, each parcel 0.6-1.4x): the
// rain swells, trickles and runs out over roughly 8 s, at most ~1500 seed hits
// per second. Each hit is a short rounded tick of a seed on a wooden pin (two
// short resonances), so single seeds stay audible as drops. Earlier versions
// had 4500-20000 hits per second and crackled like a Geiger counter in a
// contaminated basement or rushed like a monsoon. Seeds landing on the pile
// patter a little; a hand on the tube (pressure) damps it.
//
// Uses Controls: ay (linear acceleration along the tube = device Y), gx, gy, gz
// (gravity reading, device frame), pressure, volume.
// Tuning is by plausibility (rain lasting several seconds after turning the
// tube over, broad soft clicks), not measured against a reference recording.
#include "Common.h"

namespace cabasa {

class RainStick {
public:
    static constexpr int Parcels = 64, Groups = 8, ControlEvery = 16;

    bool prepare(double sampleRate) noexcept {
        if (!std::isfinite(sampleRate) || sampleRate < 22050 || sampleRate > 192000) return false;
        fs = float(sampleRate); dt = 1.f / fs; dtc = ControlEvery * dt;
        inputSmooth = 1 - std::exp(-1 / (fs * .01f));
        controlSmooth = 1 - std::exp(-1 / (fs * .010f));
        uint32_t seed = 0x7a11u;
        for (int k = 0; k < Parcels; ++k) { seed = dsp::hash(seed + uint32_t(k) * 0x9e3779b9u); factor[k] = .6f + .8f * dsp::unit(seed); position[k] = 0; }
        for (auto& t : tone) { t.highpass.highpass(fs, 700.f, .70710678f); t.presence.bandpass(fs, std::min(4200.f, .42f * fs), .7f); t.tickLow.set(fs, 3100.f, .0016f); t.tickHigh.set(fs, 5300.f, .0010f); t.air = 0; }
        const float hz[2] = {850.f, 2100.f}, tau[2] = {.005f, .003f};
        for (int m = 0; m < 2; ++m) { modeHz[m] = hz[m]; modeTau[m] = tau[m]; modes[m].set(fs, hz[m], tau[m]); }
        in = {}; level = {}; rng = {}; counter = 0; settled = false; quiet = false; knock = 0; shake = 0; coefPressure = -1;
        for (int g = 0; g < Groups; ++g) { rate[g] = 0; landing[g] = 0; }
        ready = true;
        return true;
    }

    void strike(float velocity) noexcept { if (std::isfinite(velocity)) knock += std::clamp(velocity, 0.f, 1.f); }

    Stereo process(const Controls& c) noexcept {
        if (!ready) return {};
        in.ay += inputSmooth * (dsp::clean(c.ay, 150) - in.ay);
        in.gy += inputSmooth * (dsp::clean(c.gy, 20) - in.gy);
        level.pressure += controlSmooth * (std::clamp(dsp::clean(c.pressure, 1), 0.f, 1.f) - level.pressure);
        level.volume += controlSmooth * (std::clamp(dsp::clean(c.volume, 1), 0.f, 1.f) - level.volume);
        const float P = level.pressure;
        if (std::abs(P - coefPressure) > .002f) updatePressure(P);
        if (!settled) settle(c);
        if (++counter >= ControlEvery) { counter = 0; updateFlow(); }

        // Per sample: clicks of the pebbles passing pins (and landing), per stereo group.
        float left = 0, right = 0, total = 0;
        const float knockNow = knock; knock = 0;
        for (int g = 0; g < Groups; ++g) {
            const float pan = 2.f * g / (Groups - 1) - 1;
            total += emit(rate[g], .42f * speedLoud, pan, left, right);
            total += emit(landing[g], .3f, pan, left, right);
        }
        meterA = std::max(meterA, flowMeter); meterB = std::max(meterB, landMeter);
        if (std::abs(along) > std::abs(meterMotion)) meterMotion = along;

        float body = 0; const float drive = .5f * (left + right) + 1.5f * knockNow;
        for (auto& m : modes) body += m.process(drive);
        body *= .004f;
        const float gain = .9f * level.volume * level.volume * (1 - .3f * P);
        float out[2] = {left + body, right + body};
        for (int ch = 0; ch < 2; ++ch) {
            Tone& t = tone[ch];
            const float tick = out[ch] + .06f * t.tickLow.process(out[ch]) + .05f * t.tickHigh.process(out[ch]); // seed on a pin
            const float hp = t.highpass.process(tick);
            const float warm = hp + .6f * t.presence.process(hp);
            t.air = dsp::flush(airCoef * t.air + (1 - airCoef) * warm);
            out[ch] = gain * t.air;
        }
        if (knockNow > 0) shake += .6f * knockNow;
        quiet = total == 0 && flowMeter < 1e-4f && std::abs(out[0]) + std::abs(out[1]) < 1e-6f;
        if (quiet) { for (auto& t : tone) { t.highpass.reset(); t.presence.reset(); t.tickLow.reset(); t.tickHigh.reset(); t.air = 0; } for (auto& m : modes) m.reset(); return {}; }
        return {out[0], out[1]};
    }

    bool idle() const noexcept { return quiet; }
    // activity A (pebbles moving), activity B (pebbles landing), motion = acceleration along the tube (m/s^2)
    void takeMeters(float& a, float& b, float& motion) noexcept { a = meterA; b = meterB; motion = meterMotion; meterA = meterB = meterMotion = 0; }

private:
    struct Tone { dsp::Biquad highpass, presence; dsp::Mode tickLow, tickHigh; float air = 0; };
    struct Inputs { float ay = 0, gy = 0; };
    struct Levels { float pressure = 0, volume = .7f; };
    static constexpr float Length = .9f, PinSpacing = .01f, Pebbles = 120.f, TerminalSpeed = .2f, ReleaseInterval = .07f;

    // One click per pebble passing a pin; rate in clicks/s, size varies a lot.
    float emit(float clicksPerSecond, float size, float pan, float& left, float& right) noexcept {
        const float chance = std::min(.4f, clicksPerSecond * dt);
        if (chance <= 0 || rng.uniform() >= chance) return chance;
        const uint32_t h = rng.next();
        const float u = dsp::unit(h), a = size * (.5f + .5f * u * u) * ((h & 1) ? 1.f : -1.f); // similar small seeds
        const float route = dsp::unit(dsp::hash(h));
        const float l = route < .35f ? (1 - .5f * pan) : (route < .675f ? 1.4f * (1 - .5f * pan) : 0.f);
        const float r = route < .35f ? (1 + .5f * pan) : (route >= .675f ? 1.4f * (1 + .5f * pan) : 0.f);
        left += a * l; right += a * r;
        return chance;
    }

    void updateFlow() noexcept {
        // Acceleration of the pebbles along the tube toward its top end (device +Y).
        along = -(in.gy + in.ay);
        const float magnitude = std::abs(along), friction = 1.5f; // nearly horizontal: pebbles stay put
        const float speed = magnitude > friction ? TerminalSpeed * std::min(1.6f, std::sqrt((magnitude - friction) / 9.81f)) : 0.f;
        const int dir = along > 0 ? 1 : -1;
        speedLoud = std::sqrt(std::min(1.6f, magnitude / 9.81f)) + .4f * std::min(2.f, shake);
        for (int g = 0; g < Groups; ++g) { rate[g] = 0; landing[g] = 0; }
        // Shaking along the tube (or a knock) makes all pebbles jump and click.
        const float jolt = std::max(0.f, std::abs(in.ay) - 6.f) / 10.f + shake;
        shake *= .97f;
        const float perParcel = Pebbles / Parcels;
        // Turned over: the parcels leave the pile one after another.
        if (speed > 0 && dir != lastDir) {
            lastDir = dir; int queue = 0; const float pile = dir > 0 ? 0.f : 1.f;
            for (int k = 0; k < Parcels; ++k) wait[k] = position[k] == pile ? (queue++) * ReleaseInterval + .03f * rng.uniform() : 0.f;
        }
        float flowRate = 0, landRate = 0;
        for (int k = 0; k < Parcels; ++k) {
            const int g = std::min(Groups - 1, int(position[k] * Groups));
            if (jolt > 0) rate[g] += perParcel * 25.f * jolt;
            if (speed <= 0) continue;
            if (wait[k] > 0) { wait[k] -= dtc; continue; }   // still held in the pile
            const float target = dir > 0 ? 1.f : 0.f;
            if (position[k] == target) continue;           // resting on the pile at the lower end
            const float v = speed * factor[k] * (.8f + .4f * rng.uniform());
            const float next = position[k] + float(dir) * v * dtc / Length;
            const bool lands = dir > 0 ? next >= 1.f : next <= 0.f;
            position[k] = lands ? target : next;
            const float clicks = perParcel * v / PinSpacing;
            rate[g] += clicks; flowRate += clicks;
            if (lands) { const float arrive = perParcel / .08f; landing[g] += arrive; landRate += arrive; } // parcel lands over ~80 ms
        }
        flowMeter = flowRate / 1500.f; landMeter = landRate / 1500.f;
    }

    // Start with all pebbles resting at the lower end, so starting is silent.
    void settle(const Controls& c) noexcept {
        if (!(std::abs(c.gx) + std::abs(c.gy) + std::abs(c.gz) > 1)) return;
        for (auto& p : position) p = c.gy >= 0 ? 0.f : 1.f;
        for (auto& w : wait) w = 0;
        lastDir = c.gy >= 0 ? -1 : 1; // resting toward the lower end
        in.gy = c.gy; settled = true;
    }
    void updatePressure(float P) noexcept {
        coefPressure = P;
        airCoef = std::exp(-6.2831853f * std::min(.45f * fs, 9000.f - 4500.f * P) / fs); // soft seeds, no sharp ticks
        for (int m = 0; m < 2; ++m) modes[m].set(fs, modeHz[m], modeTau[m] * (1 - .6f * P));
    }

    float position[Parcels]{}, factor[Parcels]{}, wait[Parcels]{}, rate[Groups]{}, landing[Groups]{};
    int lastDir = -1;
    std::array<Tone, 2> tone{};
    std::array<dsp::Mode, 2> modes{};
    float modeHz[2]{}, modeTau[2]{};
    dsp::Random rng{};
    Inputs in{}; Levels level{};
    float fs = 48000, dt = 1.f / 48000, dtc = 16.f / 48000, inputSmooth = 0, controlSmooth = 0, airCoef = 0, coefPressure = -1;
    float along = 0, speedLoud = 0, shake = 0, knock = 0, flowMeter = 0, landMeter = 0, meterA = 0, meterB = 0, meterMotion = 0;
    int counter = 0; bool ready = false, quiet = false, settled = false;
};

} // namespace cabasa
