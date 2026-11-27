#pragma once
#include "dsp/RealtimeCabasa.h"
#include <memory>
#include <algorithm>
#include <cmath>

// Android device frame -> instrument frame, long phone axis = cylinder axis.
struct MobileInput { float ax=0, ay=0, az=0, gyroY=0, pressure=.12f, sensitivity=1.f, volume=6.f; };
class MobileDsp {
    std::unique_ptr<percussion::RealtimeCabasa> synth;
    float gain=0, gainSmooth=0;
    static float limit(float x) noexcept { return .95f*x/std::sqrt(1.f+x*x); }
public:
    bool prepare(double fs, int rings=2) {
        auto p=std::make_unique<percussion::RealtimeCabasa>();
        if(!p->prepare(fs,{},rings))return false;
        synth=std::move(p);gain=0;gainSmooth=1.f-std::exp(-1.f/(float(fs)*.020f));return true;
    }
    void strike(float velocity) noexcept { if(synth)synth->strike(velocity); }
    static percussion::Controls controls(const MobileInput& m) noexcept {
        percussion::Controls c;
        c.calibration=.7f;
        c.accelerationX=m.ax*m.sensitivity;
        c.accelerationY=-m.az*m.sensitivity;
        c.accelerationZ=m.ay*m.sensitivity;
        // Rotating the phone relative to inertial beads is only an approximation
        // to the renderer's prescribed rotating-cylinder boundary.
        c.rotation=m.gyroY*m.sensitivity;
        c.pressure=m.pressure;
        return c;
    }
    void render(float* out, int frames, int channels, const MobileInput& m) noexcept {
        auto c=controls(m);
        const float target=std::clamp(m.volume,0.f,96.f);
        for(int i=0;i<frames;++i){
            gain+=gainSmooth*(target-gain);
            auto f=synth?synth->process(c):percussion::Stereo{};
            // Soft limiter instead of hard clipping: linear for quiet signals, never above 0.95.
            float l=limit(f.left*gain),r=limit(f.right*gain);
            if(channels==1)out[i]=.5f*(l+r);else {out[2*i]=l;out[2*i+1]=r;}
        }
    }
};
