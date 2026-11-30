#pragma once
#include "UrbanPlanning.h"
#include "BackgroundAppearance.h"

namespace WorldContent {
using GroundMaterial=Background::LegacyGroundMaterial;
inline unsigned GroundBlock(unsigned seed,int x,int y) {
    const int bx=int(std::floor(x/23.f)),by=int(std::floor(y/23.f));
    return UrbanHash(seed^unsigned(bx*1009u)^unsigned(by*7919u)^0x73192u);
}
inline GroundMaterial UrbanGround(unsigned block,int zone) {
    return Background::LegacyUrbanGround(block,zone);
}
inline GroundMaterial SidewalkGround(unsigned block) {return Background::LegacySidewalkGround(block);}
}
