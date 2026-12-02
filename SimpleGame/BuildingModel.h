#pragma once
#include <cmath>
#include <stdexcept>
#include <utility>
#include "ModularBuildingModel.h"
#include "WorldScale.h"

namespace WorldContent {
struct BuildingDimensions {
    float widthMetres,depthMetres,heightMetres;
};
struct BuildingHalfExtents {
    float x,y;
};

inline BuildingDimensions OrdinaryBuildingDimensions(int model) {
    const auto size=ModularBuildings::Envelope(model);
    return {size.x,size.y,size.z};
}

inline bool ValidBuildingDimensions(const BuildingDimensions& size) {
    return std::isfinite(size.widthMetres) && std::isfinite(size.depthMetres) &&
        std::isfinite(size.heightMetres) && size.widthMetres>0.f &&
        size.depthMetres>0.f && size.heightMetres>0.f;
}

inline BuildingHalfExtents BuildingFootprintHalfExtents(
    const BuildingDimensions& size,int facingX,int facingY) {
    if(!ValidBuildingDimensions(size) || std::abs(facingX)+std::abs(facingY)!=1)
        throw std::invalid_argument("Building dimensions and cardinal frontage are required");
    return facingX ? BuildingHalfExtents{size.depthMetres*.5f,size.widthMetres*.5f} :
        BuildingHalfExtents{size.widthMetres*.5f,size.depthMetres*.5f};
}

inline bool BuildingContainsPoint(const BuildingDimensions& size,int facingX,int facingY,
    float offsetXMetres,float offsetYMetres,float clearanceMetres=0.f) {
    const auto half=BuildingFootprintHalfExtents(size,facingX,facingY);
    return std::abs(offsetXMetres)<half.x+clearanceMetres &&
        std::abs(offsetYMetres)<half.y+clearanceMetres;
}
inline ModularBuildings::Bounds OrdinaryBuildingReservation(int model,int facingX,int facingY) {
    const auto bounds=ModularBuildings::Reservation(model);
    return ModularBuildings::RotateBounds(bounds,facingX,facingY);
}
inline int OrdinaryAccessStep(int model) {
    const auto bounds=ModularBuildings::Reservation(model);
    return int(std::ceil(-bounds.minimum.y/kTileMetres));
}
inline std::pair<int,int> OrdinaryFrontageRange(int model,bool walkableDistricts) {
    const int step=OrdinaryAccessStep(model);
    if(walkableDistricts) {
        if(model==ModularBuildings::NeighborhoodShop || model==ModularBuildings::NeighborhoodTextile)
            return {step+1,step+2};
        if(model==0)return {step+1,step+3};
    }
    return {step+1,step+4};
}
inline bool OrdinaryBuildingContainsPoint(int model,int facingX,int facingY,
    float offsetXMetres,float offsetYMetres,float clearanceMetres=0) {
    const auto point=ModularBuildings::InverseRotate({offsetXMetres,offsetYMetres,0},facingX,facingY);
    return ModularBuildings::GroundContains(model,point.x,point.y,clearanceMetres);
}
inline int OrdinaryBuildingSearchRadius() {
    static const int radius=[] {
        float half=0;
        for(int model=0;model<ModularBuildings::ModelCount;++model) {
            const auto s=OrdinaryBuildingDimensions(model);
            half=(std::max)(half,(std::max)(s.widthMetres,s.depthMetres)*.5f);
        }
        return int(std::ceil((half+.3f)/kTileMetres))+1;
    }();return radius;
}
}
