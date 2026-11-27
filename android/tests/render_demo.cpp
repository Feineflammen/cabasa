// Offline renderer for listening tests and measurements of CabasaLite.
// Build: c++ -std=c++17 -O2 -Iapp/src/main/cpp tests/render_demo.cpp -o render_demo
// Usage: ./render_demo <twist|phone|loose|shake|strike|mixed|rest> out.wav [seconds]
// Prints the realtime load (CPU time per second of audio).
#include "dsp/CabasaLite.h"
#include "dsp/EggShaker.h"
#include "dsp/RainStick.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static void put16(FILE* f, uint16_t v) { std::fputc(v & 255, f); std::fputc(v >> 8, f); }
static void put32(FILE* f, uint32_t v) { put16(f, v & 65535); put16(f, v >> 16); }
static float bump(float t, float start, float length) { const float u = (t - start) / length; return u > 0 && u < 1 ? std::sin(3.14159265f * u) : 0.f; }

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: render_demo <twist|phone|loose|shake|strike|mixed|rest> out.wav [seconds]\n"); return 1; }
    const std::string mode = argv[1];
    const int fs = 48000; const float seconds = argc > 3 ? std::stof(argv[3]) : 4.5f; const int n = int(fs * seconds);
    cabasa::CabasaLite engine; if (!engine.prepare(fs)) return 2;
    cabasa::EggShaker egg; egg.prepare(fs);
    cabasa::RainStick rain; rain.prepare(fs);
    const bool isEgg = mode.rfind("egg", 0) == 0, isRain = mode.rfind("rain", 0) == 0;
    cabasa::Controls c; std::vector<int16_t> pcm(2 * size_t(n));
    // Rhythm of the reference recording: eighth + two sixteenths in 2/4, ~100 bpm.
    const float beat = .6f, strokes[3] = {0.f, .3f, .45f};
    int strokeCount = 0;
    double busy = 0;
    for (int i = 0; i < n; ++i) {
        const float t = float(i) / fs;
        c = {}; c.pressure = mode == "shake" || mode == "loose" ? 0.f : .55f; c.volume = .7f;
        if (mode == "twist" || mode == "mixed" || mode == "loose") {
            const float bar = std::floor(t / (2 * beat)) * 2 * beat;
            for (int b = 0; b < 2; ++b) for (int s = 0; s < 3; ++s) {
                const float start = bar + b * beat + strokes[s] + .05f;
                const int index = b * 3 + s;
                c.twist += (index % 2 ? -1.f : 1.f) * 9.f * bump(t, start, .11f);
            }
        }
        if (mode == "shake" || mode == "mixed") {
            const float env = mode == "mixed" ? .35f : 1.f;
            c.ax += env * 16.f * std::sin(6.2831853f * 5.f * t) * (t < seconds - .3f ? 1.f : 0.f);
            c.ay += env * 4.f * std::sin(6.2831853f * 5.f * t + 1.f) * (t < seconds - .3f ? 1.f : 0.f);
        }
        if (mode == "phone") { // realistic phone twist: wrist rotation plus the hand's own jolts
            c.pressure = .55f;
            c.twist = 6.f * std::sin(6.2831853f * 2.2f * t) * (t > .2f && t < seconds - .4f ? 1.f : 0.f);
            c.ax = 3.f * std::sin(6.2831853f * 4.4f * t + .5f); c.ay = 2.f * std::sin(6.2831853f * 2.2f * t + 1.f);
        }
        if (mode == "phonereal" || mode == "phoneloose" || mode == "phonenogyro") { // phone twist incl. gravity leaking into "linear" acceleration and hand jolts
            c.pressure = mode == "phoneloose" ? 0.f : .55f;
            const float w = 2.2f, on = t > .2f && t < seconds - .4f ? 1.f : 0.f;
            c.twist = 6.f * std::sin(6.2831853f * w * t) * on;
            const float angle = -6.f / (6.2831853f * w) * std::cos(6.2831853f * w * t) * on; // phone roll angle
            c.ax = 9.81f * std::sin(angle) * .6f + 3.f * std::sin(6.2831853f * 2 * w * t + .5f) * on;
            c.ay = -9.81f * (1 - std::cos(angle)) * .6f + 2.f * std::sin(6.2831853f * w * t + 1.f) * on;
            c.ax += 6.f * std::exp(-std::pow(std::fmod(t * 2 * w, 1.f) * 12.f, 2.f)) * on; // jolt at each reversal
            if (mode == "phonenogyro") c.twist = 0;
        }
        if (!isEgg && !isRain && mode == "strike" && i % (fs / 2) == fs / 10) { ++strokeCount; engine.strike(.5f + .1f * (strokeCount % 5), .7f * strokeCount); }
        if (isEgg || isRain) { c = {}; c.gy = 9.81f; c.volume = .7f; } // phone upright
        if (isEgg && mode != "eggrest") { // shake rhythm: eighth + two sixteenths, along the device X axis
            c.pressure = mode == "eggcupped" ? .7f : 0.f;
            const float bar = std::floor(t / 1.2f) * 1.2f, starts[6] = {0.f, .3f, .45f, .6f, .9f, 1.05f};
            const float strength = mode == "eggsoft" ? 10.f : 28.f;
            for (float st : starts) c.ax += strength * std::sin(6.2831853f * (t - bar - st - .05f) / .15f) * bump(t, bar + st + .05f, .15f) / std::max(.2f, bump(t, bar + st + .05f, .15f) + .2f);
        }
        if (isRain && mode != "rainrest") { // turn the tube over at 0.5 s, back again at 9 s
            const float a = std::clamp((t - .5f) / .4f, 0.f, 1.f) - std::clamp((t - 9.f) / .4f, 0.f, 1.f);
            const float angle = 3.14159265f * a;
            c.gy = 9.81f * std::cos(angle); c.gz = 9.81f * std::sin(angle);
        }
        const auto t0 = std::chrono::steady_clock::now();
        const auto y = isEgg ? egg.process(c) : isRain ? rain.process(c) : engine.process(c);
        busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        pcm[2 * size_t(i)] = int16_t(std::lround(std::clamp(y.left, -1.f, 1.f) * 32767));
        pcm[2 * size_t(i) + 1] = int16_t(std::lround(std::clamp(y.right, -1.f, 1.f) * 32767));
    }
    FILE* f = std::fopen(argv[2], "wb"); if (!f) return 3;
    std::fwrite("RIFF", 1, 4, f); put32(f, 36 + 4 * uint32_t(n)); std::fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, fs); put32(f, 4 * fs); put16(f, 4); put16(f, 16);
    std::fwrite("data", 1, 4, f); put32(f, 4 * uint32_t(n)); std::fwrite(pcm.data(), 2, pcm.size(), f); std::fclose(f);
    std::printf("%s: realtime load %.2f %%\n", mode.c_str(), 100 * busy / seconds);
    return 0;
}
