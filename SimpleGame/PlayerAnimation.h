#pragma once
#include <cmath>
namespace PlayerMotion {
enum State { Idle=0, Walk=1, Run=2 };
// World tiles are four metres. Full cycle contains left and right foot contacts.
constexpr float WalkSpeed=2.00f, RunSpeed=4.00f;
constexpr float WalkCycleDistance=1.40f, RunCycleDistance=2.25f;
inline int Direction(float screenX,float screenY) {
    const float angle=std::atan2(-screenX,-screenY);
    return (int(std::floor(angle/0.78539816339f+.5f))+8)%8;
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
