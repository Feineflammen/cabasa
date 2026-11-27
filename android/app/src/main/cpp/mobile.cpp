#include <jni.h>
#include <aaudio/AAudio.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include "MobileDsp.h"

namespace {
using Clock = std::chrono::steady_clock;
int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

struct Audio {
    AAudioStream* stream = nullptr;
    MobileDsp dsp;
    std::atomic<float> ax{0}, ay{0}, az{0}, gy{0}, gravX{0}, gravY{0}, gravZ{0}, pressure{.3f}, sensitivity{1}, volume{.7f}, strike{0};
    std::atomic<int64_t> accelTime{0}, gyroTime{0};
    std::atomic<int> instrument{0};
    std::atomic<int> error{0}, peakPermille{0}, lastLoad{0}, maxLoad{0}, bufferFrames{0};
    std::atomic<float> meterScrape{0}, meterSlap{0}, meterOut{0}, meterTwist{0};
    int channels = 2, rate = 48000, burst = 0, maxFrames = 0, lastXRuns = 0;

    static aaudio_data_callback_result_t callback(AAudioStream* stream, void* user, void* data, int32_t frames) {
        auto& s = *static_cast<Audio*>(user);
        const auto t = Clock::now(); const auto ms = nowMs();
        MobileInput m;
        // Sensor values older than 100 ms count as "no motion".
        if (ms - s.accelTime.load(std::memory_order_acquire) < 100) { m.ax = s.ax.load(); m.ay = s.ay.load(); m.az = s.az.load(); }
        if (ms - s.gyroTime.load(std::memory_order_acquire) < 100) m.gyroY = s.gy.load();
        m.gx = s.gravX.load(); m.gy = s.gravY.load(); m.gz = s.gravZ.load(); // last known gravity stays valid
        m.pressure = s.pressure.load(); m.sensitivity = s.sensitivity.load(); m.volume = s.volume.load();
        s.dsp.setInstrument(s.instrument.load(std::memory_order_relaxed));
        const float hit = s.strike.exchange(0); if (hit > 0) s.dsp.strike(hit);
        // AAudio latency tuning: one more burst of buffer after each new underrun (max ~40 ms).
        if (s.burst > 0) {
            const int x = AAudioStream_getXRunCount(stream);
            if (x > s.lastXRuns) {
                s.lastXRuns = x;
                const int current = AAudioStream_getBufferSizeInFrames(stream);
                if (current < s.maxFrames) {
                    const int got = AAudioStream_setBufferSizeInFrames(stream, std::min(s.maxFrames, current + s.burst));
                    if (got > 0) s.bufferFrames.store(got, std::memory_order_relaxed);
                }
            }
        }
        auto* out = static_cast<float*>(data);
        s.dsp.render(out, frames, s.channels, m);
        float peak = 0; for (int i = 0; i < frames * s.channels; ++i) peak = std::max(peak, std::abs(out[i]));
        s.peakPermille.store(int(1000 * peak), std::memory_order_relaxed);
        // Curves on screen: maxima since the UI last read them.
        float scrape = 0, slap = 0, motion = 0; s.dsp.takeMeters(scrape, slap, motion, m);
        auto raise = [](std::atomic<float>& a, float v) { if (v > a.load(std::memory_order_relaxed)) a.store(v, std::memory_order_relaxed); };
        raise(s.meterScrape, scrape); raise(s.meterSlap, slap); raise(s.meterOut, peak);
        if (std::abs(motion) > std::abs(s.meterTwist.load(std::memory_order_relaxed))) s.meterTwist.store(motion, std::memory_order_relaxed);
        const double elapsed = std::chrono::duration<double>(Clock::now() - t).count();
        const int load = frames > 0 ? int(100 * elapsed * s.rate / frames) : 0;
        s.lastLoad.store(load, std::memory_order_relaxed);
        if (load > s.maxLoad.load(std::memory_order_relaxed)) s.maxLoad.store(load, std::memory_order_relaxed);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    static void onError(AAudioStream*, void* user, aaudio_result_t error) { static_cast<Audio*>(user)->error.store(error); }

    bool start() {
        AAudioStreamBuilder* b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
        AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(b, 2);
        AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
        AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
        AAudioStreamBuilder_setDataCallback(b, callback, this);
        AAudioStreamBuilder_setErrorCallback(b, onError, this);
        const auto result = AAudioStreamBuilder_openStream(b, &stream); AAudioStreamBuilder_delete(b);
        if (result != AAUDIO_OK || !stream) return false;
        rate = AAudioStream_getSampleRate(stream); channels = AAudioStream_getChannelCount(stream);
        if ((channels != 1 && channels != 2) || AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_FLOAT || !dsp.prepare(rate)) return false;
        burst = AAudioStream_getFramesPerBurst(stream);
        const int capacity = AAudioStream_getBufferCapacityInFrames(stream);
        maxFrames = std::max(burst, std::min(capacity > 0 ? capacity : burst * 2, rate * 40 / 1000));
        if (burst > 0) { const int got = AAudioStream_setBufferSizeInFrames(stream, std::min(maxFrames, burst * 2)); bufferFrames.store(got > 0 ? got : burst * 2); }
        lastXRuns = 0;
        return AAudioStream_requestStart(stream) == AAUDIO_OK;
    }
    ~Audio() { if (stream) { AAudioStream_requestStop(stream); AAudioStream_close(stream); stream = nullptr; } }
};
Audio* ptr(jlong h) { return reinterpret_cast<Audio*>(h); }
} // namespace

extern "C" JNIEXPORT jlong JNICALL Java_de_cabasa_mobile_MainActivity_nativeStart(JNIEnv*, jclass) {
    try { auto p = std::make_unique<Audio>(); if (!p->start()) return 0; return reinterpret_cast<jlong>(p.release()); } catch (...) { return 0; }
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeStop(JNIEnv*, jclass, jlong h) { delete ptr(h); }
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeAcceleration(JNIEnv*, jclass, jlong h, jfloat x, jfloat y, jfloat z) {
    if (auto* p = ptr(h)) { p->ax.store(x); p->ay.store(y); p->az.store(z); p->accelTime.store(nowMs(), std::memory_order_release); }
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeGyro(JNIEnv*, jclass, jlong h, jfloat y) {
    if (auto* p = ptr(h)) { p->gy.store(y); p->gyroTime.store(nowMs(), std::memory_order_release); }
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeSettings(JNIEnv*, jclass, jlong h, jfloat pressure, jfloat sensitivity, jfloat volume) {
    if (auto* p = ptr(h)) { p->pressure.store(pressure); p->sensitivity.store(sensitivity); p->volume.store(volume); }
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeStrike(JNIEnv*, jclass, jlong h, jfloat velocity) {
    if (auto* p = ptr(h)) p->strike.store(std::isfinite(velocity) ? std::clamp(velocity, 0.f, 1.f) : 0.f);
}
// [rate, last load %, xruns, error, peak per mille, max load % since last call, buffer ms]
extern "C" JNIEXPORT jintArray JNICALL Java_de_cabasa_mobile_MainActivity_nativeStats(JNIEnv* env, jclass, jlong h) {
    jint v[7] = {0, 0, 0, 0, 0, 0, 0};
    if (auto* p = ptr(h)) {
        v[0] = p->rate; v[1] = p->lastLoad.load(); v[2] = AAudioStream_getXRunCount(p->stream); v[3] = p->error.load();
        v[4] = p->peakPermille.load(); v[5] = p->maxLoad.exchange(0); v[6] = p->rate > 0 ? p->bufferFrames.load() * 1000 / p->rate : 0;
    }
    auto a = env->NewIntArray(7); if (a) env->SetIntArrayRegion(a, 0, 7, v); return a;
}
// [activity A, activity B, output peak, signed motion signal of the instrument, 0], maxima since last call
extern "C" JNIEXPORT jfloatArray JNICALL Java_de_cabasa_mobile_MainActivity_nativeMeters(JNIEnv* env, jclass, jlong h) {
    jfloat v[5] = {0, 0, 0, 0, 0};
    if (auto* p = ptr(h)) { v[0] = p->meterScrape.exchange(0); v[1] = p->meterSlap.exchange(0); v[2] = p->meterOut.exchange(0); v[3] = p->meterTwist.exchange(0); }
    auto a = env->NewFloatArray(5); if (a) env->SetFloatArrayRegion(a, 0, 5, v); return a;
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeGravity(JNIEnv*, jclass, jlong h, jfloat x, jfloat y, jfloat z) {
    if (auto* p = ptr(h)) { p->gravX.store(x); p->gravY.store(y); p->gravZ.store(z); }
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeInstrument(JNIEnv*, jclass, jlong h, jint id) {
    if (auto* p = ptr(h)) p->instrument.store(id);
}
