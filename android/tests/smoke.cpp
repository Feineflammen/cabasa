// Host smoke test for the Android DSP layer.
// Build: c++ -std=c++17 -O2 -Iapp/src/main/cpp tests/smoke.cpp -o smoke && ./smoke
#include "MobileDsp.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

static int fail(const char* what) { std::printf("FAIL: %s\n", what); return 1; }

int main() {
    const int fs = 48000, block = 192;
    std::vector<float> out(2 * block);

    // 1. Axis mapping.
    MobileInput m; m.ax = 6; m.ay = 0; m.az = 8; m.gyroY = 5; m.sensitivity = 2; // |a| = 10 m/s^2
    const auto c = MobileDsp::controls(m);
    const float keep = (10.f - MobileDsp::deadZone) / 10.f * MobileDsp::twistGate(5);
    auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };
    if (!near(c.ax, 12 * keep) || !near(c.ay, -16 * keep) || !near(c.az, 0) || c.twist != 10) return fail("axis mapping");
    MobileInput small; small.ax = 2; small.az = 2; // below the dead zone
    const auto q = MobileDsp::controls(small);
    if (q.ax != 0 || q.ay != 0 || q.az != 0) return fail("dead zone");

    // 2. Lying still: exactly silent, and nearly free.
    MobileDsp d; if (!d.prepare(fs)) return fail("prepare");
    MobileInput rest; rest.ax = .03f; rest.az = -.02f;
    for (int b = 0; b < fs / block; ++b) { d.render(out.data(), block, 2, rest); for (float x : out) if (x != 0) return fail("silence at rest"); }
    if (!d.idle()) return fail("idle at rest");

    // 3. Twisting and shaking: finite, audible, limited; measure load.
    double energy = 0; float peak = 0; double busy = 0;
    for (int b = 0; b < 3 * fs / block; ++b) {
        const float t = float(b * block) / fs;
        MobileInput p; p.gyroY = 8 * std::sin(6.2831853f * 2.5f * t); p.ax = 12 * std::sin(6.2831853f * 4 * t);
        if (b == 200) d.strike(.7f);
        const auto t0 = std::chrono::steady_clock::now();
        d.render(out.data(), block, 2, p);
        busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        for (float x : out) { if (!std::isfinite(x) || std::abs(x) > .951f) return fail("finite and limited"); energy += x * x; peak = std::max(peak, std::abs(x)); }
    }
    const double rms = std::sqrt(energy / (3.0 * fs * 2));
    if (rms < 1e-3) return fail("audible when played");

    // 4. Strike alone is audible.
    MobileDsp s; s.prepare(fs); s.strike(.7f); double hitEnergy = 0;
    for (int b = 0; b < 50; ++b) { s.render(out.data(), block, 2, MobileInput{}); for (float x : out) hitEnergy += x * x; }
    if (hitEnergy < 1e-3) return fail("strike audible");

    // 5. Volume 0 fades to silence; mono output works.
    MobileInput mute; mute.gyroY = 8; mute.volume = 0;
    for (int b = 0; b < 100; ++b) d.render(out.data(), block, 1, mute);
    for (int i = 0; i < block; ++i) if (std::abs(out[i]) > 1e-5f) return fail("volume fade");

    // 6. Egg shaker and rain stick: silent at rest (upright, gravity only), audible when played.
    for (int id : {int(Egg), int(Rain)}) {
        MobileDsp e; e.prepare(fs); e.setInstrument(id);
        MobileInput still; still.gy = 9.81f; still.pressure = 0;
        for (int b = 0; b < fs / block; ++b) { e.render(out.data(), block, 2, still); for (float x : out) if (x != 0) return fail(id == Egg ? "egg silent at rest" : "rain silent at rest"); }
        double played = 0;
        for (int b = 0; b < 2 * fs / block; ++b) {
            const float t = float(b * block) / fs; MobileInput p = still;
            if (id == Egg) p.ax = 25 * std::sin(6.2831853f * 5 * t);
            else { const float a = std::min(1.f, t / .4f) * 3.14159265f; p.gy = 9.81f * std::cos(a); p.gz = 9.81f * std::sin(a); } // turn over
            e.render(out.data(), block, 2, p);
            for (float x : out) { if (!std::isfinite(x) || std::abs(x) > .951f) return fail("egg/rain finite and limited"); played += x * x; }
        }
        if (std::sqrt(played / (2.0 * fs * 2)) < 1e-3) return fail(id == Egg ? "egg audible" : "rain audible");
        if (id == Rain) { // the rain runs out on its own
            MobileInput over = still; over.gy = -9.81f; bool silent = false;
            for (int b = 0; b < 20 * fs / block && !silent; ++b) { e.render(out.data(), block, 2, over); silent = e.idle(); }
            if (!silent) return fail("rain ends within 20 s");
        }
    }

    // 7. Switching instruments (15 ms fade) completes and stays finite.
    MobileDsp sw; sw.prepare(fs); MobileInput play; play.gyroY = 8; play.pressure = .5f;
    for (int b = 0; b < 400; ++b) { if (b == 200) sw.setInstrument(Egg); sw.render(out.data(), block, 1, play); for (int i = 0; i < block; ++i) if (!std::isfinite(out[i])) return fail("switch finite"); }
    if (sw.instrument() != Egg) return fail("instrument switch");

    std::printf("PASS egg + rain stick (silent at rest, audible, rain runs out), instrument switch; ");
    std::printf("PASS mapping, dead zone, twist gate, silence at rest, played output (RMS %.1f dBFS, peak %.2f), strike, volume fade, mono; load %.2f %%\n",
                20 * std::log10(rms), peak, 100 * busy / 3);
    return 0;
}
