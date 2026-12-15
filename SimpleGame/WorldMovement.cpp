#include "stdafx.h"
#include "WorldSimulationInternal.h"

bool PrototypeWorld::BuildingBlocksPoint(float x,float y,float radiusMetres,int doorway) const
{
    const int centerX=int(floorf(x+.5f)),centerY=int(floorf(y+.5f));
    // The mask is a broad phase. Actual walls follow the metre envelope,
    // including rectangular buildings rotated toward their street.
    const int search=WorldContent::OrdinaryBuildingSearchRadius();
    for(int iy=centerY-search;iy<=centerY+search;++iy) for(int ix=centerX-search;ix<=centerX+search;++ix) {
        if(std::abs(ix)>=kWorldExtent || std::abs(iy)>=kWorldExtent) continue;
        const int building=m_BuildingCenters[(iy+kWorldExtent)*kWorldSide+ix+kWorldExtent];
        if(building<0 || building==doorway) continue;
        const auto& parcel=m_Buildings[building];
        if(WorldContent::OrdinaryBuildingContainsPoint(parcel.model,parcel.facingX,parcel.facingY,
            WorldContent::TilesToMetres(x-parcel.x),WorldContent::TilesToMetres(y-parcel.y),radiusMetres))
            return true;
    }
    return false;
}

bool PrototypeWorld::FacilityBlocksPoint(float x,float y,float radiusMetres,int doorway) const {
    static const int search=[] {int result=0;
        for(int type=0;type<int(WorldContent::kSiteTypeCount);type++)result=(std::max)(result,WorldContent::FacilityParcelRadius(type)+1);
        return result;
    }();
    const int cx=int(std::floor(x+.5f)),cy=int(std::floor(y+.5f));
    for(int iy=cy-search;iy<=cy+search;iy++)for(int ix=cx-search;ix<=cx+search;ix++) {
        if(std::abs(ix)>=kWorldExtent || std::abs(iy)>=kWorldExtent)continue;
        const int index=m_FacilityCenters[(iy+kWorldExtent)*kWorldSide+ix+kWorldExtent];
        if(index<0 || index==doorway) continue;
        const auto& site=m_Facilities[index];
        if(WorldContent::FacilityGroundContains(site.type,WorldContent::TilesToMetres(x-site.x),
            WorldContent::TilesToMetres(y-site.y),radiusMetres))return true;
    }
    return false;
}

PrototypeWorld::InteriorTarget PrototypeWorld::FindInteriorEntrance(bool includeApproach,int requested) const
{
    InteriorTarget nearest;
    if(m_BuildingCenters.empty() || m_FacilityCenters.empty()) return nearest;

    float best=includeApproach?kDoorApproachDepth:(requested>=0?1.8f:kDoorReach);
    auto consider=[&](InteriorTarget target) {
        const auto local=InteriorLocalPosition(target,m_PlayerX,m_PlayerY,m_PlayerElevation);
        const auto& door=ModularBuildings::MainEntry(target.model);
        const float frontage=door.position.y-local.y;
        if(m_Interior.model<0 && frontage<-.02f) return;
        if(!includeApproach && (m_PlayerFloor>0 || std::abs(m_PlayerElevation-door.position.z)>1.25f)) return;
        const float lateral=(std::max)(0.f,std::abs(local.x-door.position.x)-door.width*.5f);
        if(includeApproach && lateral>.30f) return;
        const float distance=std::hypot(frontage,lateral);
        if(distance>=best || !BuildingInterior::Get(target.model)) return;
        best=distance;
        nearest=target;
    };
    if(requested>=0) {
        if(requested>=int(m_Facilities.size()+m_Buildings.size()) ||
           (m_Interior.model>=0 && requested!=HomeAddress(m_Interior))) return {};
        const auto target=HomeEntrance(requested);
        if(target.model>=0) consider(target);
        return nearest;
    }
    if(m_Interior.model>=0) {
        consider(m_Interior);
        return nearest;
    }

    const int centerX=int(std::floor(m_PlayerX+.5f)),centerY=int(std::floor(m_PlayerY+.5f));
    const int radius=WorldContent::OrdinaryBuildingSearchRadius()+5;
    const int firstX=(std::max)(-kWorldExtent,centerX-radius),lastX=(std::min)(kWorldExtent,centerX+radius);
    const int firstY=(std::max)(-kWorldExtent,centerY-radius),lastY=(std::min)(kWorldExtent,centerY+radius);
    for(int y=firstY;y<=lastY;++y)
        for(int x=firstX;x<=lastX;++x) {
            const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            const int facility=m_FacilityCenters[cell],building=m_BuildingCenters[cell];
            if(facility>=0) {
                const auto& site=m_Facilities[facility];
                consider({ModularBuildings::ForFacility(site.type),x,y,0,-1,facility,true});
            }
            if(building>=0) {
                const auto& parcel=m_Buildings[building];
                consider({parcel.model,
                    x,y,parcel.facingX,parcel.facingY,building,false});
            }
        }
    return nearest;
}

ModularBuildings::Point PrototypeWorld::InteriorLocalPosition(
    const InteriorTarget& target,float x,float y,float elevation)
{
    return ModularBuildings::InverseRotate({WorldContent::TilesToMetres(x-target.x),
        WorldContent::TilesToMetres(y-target.y),elevation},target.facingX,target.facingY);
}

float PrototypeWorld::DoorProgress(bool facility,int index) const
{
    const auto door=m_InteriorDoors.find(DoorKey(facility,index));
    return door==m_InteriorDoors.end()?0.f:door->second.progress;
}

bool PrototypeWorld::IsInteriorDoorOpen(bool facility,int index) const
{
    const auto door=m_InteriorDoors.find(DoorKey(facility,index));
    return door!=m_InteriorDoors.end() && door->second.opening;
}

float PrototypeWorld::DoorPose(bool facility,int index) const
{
    const auto it=m_InteriorDoors.find(DoorKey(facility,index));
    return it==m_InteriorDoors.end()?0.f:it->second.progress*it->second.direction;
}

float PrototypeWorld::DoorDirection(const InteriorTarget& target) const
{
    const auto it=m_InteriorDoors.find(DoorKey(target.facility,target.index));
    if(it!=m_InteriorDoors.end()) return it->second.direction;
    const auto* door=BuildingDoors::Get(target.model);
    if(m_Interior.model>=0 || !door || door->style!=BuildingDoors::Style::Hinge) return 1.f;
    const auto feet=InteriorLocalPosition(target,m_PlayerX,m_PlayerY,m_PlayerElevation);
    return BuildingDoors::Sweeps(target.model,feet,0.f,1.f)?-1.f:1.f;
}

bool PrototypeWorld::DoorSweepBlocked(const InteriorTarget& target,float from,float to) const
{
    const auto wouldTouch=[&](float x,float y,float elevation) {
        const auto feet=InteriorLocalPosition(target,x,y,elevation);
        return BuildingDoors::Sweeps(target.model,feet,from,to);
    };
    if(wouldTouch(m_PlayerX,m_PlayerY,m_PlayerElevation)) return true;
    return std::any_of(m_Residents.begin(),m_Residents.end(),[&](const ResidentNpc& npc) {
        return npc.IsAutonomous() && wouldTouch(npc.worldX,npc.worldY,npc.elevation);
    });
}

PrototypeWorld::InteriorTarget PrototypeWorld::HomeEntrance(int address) const
{
    if(address<0) return {};
    const int facilities=int(m_Facilities.size());
    if(address<facilities) {
        const auto& site=m_Facilities[address];
        return {ModularBuildings::ForFacility(site.type),site.x,site.y,0,-1,address,true};
    }
    const int index=address-facilities;
    const auto& home=m_Buildings[index];
    return {home.model,home.x,home.y,home.facingX,home.facingY,index,false};
}

void PrototypeWorld::WalkResidentThroughDoor(ResidentNpc& npc,const InteriorTarget& target,bool entering)
{
    const auto& door=ModularBuildings::MainEntry(target.model);
    const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
    const float frontage=local.y-door.position.y;
    const bool align=entering && std::abs(local.x-door.position.x)>.12f;
    const bool stepBack=entering && npc.interior.model<0 && !IsInteriorDoorOpen(target.facility,target.index) &&
        (frontage>-.85f || (frontage>-1.95f && BuildingDoors::Sweeps(target.model,local,0.f,1.f)));
    const auto setGoal=[&](float offset) {
        const auto point=ModularBuildings::Rotate({door.position.x,door.position.y+offset,0.f},
            target.facingX,target.facingY);
        npc.goalX=target.x+WorldContent::MetresToTiles(point.x);
        npc.goalY=target.y+WorldContent::MetresToTiles(point.y);
    };
    if(align || stepBack) {
        setGoal((std::min)(-1.95f,frontage));
        return;
    }
    if(!IsInteriorDoorOpen(target.facility,target.index)) {
        const float progress=DoorProgress(target.facility,target.index);
        const float direction=progress>0.f?DoorDirection(target):1.f;
        if(DoorSweepBlocked(target,progress*direction,direction)) {
            npc.goalX=npc.worldX;
            npc.goalY=npc.worldY;
            return;
        }
        m_InteriorDoors[DoorKey(target.facility,target.index)]={target,progress,true,direction};
        const auto* assembly=BuildingDoors::Get(target.model);
        SpatialSound(assembly && assembly->style==BuildingDoors::Style::Slide?GameSound::Cue::Slide:
            assembly && assembly->style==BuildingDoors::Style::Shutter?GameSound::Cue::Shutter:GameSound::Cue::Door,
            npc.worldX,npc.worldY,4.f,.65f);
    }
    setGoal(entering?1.05f:-2.5f);
}

void PrototypeWorld::AdvanceDoors(float deltaTime)
{
    if(deltaTime<=0.f) return;
    const float step=deltaTime/kDoorMotionSeconds;
    for(auto it=m_InteriorDoors.begin();it!=m_InteriorDoors.end();) {
        auto& door=it->second;
        const float next=door.opening?(std::min)(1.f,door.progress+step):(std::max)(0.f,door.progress-step);
        if(next!=door.progress) {
            if(!DoorSweepBlocked(door.target,door.progress*door.direction,next*door.direction)) door.progress=next;
            else if(!door.opening) door.opening=true;
        }
        if(!door.opening && door.progress==0.f) it=m_InteriorDoors.erase(it);
        else ++it;
    }
}

bool PrototypeWorld::TryMoveCharacter(MovementLocation& location,float x,float y,const InteriorTarget& nearby) const
{
    const bool wasInside=location.interior.model>=0;
    const auto& target=wasInside?location.interior:nearby;
    bool atPortal=false;
    if(target.model>=0) {
        const auto from=InteriorLocalPosition(target,location.x,location.y,location.elevation);
        const auto to=InteriorLocalPosition(target,x,y,location.elevation);
        const auto& door=ModularBuildings::MainEntry(target.model);
        const float offset=to.y-door.position.y;
        atPortal=location.floor==0 && offset>=-kDoorApproachDepth && offset<=.75f &&
            std::abs(to.x-door.position.x)<=door.width*.5f &&
            (!wasInside || from.y<=door.position.y+1.f);
        if(wasInside || atPortal) {
            const bool inside=atPortal?offset>0.f:wasInside;
            float height=0.f;
            int floor=0;
            const auto* layout=BuildingInterior::Get(target.model);
            const float progress=DoorPose(target.facility,target.index);
            if(layout && layout->TryMove(to.x,to.y,location.elevation,height,progress,&floor,atPortal)) {
                // The mesh tests the selected doorway. Terrain, props and other buildings still block ground movement.
                if(!inside && height<.01f && !CanWalk(x,y,&target)) return false;
                location={x,y,height,inside?floor:0,inside || height>.01f,inside?target:InteriorTarget{}};
                return true;
            }
            if(atPortal && (offset>=-.5f ||
                BuildingDoors::Intersects(target.model,{to.x,to.y,0.f},progress))) return false;
        }
    }
    if((wasInside && !atPortal) || location.elevation>.25f || !CanWalk(x,y)) return false;
    location={x,y,0.f,0,false,{}};
    return true;
}

bool PrototypeWorld::TryMovePlayer(float x,float y,const InteriorTarget& nearby)
{
    MovementLocation location={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,
        m_PlayerUsesBuildingSurface,m_Interior};
    if(!TryMoveCharacter(location,x,y,nearby)) return false;
    if(location.interior.model>=0 && location.floor==m_PlayerFloor && HomeAddress(location.interior)==HomeAddress(m_Interior)) {
        for(const auto& decor:RoomDecorations()) {
            if(std::abs(location.elevation-decor.z)>.35f) continue;
            auto clearance=[&](float px,float py) {
                const float dx=std::abs(WorldContent::TilesToMetres(px-decor.x))-decor.w-.19f;
                const float dy=std::abs(WorldContent::TilesToMetres(py-decor.y))-decor.d-.19f;
                return (std::max)(dx,dy);
            };
            const float next=clearance(x,y);
            if(next<0 && next<clearance(m_PlayerX,m_PlayerY)) return false;
        }
        for(const auto& object:RoomSupplies()) {
            if(object.fixture<0 || std::abs(location.elevation-object.feet.z)>.35f) continue;
            auto clearance=[&](float px,float py) {
                const float dx=std::abs(WorldContent::TilesToMetres(px-object.x))-.82f;
                const float dy=std::abs(WorldContent::TilesToMetres(py-object.y))-.59f;
                return (std::max)(dx,dy);
            };
            const float next=clearance(x,y);
            if(next<0 && next<clearance(m_PlayerX,m_PlayerY)) return false;
        }
    }
    if(location.interior.model!=m_Interior.model) m_BagSiteCheckTimer=0.f;
    m_PlayerX=location.x;
    m_PlayerY=location.y;
    m_PlayerElevation=location.elevation;
    m_PlayerFloor=location.floor;
    m_PlayerUsesBuildingSurface=location.usesBuildingSurface;
    const int previous=HomeAddress(m_Interior),next=HomeAddress(location.interior);
    m_Interior=location.interior;
    if(next!=previous) {
        m_TrespassReported=false;
        if(m_GuestHome>=0 && next==m_GuestHome) m_GuestEntered=true;
        else if(m_GuestEntered || (next>=0 && m_GuestHome>=0)) ClearGuestAccess();
    }
    if(next<0 && m_GuestHome>=0) {
        const auto access=HomeEntrance(m_GuestHome);
        const auto feet=InteriorLocalPosition(access,x,y,m_PlayerElevation);
        const auto door=ModularBuildings::MainEntry(access.model).position;
        if(std::hypot(feet.x-door.x,feet.y-door.y)>kDoorApproachDepth) ClearGuestAccess();
    }
    return true;
}

bool PrototypeWorld::TryMoveResident(ResidentNpc& npc,float x,float y,const InteriorTarget& nearby)
{
    MovementLocation location={npc.worldX,npc.worldY,npc.elevation,npc.floor,
        npc.usesBuildingSurface,npc.interior};
    if(!TryMoveCharacter(location,x,y,nearby)) return false;
    npc.worldX=location.x;
    npc.worldY=location.y;
    npc.elevation=location.elevation;
    npc.floor=location.floor;
    npc.usesBuildingSurface=location.usesBuildingSurface;
    npc.interior=location.interior;
    return true;
}

bool PrototypeWorld::AtInteriorDoor() const
{
    if(m_Interior.model<0 || m_PlayerFloor!=0 || m_Sleeping || IsIncapacitated() || BackpackBusy()) return false;
    const auto& entry=ModularBuildings::MainEntry(m_Interior.model);
    const auto feet=InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation);
    if(std::abs(feet.x-entry.position.x)>entry.width*.5f+.18f) return false;
    const auto* door=BuildingDoors::Get(m_Interior.model);
    return door && !door->leaves.empty() && FindInteriorEntrance().model>=0;
}

std::wstring PrototypeWorld::GetInteractionPrompt(InteractionFocus* focus) const
{
    if(focus) *focus={};
    if(m_Sleeping) {
        return L"1 한 시간    2 네 시간    3 오전 7시    E 기상";
    }
    if(IsIncapacitated() || BackpackBusy() || m_BagOpen) return L"";
    if(Riding()) {
        const auto& car=m_Cars[m_Riding];
        const int metres=int(std::ceil(4.f*(car.route.size()-car.progress)));
        if(car.yielding) return L"보행자 양보 중";
        if(car.stopping) return L"도로 가장자리에 정차 중";
        if(car.waitingForCar) return L"차량 양보 중  ·  E 정차 요청";
        if(car.retry>0.f) return L"우회 경로 확인 중  ·  E 정차 요청";
        return L"자율주행  "+std::to_wstring(metres)+L" m  ·  B 배낭  ·  E 정차";
    }
    const auto doorLabel=[&]() -> std::wstring {
        const auto target=FindInteriorEntrance();
        const auto* door=BuildingDoors::Get(target.model);
        if(door && !door->leaves.empty()) {
            const bool open=IsInteriorDoorOpen(target.facility,target.index);
            const auto progress=DoorPose(target.facility,target.index);
            const auto feet=InteriorLocalPosition(target,m_PlayerX,m_PlayerY,m_PlayerElevation);
            if(BuildingDoors::Sweeps(target.model,feet,progress,open?0.f:DoorDirection(target)))
                return L"문에서 한 걸음 물러나세요";
            const auto home=HouseDoorPrompt(target,open);
            if(!home.empty()) return home;
            return open?L"E 문 닫기":L"E 문 열기";
        }
        return {};
    }();
    if(AtInteriorDoor()) return doorLabel;
    const int vehicle=NearbyCar();
    if(vehicle>=0) {
        const auto& car=m_Cars[vehicle];
        if(focus) *focus={car.X(),car.Y(),14.f};
        return car.rangeMetres<4.f?L"E 공공차 탑승 · 에너지 셀 필요":L"E 공공 자율주행차 탑승";
    }
    if(BackpackWithinReach()) {
        if(focus) *focus={m_BackpackGround.x,m_BackpackGround.y,10.f};
        return L"E 바닥의 배낭 다시 메기";
    }
    const auto nearbyRemains=FindNearbyRemains();
    if(nearbyRemains.index>=0) {
        wchar_t name[32]{};
        MultiByteToWideChar(CP_UTF8,0,ResidentGivenName(m_Remains[nearbyRemains.index].resident),-1,name,32);
        return std::wstring(L"E 유품 회수 · ")+name;
    }
    for(const auto& drop:m_Dropped) if(CanCollectDrop(drop)) return std::wstring(L"E 회수 · ")+ItemArt::Name(drop.item);
    if(m_Interior.model<0) for(int i=0;i<int(m_Guards.size());++i)
        if(CanSalvage(i)) return L"E  잔해에서 부품 회수";
    const int supply=NearbySupply();
    if(supply>=0) {
        const auto& target=RoomSupplies()[supply];
        return std::wstring(L"E  ")+ItemArt::Name(target.item)+(target.harvest?L" 채집":L" 줍기");
    }
    if(NearWaterPoint()) {
        if(focus) {
            *focus={float(m_WaterPoint[0]),float(m_WaterPoint[1]),14.f};
            if(m_Interior.model>=0) for(const auto& f:RoomDecorations())
                if(f.asset==SupplyMesh::Cistern) *focus={f.x,f.y,WorldContent::ProjectedHeight(f.z)+18.f};
        }
        if(m_PumpState==PumpState::Repaired && m_WaterServings<8) return L"E  펌프 시험 가동";
        if(m_PumpState==PumpState::Diagnosed && m_Resources[ItemArt::Wood]>=2) return L"E  손잡이 교체";
        if(m_PumpState==PumpState::Operational) {
            if(!m_WaterServings) return m_PumpReserve?L"E  탱크 보충":L"식수 소진";
            if(m_Thirst>=99.f && m_WaterServings<8 && m_PumpReserve) return L"E  탱크 보충";
            if(m_Thirst>=99.f) return L"Q  급수대 확인";
        }
        return L"E 식수 마시기";
    }
    if(!doorLabel.empty()) return doorLabel;
    const int rest=NearbyRestFurniture();
    if(rest>=0) {
        const auto& furniture=RoomDecorations()[rest];
        if(SupplyMesh::kind(furniture.asset)==SupplyMesh::Sofa) return L"E 소파에서 휴식";
        return L"E 침대에서 수면";
    }
    const int cabinet=NearbyContainer();
    if(cabinet>=0) return m_Decor[cabinet].asset==SupplyMesh::Fridge?
        (FridgePowered()?L"E 냉장고 · 냉장 중":L"E 냉장고 · 전력 없음"):L"E 수납공간 열기";
    if(NearStorage()) return L"E 개인 보관함 열기";
    const int resident=FindNearbyResident();
    if(resident>=0) {
        const auto& npc=m_Residents[resident];
        if(focus) *focus={npc.worldX,npc.worldY,8.f};
        return L"E 주민과 교류";
    }
    if(m_Interior.model<0 || StarterItemsVisible()) {
        const int outlet=m_Interior.model<0?ReachableOutlet():-1;
        if(outlet>=0) {
            const auto& tile=m_NeighborhoodWater[outlet].access;
            if(focus) *focus={float(tile[0]),float(tile[1]),12.f};
            return L"E 급수전에서 식수 받기";
        }
        if(IsNearEquipmentCache() && !m_Weapons.hasGun) {
            if(focus) *focus={m_CachePosition.x,m_CachePosition.y,10.f};
            return L"E 보급함에서 장비 받기";
        }
        const int item=FindNearbyItem();
        if(item>=0) {
            if(focus) *focus={m_Loot[item].worldX,m_Loot[item].worldY,10.f};
            return std::wstring(L"E ")+ItemArt::Name(m_Loot[item].type)+L" 줍기";
        }
    }
    return L"";
}

bool PrototypeWorld::CanWalk(float x,float y,const InteriorTarget* doorway) const
{
    if(CompactLayout() && (std::abs(x)>PlayableExtentX()+.5f ||
                           std::abs(y)>PlayableExtentY()+.5f)) return false;
    // Sea edges are rendered continuously between legacy terrain cells.
    if(WorldContent::WithinCoast(x,y,0.f,m_Layout)) return false;
    const float radius=WorldContent::MetresToTiles(.3f);
    for(int ix=int(floorf(x-radius+0.5f));ix<=int(floorf(x+radius+0.5f));++ix)
        for(int iy=int(floorf(y-radius+0.5f));iy<=int(floorf(y+radius+0.5f));++iy)
        {
            const Terrain terrain=GetTerrain(ix,iy);
            if(terrain!=Terrain::Road && terrain!=Terrain::Bridge &&
               IsRiverWater(x,y)) return false;
            if(ix>=-kWorldExtent && ix<=kWorldExtent &&
               iy>=-kWorldExtent && iy<=kWorldExtent &&
               !m_BuildingFootprints.empty())
            {
                const int cell=(iy+kWorldExtent)*kWorldSide+ix+kWorldExtent;
                if(m_FacilityFootprints[cell]) {
                    if(FacilityBlocksPoint(x,y,.3f,doorway && doorway->facility?doorway->index:-1)) return false;
                    continue;
                }
                if(m_BuildingFootprints[cell]) {
                    if(BuildingBlocksPoint(x,y,.3f,doorway && !doorway->facility?doorway->index:-1)) return false;
                    continue;
                }
                if(m_BuildingAccess[cell] || m_FacilityAccess[cell] || m_SidewalkTiles[cell] ||
                   (!m_AlleyLinks.empty() && m_AlleyLinks[cell]) ||
                   (!m_BlockGround.empty() && m_BlockGround[cell]))
                    continue;
            }
            if(terrain!=Terrain::Road && terrain!=Terrain::Bridge &&
               terrain!=Terrain::Rubble && terrain!=Terrain::Forest &&
               terrain!=Terrain::Field) return false;
        }
    // A sparse, generated mask makes nearby-object checks cheap. The
    // ellipse follows the sprite's screen-horizontal footprint.
    if(!m_StreetPropTiles.empty())
        for(int tx=int(floorf(x+0.5f))-2;tx<=int(floorf(x+0.5f))+2;++tx)
            for(int ty=int(floorf(y+0.5f))-2;ty<=int(floorf(y+0.5f))+2;++ty)
            {
                if(tx<-kWorldExtent || tx>kWorldExtent ||
                   ty<-kWorldExtent || ty>kWorldExtent) continue;
                const int cell=(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent;
                if(!m_StreetPropTiles[cell]) continue;
                StreetPropSpec prop;
                if(!StreetPropAt(tx,ty,&prop)) continue;
                const float dx=x-float(tx),dy=y-float(ty);
                const float along=fabsf(dx-dy)*0.70710678f;
                const float across=fabsf(dx+dy)*0.70710678f;
                const float length=prop.lengthRadius*prop.size+radius;
                const float width=prop.widthRadius*prop.size+radius;
                if(along*along/(length*length)+
                   across*across/(width*width)<1.f) return false;
            }
    return true;
}
