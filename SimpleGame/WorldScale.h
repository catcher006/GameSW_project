#pragma once

namespace WorldContent {
// Simulation tiles describe four-metre cells. Imported meshes and dimensions use metres.
static constexpr float kTileMetres=4.f;
static constexpr float kPlayerHeightMetres=1.8f;
static constexpr float kPlayerDisplayHeightPixels=108.f;
static constexpr float kGameplayZoom=kPlayerDisplayHeightPixels/(kPlayerHeightMetres*9.2676477f);
static constexpr float kPixelsPerMetre=11.3137085f*kGameplayZoom;
static constexpr float kGroundAxisPixelsPerMetre=8.f*kGameplayZoom;
static constexpr float kGroundDepthPixelsPerMetre=4.5886115f*kGameplayZoom;
static constexpr float kVerticalPixelsPerMetre=9.2676477f*kGameplayZoom;
static constexpr float kTileHalfWidthPixels=kTileMetres*kGroundAxisPixelsPerMetre;
static constexpr float kTileHalfHeightPixels=kTileMetres*kGroundDepthPixelsPerMetre;
static constexpr float kCameraGroundOffsetPixels=28.f;

constexpr float MetresToTiles(float metres) {return metres/kTileMetres;}
constexpr float TilesToMetres(float tiles) {return tiles*kTileMetres;}
constexpr float ProjectedWidth(float lengthMetres,float widthMetres) {
    return (lengthMetres+widthMetres)*kGroundAxisPixelsPerMetre;
}
constexpr float ProjectedGroundDepth(float lengthMetres,float widthMetres) {
    return (lengthMetres+widthMetres)*kGroundDepthPixelsPerMetre;
}
constexpr float ProjectedHeight(float heightMetres) {
    return heightMetres*kVerticalPixelsPerMetre;
}
constexpr float ProjectedBuildingHeight(float lengthMetres,float widthMetres,float heightMetres) {
    return ProjectedGroundDepth(lengthMetres,widthMetres)+ProjectedHeight(heightMetres);
}
}
