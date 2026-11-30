#pragma once
#include "ModularBuildingModel.h"
#include "WorldScale.h"

namespace WorldContent {
struct FacilityDimensions { float lengthMeters,widthMeters,heightMeters; };

inline FacilityDimensions FacilityPhysicalRule(int type) {
    const auto size=ModularBuildings::Envelope(ModularBuildings::ForFacility(type));
    return {size.x,size.y,size.z};
}
inline int FacilityParcelRadius(int type) {
    const auto size=FacilityPhysicalRule(type);
    return int(std::ceil((std::max)(size.lengthMeters,size.widthMeters)/(2.f*kTileMetres)));
}
struct FacilityReservationBounds {int x0,y0,x1,y1;};
inline FacilityReservationBounds FacilityReservation(int type) {
    const auto bounds=ModularBuildings::Reservation(ModularBuildings::ForFacility(type));
    return {int(std::floor(bounds.minimum.x/kTileMetres+.5f)),int(std::floor(bounds.minimum.y/kTileMetres+.5f)),
        int(std::ceil(bounds.maximum.x/kTileMetres-.5f)),int(std::ceil(bounds.maximum.y/kTileMetres-.5f))};
}
struct FacilityAccessPoint {int x,y;};
inline FacilityAccessPoint FacilityAccessOffset(int type) {
    const auto& entry=ModularBuildings::MainEntry(ModularBuildings::ForFacility(type));
    return {int(std::lround(entry.position.x/kTileMetres)),FacilityReservation(type).y0};
}
inline bool FacilityGroundContains(int type,float localXMetres,float localYMetres,float clearanceMetres=0) {
    return ModularBuildings::GroundContains(ModularBuildings::ForFacility(type),localXMetres,localYMetres,clearanceMetres);
}
inline bool FacilityGroundCell(int type,int dx,int dy) {
    return FacilityGroundContains(type,dx*kTileMetres,dy*kTileMetres,kTileMetres*.5f);
}
}
