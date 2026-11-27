#pragma once
#include "ContactEvent.h"
#include "ChainFlex.h"
#include <algorithm>
#include <cmath>
namespace percussion {
// Shared v0.17 contact renderer. No access to rigid body positions except events/state updates.
class ContactAcoustics {
public:
    bool prepare(float sampleRate,const Geometry& geometry,float particleMass) noexcept {
        acoustic=false;
        // Public standalone renderer: callers must provide validated cabasa geometry.
        if(!std::isfinite(sampleRate)||sampleRate<8000||sampleRate>192000||
           !std::isfinite(particleMass)||particleMass<=0||geometry.chains<1||geometry.chains>MaxChains||
           geometry.beadsPerChain<8||geometry.beadsPerChain>MaxBeads/geometry.chains||
           !std::isfinite(geometry.radius)||geometry.radius<=0||
           !std::isfinite(geometry.length)||!std::isfinite(geometry.beadRadius)||geometry.beadRadius<=0||geometry.length*.5f<=geometry.beadRadius||
           !std::isfinite(geometry.density)||geometry.density<=0||!std::isfinite(geometry.young)||geometry.young<=0||
           !std::isfinite(geometry.cylinderWall)||geometry.cylinderWall<=0)return false;
        fs=sampleRate; g=geometry; const float mass=particleMass;
        // Thin-ring bending approximation, not measured cylinder modes.
        const float bend=std::sqrt(g.young/g.density)*g.cylinderWall/(std::sqrt(12.f)*g.radius*g.radius*2*pi);
        for(int i=0;i<12;++i){float n=float(i+2),hz=bend*n*(n*n-1)/std::sqrt(n*n+1);
            float tau=.0008f+.0012f/(1+.2f*i),w=2*pi*std::min(hz,.46f*fs)/fs,r=std::exp(-1/(fs*tau));
            modes[i]={r*std::cos(w),r*std::sin(w),hz<.43f*fs?.035f*std::min(1.f,hz/4500.f):0};}
        for(int d=0;d<3;++d)for(int ph=0;ph<16;++ph){float sum=0;
            float sigma=std::sqrt(.55f*.55f+std::pow(fs*durationBins[d]*.23f,2.f));
            for(int k=0;k<32;++k){float x=k-15.f-float(ph)/16;float v=std::exp(-.5f*x*x/(sigma*sigma));kernels[d][ph][k]=v;sum+=v;}
            for(auto& v:kernels[d][ph])v/=sum;
            int first=0,last=32;while(first<last&&kernels[d][ph][first]<1e-6f)++first;while(last>first&&kernels[d][ph][last-1]<1e-6f)--last;kernelFirst[d][ph]=first;kernelLast[d][ph]=last;}
        if(!flexChain.prepare(fs,g.chains,g.beadsPerChain,mass,g.flexStiffness,g.flexLocalHz,g.flexDecay))return false;
        flexPan={};
        // A bounded diffraction approximation: shadow mainly above ka~1.
        shadowCoef=std::exp(-2*pi*std::min(.35f*fs,343.f/(2*pi*g.radius))/fs);
        shadowL=shadowR=0; listenerX=0;listenerY=1;
        const float plate=std::sqrt(g.young/(12.f*g.density*(1-.29f*.29f)))*g.cylinderWall/(2*pi*g.radius*g.radius);
        const float coeffs[3]={10.215f,21.26f,34.88f};
        for(int i=0;i<3;++i){float hz=plate*coeffs[i],w=2*pi*std::min(hz,.44f*fs)/fs,r=std::exp(-1/(fs*.0015f));lidModes[i]={r*std::cos(w),r*std::sin(w),hz<.43f*fs?.012f/(i+1):0};}
        dcCoef=std::exp(-2*pi*1700/fs);
        for(auto& e:equalizer){e[0].prepare(fs,std::min(6500.f,.30f*fs),.5411961f,true);e[1].prepare(fs,std::min(6500.f,.30f*fs),1.306563f,true);e[2].prepare(fs,std::min(17500.f,.42f*fs),.7071068f,false);}
        calibration=0;eventSerial=0;eventTick=0;ring={};ringIndex=0;hpL=hpR=0;acoustic=false;return true;
    }
    void startAudio() noexcept {ring={};ringIndex=0;eventTick=0;eventSerial=0;hpL=hpR=0;acoustic=true;}
    void setControls(const Controls& c) noexcept {
        calibration=bounded(c.calibration,0,1);
        const float angle=bounded(c.listenerAngle,-1000,1000);
        listenerX=std::cos(angle);listenerY=std::sin(angle);
    }
    void beginStep(float p) noexcept {++eventTick;pressure=p;}
    void particleState(int i,Point p,Point n) noexcept {if(i<0||i>=g.chains*g.beadsPerChain)return;flexPan[i]=.65f*n.x+.35f*std::clamp(p.z/(g.length*.5f-g.beadRadius),-1.f,1.f);}
    float setLinkLoad(int i,float tension,float grip) noexcept {if(i<0||i>=g.chains*g.beadsPerChain)return 0;flexChain.setLoad(i,tension,g.flexTensionReference,grip,.2211992f);return flexChain.linkCoupling(i);}
    void contact(const ContactEvent& e) noexcept {
        if(!acoustic||!(std::abs(e.strength)>=1e-5f)||e.particle<0||e.particle>=g.chains*g.beadsPerChain||!std::isfinite(e.strength)||!std::isfinite(e.fraction)||!std::isfinite(e.duration)||!std::isfinite(e.body)||!std::isfinite(e.position.z)||!std::isfinite(e.radialNormal.x)||!std::isfinite(e.radialNormal.y))return;
        const float strength=e.strength,duration=e.duration,body=e.body; float fraction=e.fraction;
        const bool micro=e.micro,axial=e.axial;
        float pan=.65f*e.radialNormal.x+.35f*std::clamp(e.position.z/(g.length*.5f-g.beadRadius),-1.f,1.f);
        const float shadow=std::max(0.f,-(e.radialNormal.x*listenerX+e.radialNormal.y*listenerY));
        const float hand=pressure*std::max(0.f,-e.radialNormal.y);
        const float loss=std::min(.8f,.50f*shadow+.32f*hand);
        if(fraction<=0.f||fraction>=1.f){uint32_t h=uint32_t(e.particle)*0x9e3779b9u+eventTick*0x85ebca6bu;fraction=hashUnit(h);}
        float offset=std::clamp(fraction,0.f,1.f)*fs/PhysicsHz;
        int base=int(offset);
        if(!micro){int i=int(e.particle);flexChain.excite(i,base+15,offset-base,strength);}
        int bin=duration<12e-6f?0:duration<38e-6f?1:2;
        auto pulse=[&](float value,float at) noexcept {
            float l=value*(1-.65f*pan),r=value*(1+.65f*pan);
            int base=int(at),ph=std::min(15,int((at-base)*16));
            for(int k=kernelFirst[bin][ph];k<kernelLast[bin][ph];++k){auto& f=ring[(ringIndex+base+k)%256];float w=kernels[bin][ph][k];if(micro){f.pl+=l*w;f.pr+=r*w;f.spl+=loss*l*w;f.spr+=loss*r*w;}else{f.l+=l*w;f.r+=r*w;f.bl+=body*l*w;f.br+=body*r*w;f.sl+=loss*l*w;f.sr+=loss*r*w;if(axial){f.el+=l*w;f.er+=r*w;}}}
        };
        if(calibration==0){pulse(strength,offset);return;}
        // Distribute each existing contact acoustically; no additional physical collisions.
        const uint32_t h=++eventSerial*0x9e3779b9u+eventTick*0x85ebca6bu+uint32_t(e.particle);
        const float jitter=hashUnit(h)*fs/PhysicsHz;
        // Randomly select the substep estimator, rather than interpolating timestamps
        // (which would concentrate times near the center and create a clock comb).
        if(hashUnit(h+0x9e3779b9u)<std::min(1.f,2.f*calibration))offset=jitter;
        const float shaped=strength/(1+calibration*std::abs(strength)/.035f);
        const float spread=calibration*.00032f*fs;
        pulse(shaped*(1-.52f*calibration),offset);
        pulse(shaped*.32f*calibration,offset+spread*(.20f+.35f*hashUnit(h+0xa511e9b3u)));
        pulse(shaped*.20f*calibration,offset+spread*(.60f+.40f*hashUnit(h+0x63d83595u)));

    }
    Stereo process(const Controls& c) noexcept {
        const auto frame=ring[ringIndex];ring[ringIndex]={};ringIndex=(ringIndex+1)%256;
        const float detail=bounded(c.linkDetail,0,1);
        const auto elastic=flexChain.process(flexPan,bounded(c.tensionFlex,0,1));
        const float flex=bounded(c.flex,0,1);
        float dl=frame.l+detail*frame.pl+flex*.12f*elastic.left,dr=frame.r+detail*frame.pr+flex*.12f*elastic.right;
        const float radMix=bounded(c.radiation,0,1);
        const float lossL=frame.sl+detail*frame.spl,lossR=frame.sr+detail*frame.spr;
        shadowL=zap(shadowCoef*shadowL+(1-shadowCoef)*lossL);shadowR=zap(shadowCoef*shadowR+(1-shadowCoef)*lossR);
        if(radMix>0){dl-=radMix*(lossL-.85f*shadowL);dr-=radMix*(lossR-.85f*shadowR);}
        const float mid=.5f*(dl+dr),side=.5f*(dl-dr)*bounded(c.width,0,1);
        float ml=mid+side,mr=mid-side;
        hpL=dcCoef*hpL+(1-dcCoef)*ml;hpR=dcCoef*hpR+(1-dcCoef)*mr;
        float yl=(ml-hpL)*.8f,yr=(mr-hpR)*.8f;
        const float metal=bounded(c.metal,0,1),gain=bounded(c.gain,0,1);
        const float bm=.5f*(frame.bl+frame.br),bs=.5f*(frame.bl-frame.br)*bounded(c.width,0,1);
        for(auto& m:modes){float x=m.a*m.lr-m.b*m.li+(bm+bs)*m.w,y=m.b*m.lr+m.a*m.li; m.lr=zap(x);m.li=zap(y);x=m.a*m.rr-m.b*m.ri+(bm-bs)*m.w;y=m.b*m.rr+m.a*m.ri;m.rr=zap(x);m.ri=zap(y);yl+=metal*m.li;yr+=metal*m.ri;}
        const float lm=.5f*(frame.el+frame.er),ls=.5f*(frame.el-frame.er)*bounded(c.width,0,1);
        for(auto& m:lidModes){float x=m.a*m.lr-m.b*m.li+(lm+ls)*m.w,y=m.b*m.lr+m.a*m.li;m.lr=zap(x);m.li=zap(y);x=m.a*m.rr-m.b*m.ri+(lm-ls)*m.w;y=m.b*m.rr+m.a*m.ri;m.rr=zap(x);m.ri=zap(y);if(radMix>0){yl+=radMix*metal*m.li;yr+=radMix*metal*m.ri;}}
        // Advance EQ states even when bypassed.
        float eqL=yl,eqR=yr;for(auto& b:equalizer[0])eqL=b.process(eqL);for(auto& b:equalizer[1])eqR=b.process(eqR);
        if(calibration>0){yl+=(eqL*2.0f-yl)*calibration;yr+=(eqR*2.0f-yr)*calibration;}
        yl*=gain;yr*=gain;return {yl/(1+std::abs(yl)),yr/(1+std::abs(yr))};
    }
private:
    static constexpr float pi=3.14159265358979323846f;
    Geometry g{}; float fs=48000,pressure=.12f,dcCoef=0;
    ChainFlex<MaxBeads> flexChain{};std::array<float,MaxBeads> flexPan{};
    static float bounded(float x,float l,float h){return std::isfinite(x)?std::clamp(x,l,h):0;} static float zap(float x){return std::abs(x)<1e-20f?0:x;}
    struct Mode{float a=0,b=0,w=0,lr=0,li=0,rr=0,ri=0;};
    std::array<Mode,12> modes{};std::array<Mode,3> lidModes{};
    float shadowCoef=0,shadowL=0,shadowR=0,listenerX=0,listenerY=1;
    static constexpr float durationBins[3]={5e-6f,20e-6f,60e-6f};
    struct AcousticFrame{float l=0,r=0,bl=0,br=0,pl=0,pr=0,sl=0,sr=0,spl=0,spr=0,el=0,er=0;};
    std::array<AcousticFrame,256> ring{}; int ringIndex=0; uint32_t eventTick=0; bool acoustic=false;
    float kernels[3][16][32]{},hpL=0,hpR=0; int kernelFirst[3][16]{},kernelLast[3][16]{};
    float calibration=0;uint32_t eventSerial=0;
    struct EQ {
        float b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        void prepare(float fs,float hz,float q,bool high) noexcept {
            float w=2*pi*hz/fs,c=std::cos(w),a=std::sin(w)/(2*q),n=1/(1+a);
            b0=(high?(1+c):(1-c))*.5f*n;b1=(high?-2:2)*b0;b2=b0;a1=-2*c*n;a2=(1-a)*n;z1=z2=0;
        }
        float process(float x) noexcept {float y=b0*x+z1;z1=zap(b1*x-a1*y+z2);z2=zap(b2*x-a2*y);return y;}
    };
    std::array<std::array<EQ,3>,2> equalizer{};
    static float hashUnit(uint32_t h) noexcept {h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;return float(h>>8)*(1.f/16777216.f);}

};
} // namespace percussion
