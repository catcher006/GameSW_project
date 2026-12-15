#pragma once
#include <cmath>
namespace PlayerMotion {
enum Action { Sip=19, Bowl, Bite, ElectricHit, BeamHit, HeavyHit, Brace };
enum State { Idle=0, Walk=1, Run=2 };
// World tiles are four metres. Full cycle contains left and right foot contacts.
constexpr float WalkCycleDistance=.35f, RunCycleDistance=.75f;
// The selected CMU 35_01 and 09_08 cycles span 134 and 91 samples at 120 Hz.
constexpr float WalkCycleSeconds=134.f/120.f, RunCycleSeconds=91.f/120.f;
constexpr float WalkSpeed=WalkCycleDistance/WalkCycleSeconds, RunSpeed=RunCycleDistance/RunCycleSeconds;
constexpr float TransitionSeconds=.12f;
constexpr float AccelerationResponse=.075f, BrakingResponse=.060f;
constexpr float StopSpeed=.012f;
constexpr float TurnStep=.78539816339f, FullTurn=6.28318530718f;
inline float FacingAngle(int facing) { return -(1+facing)*TurnStep; }
inline float Heading(float screenX,float screenY) { return -TurnStep-std::atan2(-screenX,-screenY); }
inline float ShortestTurn(float from,float to) { return std::remainder(to-from,FullTurn); }
inline float TurnToward(float from,float to,float seconds) {
    const float step=ShortestTurn(from,to)*(1.f-std::exp(-seconds/.069f));
    const float limit=13.f*seconds;
    return std::remainder(from+std::fmax(-limit,std::fmin(limit,step)),FullTurn);
}
inline float Ease(float t) { return t*t*(3.f-2.f*t); }
inline float Unit(float t) { return std::fmax(0.f,std::fmin(1.f,t)); }
struct GroundVelocity {
    float x=0.f,y=0.f;
    float Speed() const { return std::hypot(x,y); }
};
struct MovementStep {
    GroundVelocity velocity,displacement;
};
inline MovementStep ApproachVelocity(GroundVelocity current,GroundVelocity target,float seconds,float response) {
    const float decay=std::exp(-seconds/response);
    const float integral=response*(-std::expm1(-seconds/response));
    const float dx=current.x-target.x,dy=current.y-target.y;
    return {{target.x+dx*decay,target.y+dy*decay},
        {target.x*seconds+dx*integral,target.y*seconds+dy*integral}};
}
struct PoseBlend {
    State from,to;
    float weight;
};
inline PoseBlend PoseAtSpeed(float speed) {
    if(speed<=WalkSpeed) return {Idle,Walk,Ease(Unit(speed/WalkSpeed))};
    return {Walk,Run,Ease(Unit((speed-WalkSpeed)/(RunSpeed-WalkSpeed)))};
}
inline float StrideDistance(float speed) {
    const float run=Ease(Unit((speed-WalkSpeed)/(RunSpeed-WalkSpeed)));
    return WalkCycleDistance+(RunCycleDistance-WalkCycleDistance)*run;
}
inline int Direction(float screenX,float screenY) {
    const float angle=std::atan2(-screenX,-screenY);
    return (int(std::floor(angle/TurnStep+.5f))+8)%8;
}
inline float Advance(float phase,float distance,State state,float dt) {
    const float cycles=state==Idle?dt/3.f:distance/(state==Run?RunCycleDistance:WalkCycleDistance);
    return std::fmod(phase+cycles,1.f);
}
// Frame zero is stationary. Each moving cycle has sixteen samples baked from
// a single skeletal clip, covering both foot contacts and the entire swing.
constexpr int MotionFrames=16;
inline float WrappedPhase(float phase) {
    phase=std::fmod(phase,1.f);
    return phase<0.f?phase+1.f:phase;
}
inline float Pose(float phase,State state) {
    const float wrapped=WrappedPhase(phase);
    return wrapped*float(MotionFrames);
}
inline int Frame(float phase,State state=Idle) {
    const int frame=int(Pose(phase,state));
    return state==Idle?frame%MotionFrames:1+frame%MotionFrames;
}
inline int NextFrame(float phase,State state=Idle) {
    const int next=Frame(phase,state)+1;
    return state==Idle?next%MotionFrames:(next>MotionFrames?1:next);
}
inline float Blend(float phase,State state=Idle) {
    const float pose=Pose(phase,state);
    const float progress=pose-float(int(pose));
    if(state==Idle) return progress;
    // Adjacent skeletal poses are close. Blend only near their boundary to
    // avoid translucent limbs during the planted part of a step.
    if(progress<=.6f) return 0.f;
    const float t=(progress-.6f)/.4f;
    return t*t*(3.f-2.f*t);
}
}
