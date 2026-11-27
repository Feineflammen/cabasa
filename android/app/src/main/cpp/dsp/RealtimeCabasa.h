#pragma once
#include "CabasaMechanics.h"
#include "ContactAcoustics.h"
// Experimental representative-ring model. Full Physics remains untouched.
namespace percussion {
class RealtimeCabasa {
public:
    using Controls=percussion::Controls; using Geometry=percussion::Geometry; using Stereo=percussion::Stereo;
    bool prepare(double sampleRate, const Geometry& full=Geometry{}, int rings=2) noexcept {
        ready=false;
        if(rings<1||rings>full.chains||full.chains>MaxChains||full.beadsPerChain<8||full.beadsPerChain>MaxBeads/full.chains) return false;
        Geometry reduced=full;reduced.chains=rings;
        // Preserve axial clearance of the original pack, not its total length.
        reduced.length=full.length-(full.chains-rings)*(2*full.beadRadius+full.axialGap);
        if(!mechanics.prepare(sampleRate,reduced))return false;
        Geometry audible=full;audible.chains=rings;
        if(!renderer.prepare(float(sampleRate),audible,mechanics.beadMassKg()))return false;
        fs=float(sampleRate);smooth=1-std::exp(-1/(fs*.002f));clock=0;current={};
        per=full.beadsPerChain; represented=rings; ratio=float(full.chains)/rings;
        lengthDifference=full.length-reduced.length;
        // Energy-weighted surrogate, not an exact reconstruction of missing contacts.
        strengthScale=1/std::sqrt(ratio);events=0; strikeEnvelope=0;
        for(int k=0;k<PhysicsHz/8;++k)mechanics.step(current,*this);
        mechanics.startAudio();renderer.startAudio();ready=true;return true;
    }
    void strike(float velocity,float direction=0) noexcept {if(ready){mechanics.strike(velocity,direction);if(std::isfinite(velocity)&&velocity>0&&std::isfinite(direction))strikeEnvelope=1;}}
    Stereo process(const Controls& c) noexcept {
        if(!ready)return {};
        renderer.setControls(c);
        current.accelerationX+=smooth*(bound(c.accelerationX,-150,150)-current.accelerationX);
        current.accelerationY+=smooth*(bound(c.accelerationY,-150,150)-current.accelerationY);
        current.accelerationZ+=smooth*(bound(c.accelerationZ,-150,150)-current.accelerationZ);
        current.rotation+=smooth*(bound(c.rotation,-20,20)-current.rotation);
        current.pressure+=smooth*(bound(c.pressure,0,1)-current.pressure);
        clock+=PhysicsHz/fs;
        while(clock>=1){clock-=1;mechanics.step(current,*this);}
        return renderer.process(c);
    }
    void beginStep(float p) noexcept {renderer.beginStep(p);strikeEnvelope*=.9985f;}
    void particleState(int i,Point p,Point n) noexcept {p.z+=axialOffset(i);renderer.particleState(i,p,n);}
    float setLinkLoad(int i,float t,float grip) noexcept {return renderer.setLinkLoad(i,t,grip);}
    void contact(const ContactEvent& source) noexcept {
        ++events;
        auto e=source;e.position.z+=axialOffset(e.particle);
        // Original drive already normalizes by 600/count. Approximate missing incoherent energy.
        e.strength*=strengthScale*kindGain[static_cast<unsigned>(e.kind)];
        if(represented==2 && ratio>1){
            // Calibrated proxy for missing rings. Replicas are acoustic only; no extra mechanical collisions.
            e.strength*=1.35f+.9f*strikeEnvelope;
            if(!e.micro){e.strength*=.70710678f;renderer.contact(e);e.fraction=-1.f;renderer.contact(e);return;}
        }
        renderer.contact(e);
    }
    void setKindGains(const std::array<float,8>& gains) noexcept {for(int i=0;i<8;++i)kindGain[i]=bound(gains[i],0,4);}
    Diagnostics diagnostics() const noexcept {return mechanics.diagnostics();}
    unsigned long long contactCount() const noexcept {return events;}
    float beadMassKg() const noexcept {return mechanics.beadMassKg();}
private:
    CabasaMechanics mechanics{};ContactAcoustics renderer{};Controls current{};
    float fs=48000,smooth=0,clock=0,ratio=1,strengthScale=1,lengthDifference=0,strikeEnvelope=0;
    int per=60,represented=2;bool ready=false;unsigned long long events=0;
    std::array<float,8> kindGain{1,1,1,1,1,1,1,1};
    static float bound(float x,float lo,float hi) noexcept {return std::isfinite(x)?std::clamp(x,lo,hi):0;}
    float axialOffset(int i) const noexcept {return represented==1?0:lengthDifference*(float(i/per)/(represented-1)-.5f);}
};
}
