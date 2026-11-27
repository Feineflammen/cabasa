#pragma once
#include <array>
#include <algorithm>
#include <cmath>
// Linearized scalar elastic bead/connector network; no rigid-body feedback.
template<int N> class ChainFlex {
public:
 struct Frame {float left=0,right=0;};
 bool prepare(float fs,int chains,int per,float mass,float stiffness,float hz,float decay) noexcept {
  n=chains*per; float w=6.28318530718f*hz;local=w*w;k=stiffness/mass;
  float maxW=std::sqrt(local+4*k);if(n>N||n<1||!std::isfinite(maxW)||maxW>1e6f)return false;
  sub=std::max(1,int(std::ceil(maxW/(.9f*fs))));h=1/(fs*sub);damp=std::exp(-h/decay);
  pos={};vel={};coupling.fill(1);grip.fill(0);for(auto& row:queue)row.fill(0);cursor=0;
  for(int i=0;i<n;++i){int base=i/per*per,j=i%per;prev[i]=base+(j+per-1)%per;next[i]=base+(j+1)%per;}return true;
 }
 void excite(int i,int offset,float fraction,float dv) noexcept {
  if(i<0||i>=n||offset<0||offset>=127)return;
  queue[(cursor+offset)%128][i]+=dv*(1-fraction);queue[(cursor+offset+1)%128][i]+=dv*fraction;
 }
 // One coefficient per undirected link i -> next[i]; physics-rate smoothing.
 void setLoad(int i,float tensionN,float referenceN,float handGrip,float alpha) noexcept {
  if(i<0||i>=n)return;
  const float t=std::max(0.f,tensionN);const float target=.15f+.85f*t/(t+referenceN);
  coupling[i]+=alpha*(target-coupling[i]);grip[i]+=alpha*(std::clamp(handGrip,0.f,1.f)-grip[i]);
 }
 float linkCoupling(int i)const noexcept{return coupling[i];}
 Frame process(const std::array<float,N>& pans,float adaptive=0) noexcept {
  auto& drive=queue[cursor];for(int i=0;i<n;++i){vel[i]+=drive[i];drive[i]=0;}cursor=(cursor+1)%128;Frame out{};
  for(int s=0;s<sub;++s){
   for(int i=0;i<n;++i){float dv;
    if(adaptive==0){dv=h*(k*(pos[prev[i]]+pos[next[i]]-2*pos[i])-local*pos[i]);vel[i]=(vel[i]+dv)*damp;}
    else {const float kl=k*(1+adaptive*(coupling[prev[i]]-1)),kr=k*(1+adaptive*(coupling[i]-1));
     dv=h*(kl*(pos[prev[i]]-pos[i])+kr*(pos[next[i]]-pos[i])-local*pos[i]);
     vel[i]=(vel[i]+dv)*damp*(1-adaptive*grip[i]*std::min(.5f,h/.00065f));}
    float pan=pans[i];out.left+=dv*(1-.65f*pan);out.right+=dv*(1+.65f*pan);}
   for(int i=0;i<n;++i){pos[i]+=h*vel[i];if(std::abs(pos[i])+std::abs(vel[i])<1e-20f){pos[i]=vel[i]=0;}}
  }return out;
 }
 float velocity(int i)const noexcept{return vel[i];}
 double energyProxy()const noexcept{double e=0;for(int i=0;i<n;++i){double d=pos[i]-pos[next[i]];e+=.5*(double(vel[i])*vel[i]+local*double(pos[i])*pos[i]+k*d*d);}return e;}
private:
 int n=0,sub=1,cursor=0;float h=0,damp=0,local=0,k=0;
 std::array<float,N> pos{},vel{},coupling{},grip{};std::array<int,N> prev{},next{};std::array<std::array<float,N>,128> queue{};
};
