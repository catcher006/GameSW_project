#pragma once
#include "WorldScale.h"
namespace WorldContent {
// Billboards use the same physical projection as roads and the 3D ground.
static constexpr float kPlayerScreenHeight=ProjectedHeight(kPlayerHeightMetres);
static constexpr float kNpcScreenHeight=ProjectedHeight(kPlayerHeightMetres);
static constexpr float kBossScreenHeight=ProjectedHeight(2.2f);
// The height determines the visible size while the sprite keeps its source aspect.
static constexpr float kHumanSpriteWidth=kPlayerScreenHeight*1.5f;
static constexpr float kStreetPropDisplayScale=1.f;
static constexpr float kBuildingHeightPixelsPerMeter=kVerticalPixelsPerMetre;
static constexpr float kBackgroundBuildingHeightScale=1.f;
}
