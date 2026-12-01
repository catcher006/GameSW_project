#pragma once
#include "WorldScale.h"
#include "ItemArt.h"
#include <algorithm>
namespace WorldContent {
constexpr int kStreetZoomLevel=1;
constexpr int kClosestZoomLevel=3;
inline float SceneZoom(int width,int height,int level) {
    constexpr float steps[]={.85f,1.12f,1.8f,2.5f};
    const float fit=(std::min)(width/1280.f,height/720.f);
    return (std::max)(.8f,(std::min)(1.6f,fit))*steps[level];
}
// The same projection draws an adult, a door leaf and every world pickup.
constexpr float kPlayerScreenHeight=ProjectedHeight(kPlayerHeightMetres);
constexpr float kNpcScreenHeight=kPlayerScreenHeight;

struct GroundItemArt {
    float cellSize;      // Projected square including the transparent atlas border.
    float bottomMargin;  // Fraction below its visible footprint.
};
inline GroundItemArt GroundItem(int art) {
    // Reference dimensions are in metres. The spans and margins are measured
    // inside each 229-pixel atlas cell so the visible object meets the ground.
    switch(art) {
    case ItemArt::Water:   return {ProjectedHeight(.27f)*229/202,7.f/229};
    case ItemArt::Ration:  return {kPixelsPerMetre*.16f*229/206,30.f/229};
    case ItemArt::Medkit:  return {kPixelsPerMetre*.30f*229/209,23.f/229};
    case ItemArt::Upgrade: return {kPixelsPerMetre*.22f*229/212,18.f/229};
    case ItemArt::Chip:    return {kPixelsPerMetre*.08f*229/196,27.f/229};
    case ItemArt::Crate:   return {kPixelsPerMetre*.8f*229/211,14.f/229};
    case ItemArt::Cache:   return {kPixelsPerMetre*.7f*229/213,28.f/229};
    default:               return {0,0};
    }
}
static constexpr float kBossScreenHeight=ProjectedHeight(2.2f);
// The height determines the visible size while the sprite keeps its source aspect.
static constexpr float kHumanSpriteWidth=kPlayerScreenHeight*1.5f;
static constexpr float kStreetPropDisplayScale=1.f;
static constexpr float kBuildingHeightPixelsPerMeter=kVerticalPixelsPerMetre;
static constexpr float kBackgroundBuildingHeightScale=1.f;
}
