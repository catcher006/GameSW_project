#pragma once
#include "WorldScale.h"
#include <algorithm>
namespace WorldContent {
constexpr int kStreetZoomLevel=1;
constexpr int kDefaultZoomLevel=3;
constexpr int kClosestZoomLevel=kDefaultZoomLevel+2;
inline float SceneZoom(int width,int height,int level) {
    // Keep both close-up levels independent of the starting view.
    constexpr float steps[]={.85f,1.12f,1.8f,2.8f,3.472222f,4.822531f};
    static_assert(sizeof(steps)/sizeof(float)==kClosestZoomLevel+1,"zoom range");
    const float fit=(std::min)(width/1280.f,height/720.f);
    return (std::max)(.8f,(std::min)(1.6f,fit))*steps[level];
}
// The same projection draws an adult, a door leaf and every world pickup.
constexpr float kPlayerScreenHeight=ProjectedHeight(kPlayerHeightMetres);
constexpr float kNpcScreenHeight=kPlayerScreenHeight;

static constexpr float kStreetPropDisplayScale=1.f;
static constexpr float kBuildingHeightPixelsPerMeter=kVerticalPixelsPerMetre;
}
