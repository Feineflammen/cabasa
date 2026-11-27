#pragma once
#include "dsp/CabasaLite.h"
#include "dsp/EggShaker.h"
#include "dsp/RainStick.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#if defined(__SSE__) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

// Flush denormals to zero while rendering (decaying filter states would
// otherwise slow the CPU down dramatically on some cores).
struct ScopedFlushDenormals {
#if defined(__aarch64__)
    uint64_t old = 0;
    ScopedFlushDenormals() noexcept { asm volatile("mrs %0, fpcr" : "=r"(old)); const uint64_t fz = old | (uint64_t(1) << 24); asm volatile("msr fpcr, %0" ::"r"(fz)); }
    ~ScopedFlushDenormals() { asm volatile("msr fpcr, %0" ::"r"(old)); }
#elif defined(__SSE__) || defined(__x86_64__)
    unsigned old = 0;
    ScopedFlushDenormals() noexcept { old = _mm_getcsr(); _mm_setcsr(old | 0x8040u); }
    ~ScopedFlushDenormals() { _mm_setcsr(old); }
#endif
};

// Phone sensors in device coordinates. Linear acceleration (a*, no gravity),
// gravity as read by the accelerometer (g*, points up), gyroscope around the
// long phone axis. The long phone axis (device Y) is the instrument's axis.
struct MobileInput { float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0, gyroY = 0, pressure = .3f, sensitivity = 1.f, volume = .7f; };

enum Instrument { Cabasa = 0, Egg = 1, Rain = 2, InstrumentCount = 3 };

class MobileDsp {
public:
    static constexpr float deadZone = 3.f; // m/s^2
    static float twistGate(float gyro) noexcept { const float q = gyro / 4.f; return 1.f / (1.f + q * q); }

    bool prepare(double fs) noexcept {
        ready = synth.prepare(fs) && egg.prepare(fs) && rain.prepare(fs);
        fadeStep = 1.f / (.015f * float(fs)); fade = 1; active = requested = Cabasa;
        return ready;
    }

    // Switch instruments with a 15 ms fade out and in.
    void setInstrument(int id) noexcept { if (id >= 0 && id < InstrumentCount) requested = id; }
    int instrument() const noexcept { return active; }

    void strike(float velocity) noexcept {
        if (!ready) return;
        if (active == Egg) { egg.strike(velocity); return; }
        if (active == Rain) { rain.strike(velocity); return; }
        strikes = (strikes + 1) % 8;
        synth.strike(velocity, 1.9f + .55f * strikes); // vary the hit direction a little
    }

    static cabasa::Controls controls(const MobileInput& m) noexcept {
        cabasa::Controls c;
        // Soft dead zone: twisting the phone leaks a few m/s^2 of gravity into the
        // "linear" acceleration (sensor fusion lag) and would rattle a loose chain.
        const float mag = std::sqrt(m.ax * m.ax + m.ay * m.ay + m.az * m.az);
        // While the phone is twisted, the hand's own jolts (measured up to ~10 m/s^2)
        // must not rattle the chain: a twisted cabasa scrapes, it does not clack.
        const float keep = (mag > deadZone ? (mag - deadZone) / mag : 0.f) * twistGate(m.gyroY);
        c.ax = m.ax * keep * m.sensitivity;
        c.ay = -m.az * keep * m.sensitivity;
        c.az = m.ay * keep * m.sensitivity;
        c.twist = m.gyroY * m.sensitivity; // twisting the phone turns the cylinder under the hand
        c.pressure = m.pressure;
        c.volume = m.volume;
        return c;
    }

    // Egg and rain stick feel the phone as it is: linear acceleration plus gravity.
    static cabasa::Controls deviceControls(const MobileInput& m) noexcept {
        cabasa::Controls c;
        c.ax = m.ax * m.sensitivity; c.ay = m.ay * m.sensitivity; c.az = m.az * m.sensitivity;
        c.gx = m.gx; c.gy = m.gy; c.gz = m.gz;
        c.twist = m.gyroY; c.pressure = m.pressure; c.volume = m.volume;
        return c;
    }

    void render(float* out, int frames, int channels, const MobileInput& m) noexcept {
        ScopedFlushDenormals noDenormals;
        const auto c = controls(m), d = deviceControls(m);
        for (int i = 0; i < frames; ++i) {
            if (requested != active) { fade -= fadeStep; if (fade <= 0) { fade = 0; active = requested; } }
            else if (fade < 1) fade = std::min(1.f, fade + fadeStep);
            cabasa::Stereo f{};
            if (ready) f = active == Egg ? egg.process(d) : active == Rain ? rain.process(d) : synth.process(c);
            const float l = limit(fade * f.left), r = limit(fade * f.right);
            if (channels == 1) out[i] = .5f * (l + r);
            else { out[2 * i] = l; out[2 * i + 1] = r; }
        }
    }

    bool idle() const noexcept { return active == Egg ? egg.idle() : active == Rain ? rain.idle() : synth.idle(); }
    // Two activities and a signed motion signal of the active instrument, maxima since last call:
    // cabasa: scrape, clack, twist (rad/s) · egg: rolling, impacts, strongest acceleration (m/s^2) ·
    // rain stick: pebbles moving, pebbles landing, acceleration along the tube (m/s^2)
    void takeMeters(float& a, float& b, float& motion, const MobileInput& m) noexcept {
        if (active == Egg) { egg.takeMeters(a, b, motion); return; }
        if (active == Rain) { rain.takeMeters(a, b, motion); return; }
        synth.takeMeters(a, b); motion = controls(m).twist;
    }

    // Linear up to 0.5, then a soft knee that never exceeds 0.95.
    static float limit(float x) noexcept {
        const float a = std::abs(x);
        if (a <= .5f) return x;
        const float y = .5f + .45f * std::tanh((a - .5f) / .45f);
        return x < 0 ? -y : y;
    }

private:
    cabasa::CabasaLite synth{};
    cabasa::EggShaker egg{};
    cabasa::RainStick rain{};
    bool ready = false;
    int strikes = 0, active = Cabasa, requested = Cabasa;
    float fade = 1, fadeStep = .001f;
};
