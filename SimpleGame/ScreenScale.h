#pragma once
namespace WorldContent {
// Screen readability is independent of the four-metre ground tile and parcel bounds.
// A generous width lets Renderer preserve aspect while reaching the target height.
static constexpr float kHumanSpriteWidth=112.f;
static constexpr float kPlayerScreenHeight=96.f;
static constexpr float kNpcScreenHeight=90.f;
static constexpr float kBossScreenHeight=132.f;
static constexpr float kStreetPropDisplayScale=1.25f;
static constexpr float kBuildingHeightPixelsPerMeter=16.f;
static constexpr float kBackgroundBuildingHeightScale=1.12f;
}
