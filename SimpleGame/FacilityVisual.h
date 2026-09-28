#pragma once
#include "FacilityCatalog.h"
#include "FacilityArtRules.h"
#include "AssetDevelopment.h"
#include "ScreenScale.h"
namespace WorldContent {
struct FacilityVisual { int layer, quadrant; float width, height; };
inline int FacilityVariantCount(int type) { return kFacilityArtRules[type].count; }
inline FacilityVisual FacilityVisualForType(int type,unsigned variation=0,DevelopmentStage stage=DevelopmentStage::Ruined) {
 const auto& rule=kFacilityArtRules[type];
 const int choice=int(variation%unsigned(rule.count));
 const float horizontal=(rule.lengthMeters+rule.widthMeters)*8.f;
 const float vertical=(rule.lengthMeters+rule.widthMeters)*4.f+rule.heightMeters*kBuildingHeightPixelsPerMeter;
 return {AssetLayerForStage(rule.cells[choice*2],stage),rule.cells[choice*2+1],horizontal,vertical};
}
inline FacilityVisual BaseFacilityVisual(int type) { return FacilityVisualForType(type); }
}
