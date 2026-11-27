#pragma once
#include <array>
#include <cstdint>
namespace percussion {
    static constexpr int MaxBeads=2048, MaxChains=16, PhysicsHz=8000;
    struct Geometry { int chains=10, beadsPerChain=60, ridges=72; float radius=.040f, beadRadius=.0016f, wall=.00018f, relief=.00035f, slack=.00065f, density=7850.f, length=.055f, axialGap=.00045f, cylinderWall=.0006f, young=200e9f, asperityPitch=.000045f, pinMass=.0000012f, pinClearance=.00006f, rimPitch=.000025f, flexStiffness=14000.f, flexLocalHz=4800.f, flexDecay=.00045f, flexTensionReference=.012f; };
    struct Controls { float accelerationX=0,accelerationY=0,rotation=0,accelerationZ=0,pressure=.12f,metal=.7f,width=.65f,gain=.75f,linkDetail=.20f, flex=.15f, tensionFlex=1.f, radiation=.35f, listenerAngle=1.57079632679f, calibration=0.f; }; // m/s², rad/s, normalized controls
    struct Stereo {float left=0,right=0;};
    struct Diagnostics { std::array<double,8> impact{},slip{}; double maxPenetration=0,maxLinkExcess=0; int beads=0; double sphereImpulse=0, interChainImpulse=0, axialImpulse=0, spinEnergy=0, maxSphereOverlap=0; int pairOverflow=0; double contactTimeSum=0; unsigned long long contacts=0, roughContacts=0, pinContacts=0, seatContacts=0, rimContacts=0; double pinImpulse=0, seatImpulse=0, rimWork=0; double tensionSum=0,couplingSum=0; unsigned long long tensionSamples=0; };
// Position in instrument-local metres; normal is the source bead's radial direction.
enum class ContactKind : uint8_t { WallImpact, EndImpact, BeadImpact, SurfaceSlip, RidgeSlip, PinImpact, LinkSeat, RimSlip };
enum class MaterialRole : uint8_t { Bead, Cylinder, Lid, Connector };
struct Point { float x=0,y=0,z=0; };
struct ContactEvent {
    int particle=0;
    Point position{}, radialNormal{};
    ContactKind kind=ContactKind::WallImpact;
    MaterialRole first=MaterialRole::Bead, second=MaterialRole::Cylinder;
    float strength=0; // signed, legacy calibrated drive (not SI force)
    float fraction=0; // within mechanics step; outside (0,1) means unknown
    float duration=0; // seconds, estimated
    float body=0; // legacy body excitation fraction
    bool micro=false, axial=false;
    float impulseNs=0, frictionWorkJ=0; // proxies, where available; zero otherwise
};
// Sink contract: beginStep(pressure), contact(event), particleState(index,position,normal),
// setLinkLoad(index,tension,grip) -> coupling for diagnostic only. No audio feedback.
struct NullSink {
    void beginStep(float) noexcept {}
    void contact(const ContactEvent&) noexcept {}
    void particleState(int,Point,Point) noexcept {}
    float setLinkLoad(int,float,float) noexcept {return 0;}
};
} // namespace percussion
