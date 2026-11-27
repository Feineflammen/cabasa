#include "MobileDsp.h"
#include <iostream>
#include <array>
#include <cassert>
int main(){
    MobileDsp d; if(!d.prepare(48000,2))return 1;
    MobileInput m;m.ax=2;m.ay=3;m.az=4;m.gyroY=5;
    auto c=MobileDsp::controls(m);
    if(c.accelerationX!=2||c.accelerationY!=-4||c.accelerationZ!=3||c.rotation!=5||c.calibration!=.7f)return 2;
    std::array<float,256> out{};double energy=0;float peak=0; int clipped=0;
    for(int b=0;b<180;++b){float t=b*128.f/48000;m.ax=50*std::sin(t*6.2831853f*5);m.ay=10*std::sin(t*6.2831853f*3);m.gyroY=4*std::sin(t*6.2831853f*4);if(b==60)d.strike(.7f);d.render(out.data(),128,2,m);for(auto x:out){if(!std::isfinite(x)||std::abs(x)>.951f)return 3;if(std::abs(x)>=.95f)++clipped;energy+=x*x;peak=std::max(peak,std::abs(x));}}
    if(energy<1e-8)return 4;
    m.volume=0;for(int b=0;b<120;++b)d.render(out.data(),128,1,m);
    for(int i=0;i<128;++i)if(std::abs(out[i])>1e-5f)return 5;
    std::cout<<"PASS axis mapping, B calibration, stereo finite output, strike path, mono and gain fade; peak="<<peak<<" clipped="<<clipped<<"\n";
}
