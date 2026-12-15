#pragma once
#include "PrototypeWorld.h"
#include "ModularBuildingModel.h"
#include "FacilityBalance.h"
#include "SupplyMesh.h"
#include <Windows.h>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace WorldSaveDetail {
class ProgressArchive {
public:
    explicit ProgressArchive(std::istream& input): in(&input) {}
    explicit ProgressArchive(std::ostream& output): out(&output) {}
    bool reading() const { return in!=nullptr; }
    bool good() const { return reading()?bool(*in):bool(*out); }
    template<class T> void field(T& value) {
        if(in) *in>>value;
        else *out<<value<<' ';
    }
    void field(std::string& value) {
        if(in) *in>>std::quoted(value);
        else *out<<std::quoted(value)<<' ';
    }
    template<class... T> void operator()(T&... fields) {
        int unused[]={0,(field(fields),0)...};
        (void)unused;
    }
    bool expect(size_t expected) {
        size_t saved=expected;
        field(saved);
        return good() && expected==saved;
    }
private:
    std::istream* in=nullptr;
    std::ostream* out=nullptr;
};

constexpr int kCurrentSaveVersion = 58;
constexpr int kMaxSaveBytes=16*1024*1024;
constexpr int kMaxStoredCount=1000000;

bool ReadSaveFile(const std::wstring& path,int& format,std::string& data);

}

using WorldSaveDetail::kMaxStoredCount;

template<class Archive> bool PrototypeWorld::ArchiveTransit(Archive& a)
{
    int count=int(m_Cars.size());
    a(count);
    if(!a.good() || count<0 || count>1024) return false;
    if(a.reading()) {m_Cars.assign(count,PublicCar{});m_Riding=-1;}
    auto validRoad=[&](WalkTile p) {
        if(MotorRoad(p)) return true;
        if(!a.reading() || p[0]<=-kWorldExtent || p[0]>=kWorldExtent ||
           p[1]<=-kWorldExtent || p[1]>=kWorldExtent) return false;
        const int at=(p[1]+kWorldExtent)*kWorldSide+p[0]+kWorldExtent;
        return std::binary_search(m_FormerRoadEdges.begin(),m_FormerRoadEdges.end(),at);
    };
    for(int i=0;i<count;++i) {
        auto& c=m_Cars[i];
        int steps=int(c.route.size());
        a(c.tile[0],c.tile[1],c.direction[0],c.direction[1],c.rangeMetres,c.passenger,
          c.destination[0],c.destination[1],c.progress,c.stopping,steps);
        if(!a.good() || !validRoad(c.tile) || !(c.rangeMetres>=0 && c.rangeMetres<=MaxChargeRange) ||
           !(c.progress>=0 && c.progress<1.f) || steps<0 || steps>int(MaxChargeRange/4) ||
           c.passenger<RelocatingCar || c.passenger>=int(m_Residents.size()) ||
           (c.passenger==EmptyCar)!=(steps==0) || (!steps && c.progress!=0.f) ||
           c.direction[0]< -1 || c.direction[0]>1 || c.direction[1]< -1 || c.direction[1]>1 ||
           abs(c.direction[0])+abs(c.direction[1])!=1) return false;
        if(!steps) continue;
        if(c.destination[0]<-kWorldExtent || c.destination[0]>kWorldExtent ||
           c.destination[1]<-kWorldExtent || c.destination[1]>kWorldExtent ||
           4.f*(steps-c.progress)>c.rangeMetres+.1f) return false;
        if(a.reading()) c.route.resize(steps);
        auto prev=c.tile;
        for(auto it=c.route.rbegin();it!=c.route.rend();++it) {
            auto& p=*it;
            a(p[0],p[1]);
            if(!a.good() || !validRoad(p) || abs(p[0]-prev[0])+abs(p[1]-prev[1])!=1) return false;
            if(it==c.route.rbegin() && c.progress>0.f &&
               (p[0]-prev[0]!=c.direction[0] || p[1]-prev[1]!=c.direction[1])) return false;
            prev=p;
        }
        if(!a.reading()) continue;
        if(c.passenger==PlayerPassenger) {
            if(Riding() || m_Interior.model>=0 || std::hypot(m_PlayerX-c.X(),m_PlayerY-c.Y())>.01f) return false;
            m_Riding=i;
            m_Destination={float(c.destination[0]),float(c.destination[1]),0,L"입력한 목적지",L"",Landmark};
        } else if(c.passenger>=0) {
            auto& n=m_Residents[c.passenger];
            if(n.car>=0 || !n.IsAutonomous() || n.interior.model>=0 ||
               std::hypot(n.worldX-c.X(),n.worldY-c.Y())>.01f) return false;
            n.car=i;
        }
    }
    return a.good();
}

template<class Archive> bool PrototypeWorld::ArchiveProgress(Archive& a)
{
    // Retired guardian fields occupy these slots in existing saves.
    float unusedHealth=0.f,unusedCooldown=0.f;
    bool retired=true;
    // Reserved slots preserve the layout of historical save files.
    float obsolete[3]={};
    bool unusedPlayerSlot=false;
    int unused[3]={};
    a(m_PlayerX,m_PlayerY,m_PlayerFloor,m_PlayerElevation,m_PlayerUsesBuildingSurface,m_PlayerFacing,
      m_Health,m_Stamina,m_Thirst,m_Contamination,obsolete[0],obsolete[1],obsolete[2],
      unused[0],unused[1],m_Weapons.ammo,m_Weapons.reserve,unused[2],unusedPlayerSlot,m_Weapons.hasGun,
      m_Weapons.reloading,m_Weapons.reloadRemaining,unusedHealth,unusedCooldown,retired,m_NpcConversationCount,
      m_WorldSeconds,m_GatherReadyAt,m_HasGatheringTool,m_CrateWorkshop,m_PublicKnowledge,m_PlayerDiscovery,
      m_KnowsMorse,m_KnowsEnglish,m_RadioCount,m_MorseCount,m_JournalIndex);
    auto target=[&](InteriorTarget& t) {
        a(t.model,t.x,t.y,t.facingX,t.facingY,t.facility,t.index);
        return a.good() && (t.model==-1 || (t.model>=0 && t.model<ModularBuildings::ModelCount && t.index>=0 &&
            size_t(t.index)<(t.facility?m_Facilities.size():m_Buildings.size())));
    };
    if(!target(m_Interior) || m_CrateWorkshop< -1 || m_CrateWorkshop>=int(m_Facilities.size()+m_Buildings.size())) return false;
    for(int i=0;i<ItemArt::Water;++i) {
        a(m_Resources[i]);
        if(!a.good() || m_Resources[i]<0 || m_Resources[i]>kMaxStoredCount) return false;
    }
    for(auto& value:m_DistrictStores[WorkshopDistrict()]) a(value);
    for(auto& value:m_Knowledge) {a(value); if(value<0 || value>2) return false;}
    for(auto& item:m_Loot) a(item.worldX,item.worldY,item.collected);
    if(!a.expect(m_Facilities.size())) return false;
    for(auto& site:m_Facilities) {
        int x=site.x,y=site.y,type=site.type;
        a(x,y,type,site.exteriorObserved,site.signRead,site.inspected,site.reported,site.studied,site.inspections,
          site.stock.resourceTaken,site.stock.resourceReadyAt,site.crateCount,site.storedCrops);
        if(x!=site.x || y!=site.y || type!=site.type || site.crateCount<0 || site.crateCount>INT_MAX/12 ||
           site.storedCrops<0 || site.storedCrops>site.crateCount*12) return false;
    }
    if(!a.expect(m_Villages.size())) return false;
    for(auto& village:m_Villages) a(village.food,village.materials,village.improvements);
    if(!a.expect(m_Residents.size())) return false;
    for(auto& npc:m_Residents) {
        a(npc.worldX,npc.worldY,npc.relationship,npc.personalKnowledge,npc.workDone,npc.crateWorkshop,
          npc.crateOrderPending,npc.goalX,npc.goalY,npc.rethinkAt,npc.elevation,npc.floor,npc.usesBuildingSurface);
        if(!target(npc.interior) || npc.crateWorkshop< -1 || npc.crateWorkshop>=int(m_Facilities.size()+m_Buildings.size()) ||
           (npc.crateOrderPending && npc.crateWorkshop<0)) return false;
        size_t count=npc.knownNews.size(); a(count);
        if(!a.good() || count>20) return false;
        npc.knownNews.resize(count);
        for(auto& news:npc.knownNews) a(news);
    }
    size_t doors=m_InteriorDoors.size(); a(doors);
    if(!a.good() || doors>m_Facilities.size()+m_Buildings.size()) return false;
    auto it=m_InteriorDoors.begin();
    for(size_t i=0;i<doors;++i) {
        DoorMotion motion;
        if(!a.reading()) motion=(it++)->second;
        if(!target(motion.target) || motion.target.index<0) return false;
        a(motion.progress,motion.opening);
        if(!a.good() || !(motion.progress>=0.f && motion.progress<=1.f)) return false;
        if(a.reading()) {
            unsigned key=unsigned(motion.target.index)*2u+unsigned(motion.target.facility);
            if(!m_InteriorDoors.emplace(key,motion).second) return false;
        }
    }
    return a.good();
}

template<class Archive>
bool PrototypeWorld::ArchiveInventoryRange(Archive& archive,int first,int last)
{
    const auto supplies=[&](PlayerInventory& items) {
        for(int i=first;i<=last;++i) {
            archive(items[i]);
            if(!archive.good() || items[i]<0 || items[i]>kMaxStoredCount) return false;
        }
        return true;
    };
    if(!supplies(m_Resources)) return false;
    // Locker IDs already appear in the base archive. Use the same stable order on load and save.
    std::vector<int> addresses;
    for(const auto& locker:m_PlayerLockers) addresses.push_back(locker.first);
    std::sort(addresses.begin(),addresses.end());
    for(const int address:addresses) if(!supplies(m_PlayerLockers.at(address))) return false;
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveFarming(Archive& archive)
{
    if(!ArchiveInventoryRange(archive,ItemArt::Seed,ItemArt::Seed)) return false;
    const int cropType=TypeId(WorldContent::FacilityType::CropProduction);
    const float phaseSeconds=ResourceFor(cropType).renewal*.5f;
    const auto archivePlot=[&](CropPlot& plot) {
        int stage=int(plot.stage);
        archive(stage,plot.readyAt);
        if(!archive.good() || stage<int(CropStage::Empty) || stage>int(CropStage::Growing) ||
           !(plot.readyAt>=0.f && plot.readyAt<=m_WorldSeconds+phaseSeconds) ||
           (stage==int(CropStage::Empty) && plot.readyAt!=0.f)) return false;
        plot.stage=CropStage(stage);
        return true;
    };
    for(auto& site:m_Facilities) {
        if(site.type!=cropType) continue;
        archive(site.seedCacheTaken);
        if(!archivePlot(site.playerCropPlot)) return false;
    }
    for(auto& npc:m_Residents) {
        archive(npc.hasCropSeed);
        if(!archivePlot(npc.cropPlot)) return false;
        if(npc.cropPlot.stage!=CropStage::Empty && (npc.hasCropSeed || npc.field<0)) return false;
    }
    return archive.good();
}

template<class Archive>
bool PrototypeWorld::ArchivePowerSystems(Archive& archive)
{
    if(!ArchiveInventoryRange(archive,ItemArt::Shaft,ItemArt::Shaft) ||
       !ArchiveInventoryRange(archive,ItemArt::EmptyCell,ItemArt::EmptyCell)) return false;
    const int powerType=TypeId(WorldContent::FacilityType::IntegratedPowerFacility);
    const int dailyCapacity=WorldContent::kSiteBalance[powerType].restoredPerDay;
    for(auto& site:m_Facilities) {
        if(site.type!=powerType) continue;
        archive(site.powerRestored,site.powerChargeDay,site.powerChargesToday);
        if(!archive.good() || site.powerChargesToday<0 || site.powerChargesToday>dailyCapacity ||
           !(site.powerChargeDay>=-1.f && site.powerChargeDay<=DayLighting::WorldDay(m_WorldSeconds)) ||
           site.powerChargeDay!=std::floor(site.powerChargeDay) ||
           ((site.powerChargeDay==-1.f)!=(site.powerChargesToday==0)) ||
           (!site.powerRestored && site.powerChargesToday!=0)) return false;
    }
    return archive.good();
}

template<class Archive>
bool PrototypeWorld::ArchiveSuccession(Archive& archive)
{
    const int population=int(m_Residents.size());
    const int addresses=int(m_Facilities.size()+m_Buildings.size());
    const auto validResident=[&](int id) {return id>=-1 && id<population;};
    archive(m_ControlledResident,m_WorldEnded,m_HasDrill);
    if(!archive.good() || !validResident(m_ControlledResident) || m_WorldEnded!=IsIncapacitated()) return false;
    for(auto& npc:m_Residents) {
        archive(npc.health,npc.wasPlayer);
        if(!archive.good() || !(npc.health>=0.f && npc.health<=100.f)) return false;
    }
    if(m_ControlledResident>=0 &&
       (!m_Residents[m_ControlledResident].wasPlayer ||
        (m_Residents[m_ControlledResident].health==0.f)!=m_WorldEnded)) return false;
    if(m_WorldEnded && std::any_of(m_Residents.begin(),m_Residents.end(),[](const auto& npc) {
        return npc.IsAutonomous();
    })) return false;

    for(auto& shop:m_CityWorkshops) {
        archive(shop.cellOwner);
        if(!archive.good() || !validResident(shop.cellOwner)) return false;
    }
    size_t count=m_Remains.size();
    archive(count);
    if(!archive.good() || count>size_t(population)+1) return false;
    m_Remains.resize(count);
    std::vector<bool> seen(size_t(population)+1);
    const auto position=[&](MovementLocation& loc) {
        auto& room=loc.interior;
        archive(loc.x,loc.y,loc.elevation,loc.floor,loc.usesBuildingSurface,
            room.model,room.x,room.y,room.facingX,room.facingY,room.facility,room.index);
        if(!archive.good() || !(std::abs(loc.x)<=kWorldExtent && std::abs(loc.y)<=kWorldExtent &&
           loc.elevation>=0.f && loc.elevation<=64.f) || loc.floor<0 || loc.floor>16 ||
           room.model<-1 || room.model>=ModularBuildings::ModelCount) return false;
        if(room.model<0) return room.index==-1 && loc.floor==0;
        const auto sites=room.facility?m_Facilities.size():m_Buildings.size();
        return loc.usesBuildingSurface && room.index>=0 && size_t(room.index)<sites;
    };
    const auto inventory=[&](PlayerInventory& items) {
        for(int slot=0;slot<=ItemArt::EmptyCell;++slot) {
            auto& value=items[slot];
            archive(value);
            if(!archive.good() || value<0 || value>kMaxStoredCount ||
               (slot>ItemArt::Chip && slot<ItemArt::Shaft && value)) return false;
        }
        return true;
    };
    for(auto& body:m_Remains) {
        archive(body.resident);
        if(!archive.good() || !validResident(body.resident) || seen[body.resident+1] ||
           (body.resident>=0 && m_Residents[body.resident].health>0.f)) return false;
        seen[body.resident+1]=true;
        if(!position(body.body) || !position(body.bag)) return false;
        bool unusedBodySlot=false;
        int obsoletePart=0;
        archive(body.hadBackpack,body.gatheringTool,body.drill,body.discovery,body.morse,body.english,
            unusedBodySlot,body.weapons.hasGun,body.weapons.ammo,body.weapons.reserve,obsoletePart);
        if(!archive.good() || body.discovery<0 || body.weapons.ammo<0 ||
           body.weapons.ammo>PlayerWeapons::MagazineSize || body.weapons.reserve<0 ||
           obsoletePart<0 || !inventory(body.items)) return false;
        for(auto& level:body.knowledge) {
            archive(level);
            if(!archive.good() || level<0 || level>2) return false;
        }
        size_t lockers=body.lockers.size();
        archive(lockers);
        if(!archive.good() || lockers>size_t(addresses)) return false;
        if(archive.reading()) {
            for(size_t i=0;i<lockers;++i) {
                int site=-1;
                archive(site);
                if(site<0 || site>=addresses || body.lockers.count(site) || !inventory(body.lockers[site])) return false;
            }
        } else {
            for(auto& entry:body.lockers) {
                int site=entry.first;
                archive(site);
                if(site<0 || site>=addresses || !inventory(entry.second)) return false;
            }
        }
        size_t studied=body.studiedSites.size(),plots=body.plots.size();
        archive(studied,plots);
        if(!archive.good() || studied>size_t(addresses) || plots>m_Facilities.size()) return false;
        body.studiedSites.resize(studied);
        for(auto& site:body.studiedSites) {
            archive(site);
            if(!archive.good() || site<0 || site>=addresses) return false;
        }
        body.plots.resize(plots);
        for(auto& entry:body.plots) {
            int stage=int(entry.second.stage);
            archive(entry.first,stage,entry.second.readyAt);
            if(!archive.good() || entry.first<0 || size_t(entry.first)>=m_Facilities.size() ||
               m_Facilities[entry.first].type!=TypeId(WorldContent::FacilityType::CropProduction) ||
               stage<int(CropStage::Sprouting) || stage>int(CropStage::Growing) ||
               !std::isfinite(entry.second.readyAt) || entry.second.readyAt<0.f) return false;
            entry.second.stage=CropStage(stage);
        }
    }
    if(m_WorldEnded && !seen[m_ControlledResident+1]) return false;
    if(!m_WorldEnded && seen[m_ControlledResident+1]) return false;
    for(const auto& shop:m_CityWorkshops)
        if(shop.stage==WorkshopStage::Powered && shop.cellOwner!=m_ControlledResident && !seen[shop.cellOwner+1]) return false;
    return archive.good();
}

template<class Archive>
bool PrototypeWorld::ArchiveHomeVisits(Archive& archive)
{
    int policy=int(m_HomePolicy),stage=int(m_HomeVisitor.stage);
    auto& visit=m_HomeVisitor;
    archive(m_StarterHome,policy,m_GuestHome,m_GuestEntered,m_GuestBed,m_TrespassReported,
        m_NextHomeVisit,visit.resident,visit.home,stage,visit.until);
    const auto isHouse=[&](int address) {
        const int index=address-int(m_Facilities.size());
        return index>=0 && size_t(index)<m_Buildings.size() &&
            m_Buildings[index].appearance==TypeId(WorldContent::FacilityType::DetachedResidence);
    };
    if(!archive.good() || (m_StarterHome!=-1 && !isHouse(m_StarterHome)) ||
       (m_GuestHome!=-1 && !isHouse(m_GuestHome)) || (m_GuestBed && !m_GuestEntered) ||
       (m_GuestEntered && (m_GuestHome<0 || m_GuestHome!=HomeAddress(m_Interior))) ||
       policy<int(HomePolicy::ByPermission) || policy>int(HomePolicy::Restricted) ||
       !(m_NextHomeVisit>=0.f && m_NextHomeVisit<=m_WorldSeconds+90.f) ||
       visit.resident< -1 || visit.resident>=int(m_Residents.size()) ||
       (visit.resident>=0 ? !isHouse(visit.home) : visit.home!=-1) ||
       stage<int(HomeVisit::Approaching) || stage>int(HomeVisit::Leaving) ||
       !(visit.until>=0.f && visit.until<=m_WorldSeconds+100.f)) return false;
    m_HomePolicy=HomePolicy(policy);
    visit.stage=HomeVisit(stage);
    size_t remaining=visit.route.size();
    archive(remaining);
    if(!archive.good() || remaining>24 || (remaining && visit.resident<0)) return false;
    visit.route.resize(remaining);
    for(auto& tile:visit.route) {
        archive(tile[0],tile[1]);
        if(!archive.good() || tile[0]<-kWorldExtent || tile[0]>kWorldExtent ||
           tile[1]<-kWorldExtent || tile[1]>kWorldExtent) return false;
    }
    for(auto& npc:m_Residents) archive(npc.warnedIntruder);
    return archive.good();
}

template<class Archive>
bool PrototypeWorld::ArchiveOreOrders(Archive& archive)
{
    for(auto& shop:m_CityWorkshops) {
        int state=int(shop.oreOrder);
        archive(state);
        if(!archive.good() || state<int(OreOrder::None) || state>int(OreOrder::Ready)) return false;
        if(state!=int(OreOrder::None) &&
           (m_WorldEnded || shop.site<0 || shop.stage<WorkshopStage::Powered)) return false;
        if(state==int(OreOrder::Pending) && (shop.worker<0 || !m_Residents[shop.worker].IsAutonomous())) return false;
        shop.oreOrder=OreOrder(state);
    }
    return archive.good();
}

template<class Archive>
bool PrototypeWorld::ArchiveHomeLayout(Archive& archive)
{
    const auto home=HomeEntrance(PlayerHome());
    for(auto& spot:m_HomeSpots) {
        archive(spot.floor,spot.feet.x,spot.feet.y,spot.feet.z);
        if(!archive.good() || spot.floor< -1 || spot.floor>16 ||
           !(std::abs(spot.feet.x)<=256.f && std::abs(spot.feet.y)<=256.f &&
             spot.feet.z>=0.f && spot.feet.z<=64.f)) return false;
        if(spot.floor>=0 && archive.reading() && !IsValidHomeSpot(home,spot))
            spot={}; // A remodeled interior can change its floor without invalidating the save.
    }
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveHousehold(Archive& archive)
{
    if(!ArchiveInventoryRange(archive,ItemArt::CleanCloth,ItemArt::Count-1)) return false;
    // Old remains are stored with the original inventory width through EmptyCell.
    // Append the new portion in stable locker order without changing that layout.
    const auto tail=[&](PlayerInventory& items) {
        for(int i=ItemArt::CleanCloth;i<ItemArt::Count;++i) {
            archive(items[i]);
            if(!archive.good() || items[i]<0 || items[i]>kMaxStoredCount) return false;
        }
        return true;
    };
    for(auto& remains:m_Remains) {
        if(!tail(remains.items)) return false;
        std::vector<int> keys;
        for(const auto& locker:remains.lockers) keys.push_back(locker.first);
        std::sort(keys.begin(),keys.end());
        for(int key:keys) if(!tail(remains.lockers.at(key))) return false;
    }
    archive(m_FlashlightCharge,m_FlashlightOn,m_Outfit,m_CookUntil,m_Recipe,m_FavoriteRecipe);
    const auto valid=[](int id) {return id>=-1 && id<HouseholdRecipeCount();};
    if(!archive.good() || !valid(m_Recipe) || !valid(m_FavoriteRecipe) ||
       !(m_FlashlightCharge>=0.f && m_FlashlightCharge<=100.f) ||
       (m_Outfit!=-1 && m_Outfit!=ItemArt::Jacket && m_Outfit!=ItemArt::Workwear && m_Outfit!=ItemArt::Boots) ||
       !(m_CookUntil>=0.f && m_CookUntil<=m_WorldSeconds+DayLighting::SecondsPerDay)) return false;
    if(archive.reading()) {
        if(m_Outfit>=0 && !m_Resources[m_Outfit]) m_Outfit=-1;
        if(!m_Resources[ItemArt::Flashlight] || !m_FlashlightCharge) m_FlashlightOn=false;
    }
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveGear(Archive& archive)
{
    const auto lampList=[&](std::vector<float>& lamps,int owned) {
        size_t count=lamps.size();
        archive(count);
        if(!archive.good() || owned<0 || count>size_t(owned) || count>100000u) return false;
        lamps.resize(count);
        for(auto& charge:lamps) {
            archive(charge);
            if(!archive.good() || !(charge>=0.f && charge<=100.f)) return false;
        }
        return true;
    };
    const auto lockerLamps=[&](LampStorage& stored,const PersonalLockers& lockers) {
        std::vector<int> ids;
        for(const auto& entry:lockers) if(entry.second[ItemArt::Flashlight]) ids.push_back(entry.first);
        std::sort(ids.begin(),ids.end());
        for(int id:ids) if(!lampList(stored[id],lockers.at(id)[ItemArt::Flashlight])) return false;
        return true;
    };
    const auto tools=[&](int& pick,int& drill) {
        archive(pick,drill);
        return archive.good() && pick>=0 && pick<=kPickLife && drill>=0 && drill<=kDrillLife;
    };
    if(!m_Resources[ItemArt::Flashlight] && m_FlashlightCharge>0.f) return false;
    if(!tools(m_ToolUses,m_DrillUses) || !lampList(m_SpareLamps,(std::max)(0,m_Resources[ItemArt::Flashlight]-1)) ||
       !lockerLamps(m_LockerLamps,m_PlayerLockers)) return false;
    for(auto& body:m_Remains) {
        if(!tools(body.toolUses,body.drillUses) || !lampList(body.lamps,body.items[ItemArt::Flashlight]) ||
           !lockerLamps(body.lockerLamps,body.lockers)) return false;
    }
    size_t count=m_Dropped.size();
    archive(count,m_NextDrop);
    if(!archive.good() || count>kDropLimit || m_NextDrop<1) return false;
    m_Dropped.resize(count);
    int previous=0;
    for(auto& drop:m_Dropped) {
        auto& loc=drop.location;
        auto& room=loc.interior;
        archive(drop.id,drop.item,drop.charge,loc.x,loc.y,loc.elevation,loc.floor,loc.usesBuildingSurface,
            room.model,room.x,room.y,room.facingX,room.facingY,room.facility,room.index);
        if(!archive.good() || drop.id<=previous || drop.id>=m_NextDrop || drop.item<0 || drop.item>=ItemArt::Count ||
           (drop.item>ItemArt::Chip && drop.item<ItemArt::Shaft) ||
           !(drop.charge>=0.f && drop.charge<=100.f) || (drop.item!=ItemArt::Flashlight && drop.charge!=0.f) ||
           !(std::abs(loc.x)<=kWorldExtent && std::abs(loc.y)<=kWorldExtent && loc.elevation>=0.f && loc.elevation<=64.f) ||
           loc.floor<0 || loc.floor>16 || room.model<-1 || room.model>=ModularBuildings::ModelCount) return false;
        previous=drop.id;
        if(room.model<0) {
            if(room.index!=-1 || loc.floor!=0) return false;
        } else {
            if(!loc.usesBuildingSurface || room.index<0 ||
                size_t(room.index)>=(room.facility?m_Facilities.size():m_Buildings.size())) return false;
            const auto actual=HomeEntrance(HomeAddress(room));
            if(actual.model!=room.model) return false;
            room=actual;
        }
    }
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveJobs(Archive& archive)
{
    if(!archive.expect(m_Residents.size())) return false;
    std::vector<int> occupied;
    for(auto& npc:m_Residents) {
        archive(npc.jobSite,npc.jobTask,npc.jobProgress,npc.nextShift);
        if(!archive.good() || npc.jobSite< -1 || npc.jobSite>=int(m_Facilities.size()+m_Buildings.size()) ||
           npc.jobTask<0 || npc.jobTask>RefineOre || (npc.jobSite<0 && npc.jobTask!=0) ||
           !(npc.jobProgress>=0.f && npc.jobProgress<kBenchDuration) || (npc.jobTask==LeavingShop && npc.jobProgress!=0.f) ||
           !(npc.nextShift>=0.f && std::isfinite(npc.nextShift))) return false;
        if(npc.jobSite<0) continue;
        if((npc.jobSite!=npc.crateWorkshop && npc.jobSite!=m_CityWorkshops[npc.village].site) ||
           std::find(occupied.begin(),occupied.end(),npc.jobSite)!=occupied.end()) return false;
        occupied.push_back(npc.jobSite);
        const auto target=HomeEntrance(npc.jobSite);
        if(target.model<0 || (npc.jobProgress>0.f && npc.interior.model<0)) return false;
        if(npc.interior.model>=0 && (npc.interior.facility!=target.facility || npc.interior.index!=target.index ||
           npc.interior.model!=target.model || npc.floor!=0)) return false;
    }
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveSocial(Archive& archive)
{
    auto validTime=[&](float time) {return time==-1.f || (time>=0.f && time<=m_WorldSeconds);};
    auto validItem=[](int item) {
        return item==-1 || item==ItemArt::Wood || item==ItemArt::Crop || item==ItemArt::Water ||
            item==ItemArt::Scrap || item==ItemArt::MachinePart || item==ItemArt::Ration ||
            item==ItemArt::MedicalSupplies || item==ItemArt::Fiber;
    };
    auto memory=[&](SocialMemory& s) {
        archive(s.trust,s.closeness,s.respect,s.caution,s.gratitude,s.grievance,s.dependence,s.reputation,s.mood,
            s.agedAt,s.lastTalk,s.lastReward,s.lastTrade,s.lastRefusal,s.lastApology,s.lastItem,s.lastGiftCount,
            s.lastGift,s.requestedItem,s.promisedUntil,s.cropDebt);
        if(!archive.good() || s.agedAt<0.f || !validTime(s.agedAt) || !validTime(s.lastTalk) ||
           !validTime(s.lastReward) || !validTime(s.lastTrade) || !validTime(s.lastRefusal) ||
           !validTime(s.lastApology) || !validTime(s.lastGift) || !validItem(s.lastItem) ||
           !validItem(s.requestedItem) || s.lastGiftCount<0 || s.lastGiftCount>100 || s.cropDebt<0 ||
           (s.promisedUntil!=-1.f && (s.requestedItem<0 || !(s.promisedUntil>=0.f &&
            s.promisedUntil<=m_WorldSeconds+DayLighting::SecondsPerDay)))) return false;
        for(int value:{s.trust,s.reputation,s.mood}) if(value< -100 || value>100) return false;
        for(int value:{s.closeness,s.respect,s.caution,s.gratitude,s.grievance,s.dependence})
            if(value<0 || value>100) return false;
        float latest=m_WorldSeconds;
        for(auto& entry:s.history) {
            int kind=int(entry.event);
            archive(kind,entry.item,entry.change,entry.at);
            if(!archive.good() || kind<0 || kind>=int(SocialEvent::Count) || !validItem(entry.item) ||
               !validTime(entry.at) || entry.at>latest || (entry.at<0.f)!=(kind==0) ||
               entry.change< -200 || entry.change>200) return false;
            latest=entry.at;
            entry.event=SocialEvent(kind);
        }
        return true;
    };
    if(!archive.expect(m_Residents.size())) return false;
    for(auto& npc:m_Residents)
        if(npc.relationship< -100 || npc.relationship>100 || !memory(npc.social)) return false;
    size_t count=m_PeerMemories.size();
    archive(count);
    if(!archive.good() || count>m_Residents.size()*(m_Residents.size()+1)) return false;
    auto it=m_PeerMemories.begin();
    for(size_t i=0;i<count;++i) {
        int observer=0,subject=0;
        PeerMemory record;
        if(!archive.reading()) {
            observer=it->first.first;subject=it->first.second;record=it->second;++it;
        }
        archive(observer,subject,record.liking);
        if(!archive.good() || observer<0 || observer>=int(m_Residents.size()) ||
           subject< -1 || subject>=int(m_Residents.size()) || observer==subject ||
           record.liking< -100 || record.liking>100 || !memory(record.social)) return false;
        if(archive.reading() && !m_PeerMemories.emplace(std::make_pair(observer,subject),record).second) return false;
    }
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveFoodStack(Archive& a,Condition& age,int item,int count)
{
    if(!a.reading()) age.Sync(item,count);
    if(!count) return true;
    auto& rows=age.lots[item];
    int n=int(rows.size());
    a(n);
    if(!a.good() || n<1 || n>count || n>kMaxStoredCount) return false;
    if(a.reading()) rows.clear();
    float last=1.f;
    for(int i=0;i<n;++i) {
        Lot lot=a.reading()?Lot{}:rows[i];
        a(lot.age,lot.count);
        if(!a.good() || !(lot.age>=0.f && lot.age<=last && lot.age<1.f) ||
           lot.count<1 || lot.count>count) return false;
        count-=lot.count;last=lot.age;
        if(a.reading()) rows.push_back(lot);
    }
    age[item]=rows.front().age;
    return count==0;
}

template<class Archive>
bool PrototypeWorld::ArchiveContainers(Archive& a)
{
    const int sites=int(m_Facilities.size()+m_Buildings.size());
    int n=0;
    if(!a.reading()) for(const auto& entry:m_Containers)
        if(std::any_of(entry.second.items.begin(),entry.second.items.end(),[](int v){return v!=0;})) ++n;
    a(n);
    if(!a.good() || n<0 || n>65536) return false;
    auto fields=[&](Container& box) {
        a(box.asset);
        if(!a.good() || box.asset<0 || box.asset>=SupplyMesh::AssetCount || !SupplyMesh::isContainer(box.asset)) return false;
        int types=0;
        for(int i=0;i<ItemArt::Count;++i) {
            int& count=box.items[i];
            a(count);
            if(!a.good() || count<0 || count>kMaxStoredCount) return false;
            if(!count) continue;
            if((i>ItemArt::Chip && i<ItemArt::Shaft) || (box.asset==SupplyMesh::Fridge && !FridgeItem(i))) return false;
            if(ShelfDays(i)) {
                if(!ArchiveFoodStack(a,box.age,i,count)) return false;
            } else {
                a(box.age[i]);
                if(!a.good() || !(box.age[i]>=0.f && box.age[i]<1.f)) return false;
            }
            ++types;
        }
        if(!types || box.items[ItemArt::Flashlight]>100000 || !a.expect(box.items[ItemArt::Flashlight])) return false;
        if(a.reading()) box.lamps.resize(box.items[ItemArt::Flashlight]);
        if(int(box.lamps.size())!=box.items[ItemArt::Flashlight]) return false;
        for(float& charge:box.lamps) {
            a(charge);
            if(!a.good() || !(charge>=0.f && charge<=100.f)) return false;
        }
        return true;
    };
    if(a.reading()) {
        m_Containers.clear();
        for(int i=0;i<n;++i) {
            BoxKey key;
            a(key.first,key.second);
            if(!a.good() || key.first<0 || key.first/17>=sites || key.second<0 || key.second>4096 ||
               m_Containers.count(key) || !fields(m_Containers[key])) return false;
        }
    } else for(auto& entry:m_Containers) {
        if(std::none_of(entry.second.items.begin(),entry.second.items.end(),[](int v){return v!=0;})) continue;
        auto key=entry.first;
        a(key.first,key.second);
        if(!fields(entry.second)) return false;
    }
    // A site's shared stock already includes NPC withdrawals. Only the
    // distribution of player withdrawals is additional save data.
    for(int site=0;site<sites;++site) {
        auto work=GetWorkSite(site);
        if(!work.stock.resourceTaken) continue;
        int left=work.stock.resourceTaken;
        for(int& amount:work.stock.collected) {
            a(amount);
            if(!a.good() || amount<0 || amount>left) return false;
            left-=amount;
        }
    }
    return a.good();
}

template<class Archive>
bool PrototypeWorld::ArchiveLots(Archive& a)
{
    auto stack=[&](Condition& age,int item,int count) {return ArchiveFoodStack(a,age,item,count);};
    auto batches=[&](Condition& age,const PlayerInventory& stock) {
        for(int i=0;i<ItemArt::Count;++i)
            if(ShelfDays(i) && !stack(age,i,stock[i])) return false;
        return true;
    };
    auto stores=[&](LockerCondition& ages,const PersonalLockers& lockers) {
        std::vector<int> ids;
        for(const auto& l:lockers) ids.push_back(l.first);
        std::sort(ids.begin(),ids.end());
        for(int site:ids) if(!batches(ages[site],lockers.at(site))) return false;
        return true;
    };
    if(!batches(m_Age,m_Resources) || !stores(m_StoredAge,m_PlayerLockers)) return false;
    for(auto& r:m_Remains)
        if(!batches(r.age,r.items) || !stores(r.storedAge,r.lockers)) return false;
    const int base=int(m_Facilities.size());
    for(int i=0;i<base+int(m_Buildings.size());++i) {
        const int n=i<base?m_Facilities[i].storedCrops:m_Buildings[i-base].storedCrops;
        if(n && !stack(m_CrateAge[i],ItemArt::Crop,n)) return false;
    }
    a(m_Hypothesis,m_CheckedPredictions);
    if(!a.good() || m_Hypothesis<0 || m_Hypothesis>1 || m_CheckedPredictions>3) return false;
    for(int i=0;i<int(m_Transcripts.size());++i) {
        int& id=m_Transcripts[i];a(id);
        if(!a.good() || id< -1 || id>=base+int(m_Buildings.size())) return false;
        if(id>=0 && (TraceType(id<base?m_Facilities[id].type:m_Buildings[id-base].appearance)!=i ||
            !SiteInspected(id))) return false;
    }
    return true;
}

template<class Archive>
bool PrototypeWorld::ArchiveDetails(Archive& a)
{
    auto condition=[&](Condition& values) {
        for(float& f:values) {
            a(f);
            if(!a.good() || !(f>=0.f && f<1.f)) return false;
        }
        return true;
    };
    auto stored=[&](PersonalLockers& lockers,LockerCondition& ages) {
        if(!a.expect(lockers.size())) return false;
        if(a.reading()) ages.clear();
        for(auto& entry:lockers) {
            int site=entry.first;
            a(site);
            if(!a.good() || !lockers.count(site) || (a.reading() && ages.count(site))) return false;
            if(!condition(ages[site])) return false;
        }
        return true;
    };
    a(m_LastAging,m_FirstSteps);
    if(!a.good() || !(m_LastAging>=0.f && m_LastAging<=m_WorldSeconds) || m_FirstSteps>63 ||
       !condition(m_Age) || !stored(m_PlayerLockers,m_StoredAge) || !a.expect(m_Remains.size())) return false;
    for(auto& r:m_Remains) if(!condition(r.age) || !stored(r.lockers,r.storedAge)) return false;
    if(!a.expect(m_Dropped.size())) return false;
    for(auto& d:m_Dropped) {
        a(d.age);
        if(!a.good() || !(d.age>=0.f && d.age<1.f)) return false;
    }
    int count=int(m_Placements.size());
    a(count);
    if(!a.good() || count<0 || count>16384) return false;
    if(a.reading()) {
        m_Placements.clear();
        for(int i=0;i<count;++i) {
            int room=-1,index=-1;
            Placement at{};
            a(room,index,at.asset,at.x,at.y);
            if(!a.good() || room<0 || room/17>=int(m_Facilities.size()+m_Buildings.size()) ||
               index<0 || index>4096 || at.asset<0 || at.asset>4096 ||
               !(std::abs(at.x)<=100000 && std::abs(at.y)<=100000) ||
               !m_Placements.emplace(std::make_pair(room,index),at).second) return false;
        }
        m_DecorKey=-1;
    } else for(auto& pair:m_Placements) {
        int room=pair.first.first,index=pair.first.second;
        a(room,index,pair.second.asset,pair.second.x,pair.second.y);
    }
    count=int(m_Notices.size());
    a(count);
    if(!a.good() || count<0 || count>42) return false;
    if(a.reading()) m_Notices.resize(count);
    for(auto& notice:m_Notices) {
        int length=int(notice.text.size());
        a(notice.minute,length);
        if(!a.good() || notice.minute<0 || length<1 || length>90) return false;
        if(a.reading()) notice.text.resize(length);
        for(auto& c:notice.text) {
            unsigned code=c;
            a(code);
            if(!a.good() || !code || code>65535) return false;
            c=wchar_t(code);
        }
    }
    count=int(m_Landmarks.size());
    a(count);
    if(!a.good() || count<0 || count>int(m_Residents.size())+32) return false;
    if(a.reading()) m_Landmarks.resize(count);
    float last=0.f;
    for(auto& e:m_Landmarks) {
        int kind=int(e.kind);
        a(e.at,e.city,e.person,kind);
        if(!a.good() || !(e.at>=last && e.at<=m_WorldSeconds) || e.city<0 || e.city>=int(m_CityWorkshops.size()) ||
           e.person< -1 || e.person>=int(m_Residents.size()) || kind<0 || kind>=int(Milestone::Count)) return false;
        last=e.at;e.kind=Milestone(kind);
    }
    return a.good();
}
