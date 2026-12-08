#pragma once
#include <cmath>
#include "PlayerAnimation.h"

namespace BackpackMotion {
// The placement point is relative to the actor, in the same metres and axes as the rig.
constexpr float GroundX=-.55f;
constexpr float GroundY=-.25f;
constexpr float GroundContact=.8f;
constexpr float Duration=1.65f;
constexpr float ReachMetres=1.45f;

struct Visual {
    bool worn=true;
    bool groundOnly=false;
    float action=-1.f;
    float landingLift=0.f;
    float facingOffset=0.f;
};

inline void PlacementOffset(int facing,float& x,float& y) {
    const float turn=PlayerMotion::FacingAngle(facing),c=std::cos(turn),s=std::sin(turn);
    x=c*GroundX-s*GroundY;
    y=s*GroundX+c*GroundY;
}
}
