#pragma once
#include "ContactEvent.h"
#include <algorithm>
#include <cmath>
namespace percussion {
// Full 3D mechanical reference, independent of audio rendering.
class CabasaMechanics {
public:
    bool prepare(double sampleRate,const Geometry& geometry) noexcept {
        ready=false;
        if(!std::isfinite(sampleRate)||sampleRate<8000||sampleRate>192000) return false;
        g=geometry;
        if(g.chains<1||g.chains>MaxChains||g.beadsPerChain<8||g.beadsPerChain>MaxBeads/g.chains||g.ridges<1||g.ridges>144||!positive(g.radius)||!positive(g.beadRadius)||!positive(g.wall)||!positive(g.density)||!std::isfinite(g.relief)||!std::isfinite(g.slack)||g.relief<0||g.slack<0||g.wall>=g.beadRadius||g.relief>g.beadRadius*.6f||g.slack>g.beadRadius*2.f) return false;
        if(!positive(g.pinMass)||g.pinMass>1e-4f||!positive(g.pinClearance)||g.pinClearance>g.beadRadius*.5f||!positive(g.rimPitch)||g.rimPitch<1e-6f) return false;
        if(!positive(g.cylinderWall)||!positive(g.young)||!positive(g.asperityPitch)) return false;
        if(!positive(g.length)||!positive(g.axialGap)||g.length<g.chains*2*g.beadRadius+(g.chains-1)*g.axialGap||g.length>.3f||g.radius>.15f||g.beadRadius<.0004f) return false;
        if(!positive(g.flexTensionReference)||g.flexTensionReference>1.f)return false;
        if(!std::isfinite(g.flexStiffness)||g.flexStiffness<0||g.flexStiffness>80000||!positive(g.flexLocalHz)||g.flexLocalHz<2000||g.flexLocalHz>10000||!positive(g.flexDecay)||g.flexDecay<.0001f||g.flexDecay>.003f)return false;
        const float base=g.radius+g.beadRadius;
        if(2*(base-g.relief*.5f)*std::sin(pi/g.beadsPerChain)<2*g.beadRadius) return false;
        count=g.chains*g.beadsPerChain;
        mass=4.f*pi/3.f*g.density*(cube(g.beadRadius)-cube(g.beadRadius-g.wall));
        const float inner=g.beadRadius-g.wall; inertia=.4f*mass*(std::pow(g.beadRadius,5)-std::pow(inner,5))/(cube(g.beadRadius)-cube(inner));
        cell=std::max(2*g.beadRadius+.0008f,std::max((2*(base+g.slack+.008f))/60.f,(g.length+.01f)/60.f)); origin={-base-g.slack-.008f,-base-g.slack-.008f,-g.length*.5f-.005f};
        nx=std::min(64,int(2*(-origin.x)/cell)+2); ny=nx; nz=std::min(64,int(2*(-origin.z)/cell)+2);
        phase=0; hitX=hitY=0; diag={}; diag.beads=count; acoustic=false;
        for(int c=0;c<g.chains;++c){
            const float r=base+g.relief*.5f+g.slack*(.75f+.25f*std::sin(c*2.39996f));
            const float pitch=2*r*std::sin(pi/g.beadsPerChain);
            for(int j=0;j<g.beadsPerChain;++j){
                const int i=c*g.beadsPerChain+j; auto& b=beads[i]; b={};
                float a=2*pi*(j+.17f*c)/g.beadsPerChain;
                b.p={r*std::cos(a),r*std::sin(a),(c-.5f*(g.chains-1))*(2*g.beadRadius+g.axialGap)}; b.maxLink=pitch; b.next=c*g.beadsPerChain+(j+1)%g.beadsPerChain; b.prev=c*g.beadsPerChain+(j+g.beadsPerChain-1)%g.beadsPerChain;
                links[i]={};
                b.pan=g.chains==1?0:2.f*c/(g.chains-1)-1;
            }
        }
        hertzK=4.f/3.f*(g.young/(2*(1-.29f*.29f)))*std::sqrt(g.beadRadius);
        ready=true;return true;
    }
    void startAudio() noexcept {diag={};diag.beads=count;acoustic=true;}
    void strike(float velocity,float direction=0) noexcept {if(std::isfinite(velocity)&&std::isfinite(direction)){hitX+=std::clamp(velocity,0.f,1.f)*.35f*std::cos(direction);hitY+=std::clamp(velocity,0.f,1.f)*.35f*std::sin(direction);}}
    Diagnostics diagnostics() const noexcept {return diag;}
    void clearDiagnostics() noexcept {diag={};diag.beads=count;}
    float beadMassKg() const noexcept {return mass;}
    float beadInertia() const noexcept {return inertia;}
private:
    static constexpr float pi=3.14159265358979323846f,dt=1.f/PhysicsHz;
    Geometry g{}; Diagnostics diag{}; int count=0;bool ready=false,acoustic=false;float mass=0,phase=0,hitX=0,hitY=0,hertzK=0;
    struct Vec {float x=0,y=0,z=0; Vec operator+(Vec o)const{return{x+o.x,y+o.y,z+o.z};} Vec operator-(Vec o)const{return{x-o.x,y-o.y,z-o.z};} Vec operator*(float s)const{return{x*s,y*s,z*s};} Vec& operator+=(Vec o){x+=o.x;y+=o.y;z+=o.z;return *this;} };
    struct Bead {Vec p,v,old,n,w;float roughPhase=0,limit=0,maxLink=0,pan=0,normalCorrection=0,slope=0,ridge=0,endCorrection=0;int next=0,prev=0;};
    struct Link {Vec previousMidVelocity{};float position=0,velocity=0,load=0,correction=0,rimPhase=0;};
    std::array<Link,MaxBeads> links{};
    struct Pair {int a=0,b=0;float correction=0;};
    static constexpr int MaxPairs=MaxBeads*24;
    std::array<Pair,MaxPairs> pairs{}; std::array<int,64*64*64> heads{}; std::array<int,MaxBeads> gridNext{};
    int pairCount=0,nx=0,ny=0,nz=0; float cell=0,inertia=0; Vec origin{};
    std::array<Bead,MaxBeads> beads{};
    float contactDuration(float v,bool pair=false)const noexcept {
        float m=mass*(pair?.5f:1.f),k=hertzK*(pair?.7071068f:1.f);
        return 2.94f*std::pow(m*m/(k*k*std::max(.005f,v)),.2f);
    }
    template<class Sink> void contact(Sink& sink,const Bead& b,float strength,float fraction,float duration,float body,ContactKind kind,float impulse=0,float work=0) noexcept {
        if(!acoustic||strength==0)return;
        const bool micro=kind==ContactKind::PinImpact||kind==ContactKind::LinkSeat||kind==ContactKind::RimSlip;
        const bool axial=kind==ContactKind::EndImpact;
        const auto second=micro?MaterialRole::Connector:axial?MaterialRole::Lid:kind==ContactKind::BeadImpact?MaterialRole::Bead:MaterialRole::Cylinder;
        sink.contact({int(&b-beads.data()),{b.p.x,b.p.y,b.p.z},{b.n.x,b.n.y,b.n.z},kind,MaterialRole::Bead,second,strength,fraction,duration,body,micro,axial,impulse,work});
    }
    static float cube(float x){return x*x*x;} static bool positive(float x){return std::isfinite(x)&&x>0;} static float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;} static float len(Vec a){return std::sqrt(dot(a,a));}
    static Vec cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static float radial(Vec p){return std::sqrt(p.x*p.x+p.y*p.y);}
    int cellIndex(int x,int y,int z)const{return (z*ny+y)*nx+x;}
    void coords(Vec p,int& x,int& y,int& z)const {x=std::clamp(int((p.x-origin.x)/cell),0,nx-1);y=std::clamp(int((p.y-origin.y)/cell),0,ny-1);z=std::clamp(int((p.z-origin.z)/cell),0,nz-1);}
    void buildPairs(){
        std::fill_n(heads.begin(),nx*ny*nz,-1);pairCount=0;
        for(int i=0;i<count;++i){int x,y,z;coords(beads[i].p,x,y,z);int k=cellIndex(x,y,z);gridNext[i]=heads[k];heads[k]=i;}
        const float range=2*g.beadRadius+.0008f;
        for(int i=0;i<count;++i){int x,y,z;coords(beads[i].p,x,y,z);
            for(int zz=std::max(0,z-1);zz<=std::min(nz-1,z+1);++zz)for(int yy=std::max(0,y-1);yy<=std::min(ny-1,y+1);++yy)for(int xx=std::max(0,x-1);xx<=std::min(nx-1,x+1);++xx)
                for(int j=heads[cellIndex(xx,yy,zz)];j>=0;j=gridNext[j])if(j>i&&j!=beads[i].next&&j!=beads[i].prev){Vec d=beads[j].p-beads[i].p;if(dot(d,d)<range*range){if(pairCount<MaxPairs)pairs[pairCount++]={i,j,0};else ++diag.pairOverflow;}}
        }
    }
    // Coulomb friction at actual contact point. Impulse divided by mass, SI m/s.
    float wallFriction(Bead& b,Vec n,Vec wall,float jn,float mu,float& signedSlip,float* slipSpeed=nullptr){
        Vec arm=n*(-g.beadRadius), relative=b.v+cross(b.w,arm)-wall;
        Vec vt=relative-n*dot(relative,n);float speed=len(vt);if(slipSpeed)*slipSpeed=speed;if(speed<1e-7f||jn<=0){signedSlip=0;return 0;}
        float eff=1+mass*g.beadRadius*g.beadRadius/inertia;
        float dv=std::min(speed/eff,mu*jn);Vec impulse=vt*(-dv/speed);
        b.v+=impulse;b.w+=cross(arm,impulse)*(mass/inertia);
        signedSlip=dot(vt,Vec{-b.n.y,b.n.x,0})/speed*dv;
        return dv*speed;
    }
    // Passive one-way microcontact model; no feedback to v0.8 beads.
    template<class Sink> void linkAcoustics(Sink& sink,int i,float scale,const Controls& c) noexcept {
        auto& a=beads[i]; auto& b=beads[a.next]; auto& l=links[i];
        Vec d=b.p-a.p; float distance=len(d); if(distance<1e-8f)return;
        Vec n=d*(1/distance), midVelocity=(a.v+b.v)*.5f;
        // Inertial forcing in accelerating midpoint frame. Axis transport and
        // pin bending are omitted in this reduced one-dimensional model.
        float deltaV=-dot(midVelocity-l.previousMidVelocity+Vec{c.accelerationX,c.accelerationY,c.accelerationZ}*dt,n);l.previousMidVelocity=midVelocity;
        float old=l.position, v=(l.velocity+deltaV)*.93f;
        float load=l.correction/dt; // constraint correction speed, not measured force
        float half=g.pinClearance*(.5f-.4f*std::clamp(load/.15f,0.f,1.f));
        float trial=old+v*dt,limit=std::clamp(trial,-half,half);
        if(trial!=limit){
            float sign=trial>0?1.f:-1.f,approach=std::max(0.f,sign*v);
            float hit=approach*1.15f;float fraction=std::abs(v)>1e-8f?(limit-old)/(v*dt):.5f;
            v-=sign*hit;
            if(acoustic&&hit>.008f){++diag.pinContacts;diag.pinImpulse+=g.pinMass*hit;
                contact(sink,a,hit*(g.pinMass/mass)*scale*.18f,fraction,5e-6f,0,ContactKind::PinImpact,g.pinMass*hit);}
        }
        l.position=limit;l.velocity=v;
        // Rising tension seats the connector heads; unloading does not strike.
        float rise=std::max(0.f,load-l.load);l.load=load;
        if(acoustic&&rise>.008f){++diag.seatContacts;diag.seatImpulse+=mass*rise;
            contact(sink,a,rise*scale*.018f,-1.f,8e-6f,0,ContactKind::LinkSeat,mass*rise);}
        // Approximate slip at the hole rims from sphere spin relative to pin.
        Vec relative=b.v-a.v;Vec ndot=(relative-n*dot(relative,n))*(1/distance);
        Vec pinOmega=cross(n,ndot);
        float slip=.5f*g.beadRadius*(len(cross(a.w-pinOmega,n))+len(cross(b.w-pinOmega,n)));
        if(load>0&&slip>0){float travel=slip*dt/g.rimPitch,prev=l.rimPhase,total=prev+travel;
            int crossings=int(std::min(total,1e6f));l.rimPhase=total-crossings;
            int events=std::min(4,crossings);float work=std::min(.02f,.15f*load*slip);
            for(int k=0;k<events;++k){float fraction=(1-prev+k*float(crossings)/events)/travel;
                if(acoustic){++diag.rimContacts;diag.rimWork+=mass*work/events;contact(sink,a,work*scale*.07f/events,fraction,5e-6f,0,ContactKind::RimSlip,0,mass*work/events);}}
        }
    }
public:
    template<class Sink> void step(const Controls& c,Sink& sink) noexcept {
        if(!ready)return;
        sink.beginStep(c.pressure);
        phase=std::remainder(phase+c.rotation*dt,2*pi);
        const float base=g.radius+g.beadRadius,mu=.26f+.20f*c.pressure, end=g.length*.5f-g.beadRadius;
        const Vec accel{-c.accelerationX,-c.accelerationY,-c.accelerationZ},hit{hitX,hitY,0};hitX=hitY=0;
        for(int i=0;i<count;++i){auto& b=beads[i]; b.old=b.p;float r=std::max(1e-7f,radial(b.p));b.n={b.p.x/r,b.p.y/r,0};
            float grip=std::max(0.f,-b.n.y);float hand=22*c.pressure*grip;
            b.v=(b.v+(accel-b.n*hand)*dt+hit)*(.9992f-.008f*c.pressure*grip);
            b.w=b.w*(.999f-.004f*c.pressure*grip); b.p+=b.v*dt;b.normalCorrection=b.endCorrection=0;links[i].correction=0;
            float q=g.ridges*(std::atan2(b.p.y,b.p.x)-phase);b.limit=base+.5f*g.relief*std::cos(q);b.ridge=std::sin(q);b.slope=-.5f*g.relief*g.ridges*b.ridge/b.limit;
        }
        buildPairs();
        for(int it=0;it<5;++it){
            for(int k=0;k<count;++k){int i=it%2?count-1-k:k;auto& b=beads[i];auto& n=beads[b.next];Vec d=n.p-b.p;float l=std::max(1e-9f,len(d));float target=std::clamp(l,2*g.beadRadius,b.maxLink);links[i].correction+=std::max(0.f,l-target)*.5f;Vec corr=d*(.5f*(l-target)/l);b.p+=corr;n.p+=corr*(-1);}
            for(int k=0;k<pairCount;++k){auto& p=pairs[k];auto& a=beads[p.a];auto& b=beads[p.b];Vec d=b.p-a.p;float l=std::max(1e-9f,len(d)),over=2*g.beadRadius-l;if(over>0){Vec corr=d*(.5f*over/l);a.p+=corr*(-1);b.p+=corr;p.correction+=over*.5f;}}
            for(int i=0;i<count;++i){auto& b=beads[i];float r=std::max(1e-9f,radial(b.p));b.n={b.p.x/r,b.p.y/r,0};if(r<b.limit){float d=b.limit-r;b.p+=b.n*d;b.normalCorrection+=d;}float z=std::clamp(b.p.z,-end,end);b.endCorrection+=z-b.p.z;b.p.z=z;}
        }
        const float scale=(mass/0.00004f)*(600.f/count);
        for(int i=0;i<count;++i){auto& b=beads[i];Vec pred=b.v;b.v=(b.p-b.old)*(1/dt);Vec radialT{-b.n.y,b.n.x,0};Vec normal=(b.n-radialT*b.slope)*(1/std::sqrt(1+b.slope*b.slope));Vec wallV=radialT*(c.rotation*(b.limit-g.beadRadius));float rad=dot(pred-wallV,normal);float jn=b.normalCorrection/dt;float impulse=0,work=0,friction=0,slipSpeed=0;
            if(jn>0){float approach=std::max(0.f,-rad);impulse=std::min(jn,approach)*std::clamp((approach-.015f)/.05f,0.f,1.f);work=wallFriction(b,normal,wallV,jn,mu,friction,&slipSpeed);if(impulse>.02f){float vn=dot(b.v-wallV,normal),rebound=.16f*approach;if(vn<rebound)b.v+=normal*(rebound-vn);}}
            float endHit=0;if(b.endCorrection!=0){Vec n{0,0,b.endCorrection>0?1.f:-1.f};float approach=std::max(0.f,-dot(pred,n));endHit=std::min(std::abs(b.endCorrection)/dt,approach)*std::clamp((approach-.015f)/.05f,0.f,1.f);float slip=0;work+=wallFriction(b,n,radialT*(c.rotation*radial(b.p)),std::abs(b.endCorrection)/dt,mu,slip);float vn=dot(b.v,n);if(endHit>.02f&&vn<.15f*approach)b.v+=n*(.15f*approach-vn);diag.axialImpulse+=mass*endHit;}
            sink.particleState(i,{b.p.x,b.p.y,b.p.z},{b.n.x,b.n.y,b.n.z});
            float angle=std::atan2(b.n.y,b.n.x);
            if(impulse>0){float vel=std::max(.005f,-rad),time=contactDuration(vel);contact(sink,b,impulse*scale*.22f,(radial(b.old)-b.limit)/(vel*dt),time,.25f,ContactKind::WallImpact,mass*impulse);if(acoustic){diag.contactTimeSum+=time;++diag.contacts;}}
            if(endHit>0){float vel=std::max(.005f,std::abs(pred.z)),time=contactDuration(vel);contact(sink,b,endHit*scale*.14f,(end-std::abs(b.old.z))/(vel*dt),time,.40f,ContactKind::EndImpact,mass*endHit);if(acoustic){diag.contactTimeSum+=time;++diag.contacts;}}
            if(work>0&&slipSpeed>0){float travel=slipSpeed*dt/g.asperityPitch,old=b.roughPhase,total=old+travel;int crossings=int(std::min(total,1e6f));b.roughPhase=total-crossings;
                int events=std::min(8,crossings);for(int k=0;k<events;++k){float fraction=(1-old+k*float(crossings)/events)/travel;contact(sink,b,std::min(work,.10f)*scale*.60f/events,fraction,5e-6f,.08f,ContactKind::SurfaceSlip,0,mass*work/events);if(acoustic)++diag.roughContacts;}}
            contact(sink,b,friction*b.ridge*scale*.025f,-1.f,20e-6f,.18f,ContactKind::RidgeSlip);
            int sector=std::min(7,int((angle+pi)*8/(2*pi)));diag.impact[sector]+=mass*impulse;diag.slip[sector]+=mass*work;
            diag.maxPenetration=std::max(diag.maxPenetration,double(std::max(0.f,b.limit-radial(b.p))));diag.maxLinkExcess=std::max(diag.maxLinkExcess,double(std::max(0.f,len(beads[b.next].p-b.p)-b.maxLink)));
        }
        // Sphere-to-sphere impact and tangential friction, also for adjacent beads.
        auto collide=[&](int i,int j,float correction){auto& a=beads[i];auto& b=beads[j];Vec d=b.p-a.p;float l=len(d);if(l<1e-8f||l>2*g.beadRadius+.00004f)return;Vec n=d*(1/l);float overlap=std::max(0.f,2*g.beadRadius-l);diag.maxSphereOverlap=std::max(diag.maxSphereOverlap,double(overlap));
            Vec va=a.v+cross(a.w,n*g.beadRadius),vb=b.v+cross(b.w,n*(-g.beadRadius));Vec rel=vb-va;float vn=dot(rel,n);float approach=std::max(0.f,-vn);float jn=.5f*1.18f*approach;float impact=jn*std::clamp((approach-.02f)/.06f,0.f,1.f);Vec impulse=n*jn;Vec vt=rel-n*vn;float speed=len(vt);if(speed>1e-7f){float dv=std::min(speed/(2+2*mass*g.beadRadius*g.beadRadius/inertia),.20f*(jn+correction/dt));Vec jt=vt*(-dv/speed);impulse+=jt;Vec dw=cross(n,jt)*(-g.beadRadius*mass/inertia);a.w+=dw;b.w+=dw;}
            a.v+=impulse*(-1);b.v+=impulse;diag.sphereImpulse+=mass*impact;if(i/g.beadsPerChain!=j/g.beadsPerChain)diag.interChainImpulse+=mass*impact;if(impact>0){float time=contactDuration(approach,true),gap=std::max(0.f,len(b.old-a.old)-2*g.beadRadius);contact(sink,a,impact*.11f*scale,gap/(std::max(.005f,approach)*dt),time,.025f,ContactKind::BeadImpact,mass*impact);if(acoustic){diag.contactTimeSum+=time;++diag.contacts;}}
        };
        for(int i=0;i<count;++i)collide(i,beads[i].next,0);
        for(int k=0;k<pairCount;++k){auto& p=pairs[k];collide(p.a,p.b,p.correction);}
        for(int i=0;i<count;++i){
            // PBD constraint correction is a load proxy, not a calibrated force.
            const float tension=mass*links[i].correction/(dt*dt);
            const float grip=c.pressure*std::max(0.f,-beads[i].n.y);
            const float coupling=sink.setLinkLoad(i,tension,grip);
            if(acoustic){diag.tensionSum+=tension;diag.couplingSum+=coupling;++diag.tensionSamples;}
            linkAcoustics(sink,i,scale,c);
        }
        double spin=0;for(int i=0;i<count;++i){auto& b=beads[i];spin+=.5*inertia*dot(b.w,b.w);}diag.spinEnergy=std::max(diag.spinEnergy,spin);

    }
};
} // namespace percussion
