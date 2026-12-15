#include "stdafx.h"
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

namespace {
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

uint32_t Checksum(const std::string& payload) {
    uint32_t result=2166136261u;
    for(unsigned char c:payload) result=(result^c)*16777619u;
    return result;
}
constexpr int kCurrentSaveVersion = 58;
constexpr int kMaxSaveBytes=16*1024*1024;
constexpr int kMaxStoredCount=1000000;

bool ReadSaveFile(const std::wstring& path,int& format,std::string& data);

bool WriteSaveFile(const std::wstring& path,const std::string& data) {
    {
        // Protect damaged saves from the former backpack-only format. Valid saves can be migrated.
        std::ifstream existing(path,std::ios::binary);
        constexpr char backpackV22[]="REASCEND-22 ", backpackV23[]="REASCEND-23 ";
        char prefix[sizeof(backpackV22)]{};
        if(existing.read(prefix,sizeof(prefix)-1) &&
           (std::strcmp(prefix,backpackV22)==0 || std::strcmp(prefix,backpackV23)==0)) {
            int previousFormat=0;
            std::string previousPayload;
            if(!ReadSaveFile(path,previousFormat,previousPayload)) return false;
        }
    }
    // Keep the last readable file intact if a new payload exceeds the reader's limit.
    const auto header="REASCEND-"+std::to_string(kCurrentSaveVersion)+" "+std::to_string(Checksum(data))+"\n";
    if(header.size()+data.size()>kMaxSaveBytes) return false;
    const auto temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
    file << header << data;
    file.close();
    const bool ok=bool(file) && MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    if(!ok) DeleteFileW(temporary.c_str());
    return ok;
}

bool ReadSaveFile(const std::wstring& path,int& format,std::string& data) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if(!file || file.tellg()>kMaxSaveBytes) return false;
    file.seekg(0);
    std::string version;
    uint32_t hash=0;
    if(!(file>>version>>hash) || file.get()!='\n' || version.compare(0,9,"REASCEND-")!=0 ||
       version.size()<10 || version.size()>11 || version[9]=='0') return false;
    int parsed=0;
    for(size_t i=9;i<version.size();++i) {
        if(version[i]<'0' || version[i]>'9') return false;
        parsed=parsed*10+(version[i]-'0');
    }
    if(parsed<1 || parsed>kCurrentSaveVersion) return false;
    data.assign(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
    if(Checksum(data)!=hash) return false;
    format=parsed;
    return true;
}
}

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
        a(c.tile[0],c.tile[1],c.direction[0],c.direction[1],c.fuel,c.passenger,
          c.destination[0],c.destination[1],c.progress,c.stopping,steps);
        if(!a.good() || !validRoad(c.tile) || !(c.fuel>=0 && c.fuel<=TankRange) ||
           !(c.progress>=0 && c.progress<1.f) || steps<0 || steps>int(TankRange/4) ||
           c.passenger<PlayerPassenger || c.passenger>=int(m_Residents.size()) ||
           (c.passenger==EmptyCar)!=(steps==0) || (!steps && c.progress!=0.f) ||
           c.direction[0]< -1 || c.direction[0]>1 || c.direction[1]< -1 || c.direction[1]>1 ||
           abs(c.direction[0])+abs(c.direction[1])!=1) return false;
        if(!steps) continue;
        if(c.destination[0]<-kWorldExtent || c.destination[0]>kWorldExtent ||
           c.destination[1]<-kWorldExtent || c.destination[1]>kWorldExtent ||
           4.f*(steps-c.progress)>c.fuel+.1f) return false;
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
        } else {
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
    int unused[3]={};
    a(m_PlayerX,m_PlayerY,m_PlayerFloor,m_PlayerElevation,m_PlayerUsesBuildingSurface,m_PlayerFacing,
      m_Health,m_Stamina,m_Thirst,m_Contamination,obsolete[0],obsolete[1],obsolete[2],
      unused[0],unused[1],m_Weapons.ammo,m_Weapons.reserve,unused[2],m_Weapons.hasKnife,m_Weapons.hasGun,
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
        int obsoletePart=0;
        archive(body.hadBackpack,body.gatheringTool,body.drill,body.discovery,body.morse,body.english,
            body.weapons.hasKnife,body.weapons.hasGun,body.weapons.ammo,body.weapons.reserve,obsoletePart);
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

bool PrototypeWorld::ValidPersonalState() const
{
    return m_Wetness>=0.f && m_Wetness<=100.f && m_Chill>=0.f && m_Chill<=100.f &&
        m_Stress>=0.f && m_Stress<=100.f &&
        m_RecreationReady>=0.f && m_RecreationReady<=m_WorldSeconds+DayLighting::SecondsPerHour &&
        (!m_Boots || m_Resources[ItemArt::Boots]>0) && m_Outfit!=ItemArt::Boots &&
        (m_HandTool==-1 || (m_HandTool==ItemArt::Pick && m_HasGatheringTool) ||
         (m_HandTool==ItemArt::Drill && HasDrill()));
}

bool PrototypeWorld::SaveGame(const std::wstring& path,bool automatic)
{
    ResolvePlayerDeath();
    std::ostringstream payload;
    payload<<std::setprecision(std::numeric_limits<float>::max_digits10)<<m_WorldSeed<<' ';
    ProgressArchive archive(payload);
    int layout=static_cast<int>(m_Layout);
    bool expanded=m_Residents.size()>m_OriginalResidents;
    archive(layout,expanded);
    const auto write=[&]() -> bool {
        if(path.empty() || m_Guards.empty() || !ValidPersonalState() || !ArchiveProgress(archive)) return false;
        int pumpState=static_cast<int>(m_PumpState);
        archive(m_WaterInspected,m_WaterServings,pumpState,m_PumpReserve);
        int guard=static_cast<int>(m_Guards.front().state);
        archive(guard,m_Guards.front().timer,m_Guards.front().offset);
        archive(m_Guards.front().target);
        for(auto& npc:m_Residents) archive(npc.machineRecovery);
        archive(m_CityWorkshops[m_StartCity].heard);
        for(auto& npc:m_Residents) archive(npc.carriedCrops);
        int stage=static_cast<int>(m_CityWorkshops[m_StartCity].stage);
        archive(stage);
        for(auto& site:m_Facilities)
            if(site.type==TypeId(WorldContent::FacilityType::MineralExtractionSorting)) archive(site.bedrockMined);
        int count=0;
        // Public basins can consume stock before the first Q inspection.
        const auto changed=[](const auto& parcel) {
            return parcel.inspected || parcel.studied || parcel.crateCount || parcel.stock.resourceTaken>0;
        };
        for(const auto& parcel:m_Buildings) if(changed(parcel)) ++count;
        archive(count);
        for(int i=0;i<int(m_Buildings.size());++i) {
            auto& parcel=m_Buildings[i];
            if(changed(parcel)) archive(i,parcel.x,parcel.y,parcel.studied,parcel.stock.resourceTaken,parcel.stock.resourceReadyAt,parcel.inspected,parcel.crateCount,parcel.storedCrops);
        }
        for(int d=0;d<int(m_DistrictStores.size());++d)
            if(d!=WorkshopDistrict()) for(auto& value:m_DistrictStores[d]) archive(value);
        for(auto& village:m_Villages) archive(village.cropBox);
        for(auto& npc:m_Residents) {
            for(auto& item:npc.belongings) archive(item);
            archive(npc.meals,npc.personalCrates,npc.pantry,npc.hunger);
        }
        archive(m_Satiety,m_Fatigue,m_Sleeping);
        size_t lockers=m_PlayerLockers.size();
        archive(lockers);
        for(auto& entry:m_PlayerLockers) {
            int id=entry.first;
            archive(id);
            if(id<0 || size_t(id)>=m_Facilities.size()+m_Buildings.size()) return false;
            for(int i=0;i<ItemArt::Water;++i) {
                if(entry.second[i]<0 || entry.second[i]>kMaxStoredCount) return false;
                archive(entry.second[i]);
            }
        }
        payload<<"\nREGIONS ";
        for(auto& shop:m_CityWorkshops) {
            int stageValue=static_cast<int>(shop.stage);
            archive(shop.site,shop.worker,stageValue,shop.heard);
        }
        size_t guardCount=m_Guards.size();
        archive(guardCount);
        for(auto& machine:m_Guards) {
            int state=static_cast<int>(machine.state);
            archive(machine.district,state,machine.timer,machine.offset,machine.target);
        }
        if(expanded) {
            for(auto& machine:m_Guards) archive(machine.outbound,machine.facingRight,machine.treadPhase);
            for(auto& npc:m_Residents) archive(npc.facing,npc.gaitPhase,npc.walking,npc.stepDistance);
        }
        payload<<"\nMEALS ";
        for(auto& npc:m_Residents) archive(npc.mealsToday);
        payload<<"\nRESIDENT_REST ";
        for(auto& npc:m_Residents) {
            int rest=static_cast<int>(npc.rest);
            archive(npc.fatigue,rest);
        }
        payload<<"\nRESIDENT_SUPPLIES ";
        for(auto& npc:m_Residents) {
            archive(npc.hydration,npc.drinkingWater,npc.homeWater);
            for(auto& stock:npc.homeSupplies) archive(stock);
        }
        payload<<"\nNEIGHBORHOOD_WATER ";
        size_t outletCount=m_NeighborhoodWater.size();
        archive(outletCount);
        for(auto& outlet:m_NeighborhoodWater)
            archive(outlet.stock.resourceTaken,outlet.stock.resourceReadyAt);
        payload<<"\nBACKPACK ";
        bool worn=BackpackEquipped() || m_BackpackState==BackpackState::PickingUp;
        archive(worn);
        if(!worn) {
            auto& ground=m_BackpackGround;
            auto& interior=ground.interior;
            archive(ground.x,ground.y,ground.elevation,ground.floor,ground.usesBuildingSurface,
                interior.model,interior.x,interior.y,interior.facingX,interior.facingY,interior.index,
                interior.facility,m_BackpackFacing);
        }
        payload<<"\nLOOT_INVENTORY ";
        if(!ArchiveInventoryRange(archive,ItemArt::Water,ItemArt::Chip)) return false;
        payload<<"\nPLAYER_SURVIVAL ";
        archive(m_Bleeding,m_WoundRestRemaining);
        payload<<"\nRESIDENT_THREATS ";
        for(auto& npc:m_Residents) archive(npc.threatWait,npc.retreatGuard);
        payload<<"\nFARMING ";
        if(!ArchiveFarming(archive)) return false;
        payload<<"\nPOWER_SYSTEMS ";
        if(!ArchivePowerSystems(archive)) return false;
        payload<<"\nSUCCESSION ";
        if(!ArchiveSuccession(archive)) return false;
        payload<<"\nHOME_VISITS ";
        if(!ArchiveHomeVisits(archive)) return false;
        payload<<"\nBARTER_OFFER ";
        archive(m_HomeVisitor.wantedItem);
        payload<<"\nORE_ORDERS ";
        if(!ArchiveOreOrders(archive)) return false;
        payload<<"\nHOME_LAYOUT ";
        if(!ArchiveHomeLayout(archive)) return false;
        payload<<"\nROOM_SUPPLIES "<<m_TakenSupplies.size()<<' ';
        for(const auto& floor:m_TakenSupplies)
            payload<<floor.first<<' '<<floor.second<<' ';
        payload<<"\nSOCIAL ";
        if(!ArchiveSocial(archive)) return false;
        payload<<"\nREST ";
        archive(m_WakeAt,m_SleepStart,m_SleepStartFatigue,m_SleepOnSofa);
        payload<<"\nMACHINES ";
        archive(m_InjurySite,m_Wrapped,guardCount);
        for(auto& g:m_Guards) archive(g.health,g.salvaged,g.collapseRemaining,g.impactRemaining);
        payload<<"\nJOBS ";
        if(!ArchiveJobs(archive)) return false;
        payload<<"\nHOUSEHOLD ";
        if(!ArchiveHousehold(archive)) return false;
        payload<<"\nGEAR ";
        if(!ArchiveGear(archive)) return false;
        payload<<"\nWELLBEING ";
        archive(m_Stress,m_RecreationReady);
        payload<<"\nCLOTHING ";
        archive(m_Boots,m_HandTool);
        payload<<"\nRESIDENT_HEALTH ";
        for(auto& n:m_Residents) archive(n.dryTime,n.hungryTime,n.woundAge,n.diedAt,n.deathCause,n.interred,n.lostFriend,n.mournUntil);
        payload<<"\nEXPOSURE ";
        archive(m_Wetness,m_Chill);
        payload<<"\nPROPERTY ";
        for(auto& n:m_Residents) archive(n.missingItem,n.thefts,n.theftWitnessed,n.noticedLoss);
        payload<<"\nINTERRUPTED ";
        archive(m_InterruptedRecipe,m_InterruptedSeconds);
        payload<<"\nLOANS ";
        for(auto& n:m_Residents) archive(n.cropDue,n.debtOverdue);
        payload<<"\nCITY_HISTORY ";
        for(auto& local:m_Monitor.history) {
            int count=int(local.size());
            archive(count);
            for(auto& entry:local) archive(entry.time,entry.message);
        }
        payload<<"\nLIFE_LOG ";
        for(auto& n:m_Residents) archive(n.addressKnown);
        int samples=int(m_VitalLog.size());
        archive(samples);
        for(auto& sample:m_VitalLog) {
            archive(sample.hour);
            for(auto& v:sample.values) archive(v);
        }
        payload<<"\nDETAILS ";
        if(!ArchiveDetails(archive)) return false;
        payload<<"\nLOTS ";
        if(!ArchiveLots(archive)) return false;
        payload<<"\nCONTAINERS ";
        if(!ArchiveContainers(archive)) return false;
        payload<<"\nTRANSIT ";
        if(!ArchiveTransit(archive)) return false;
        return archive.good() && WriteSaveFile(path,payload.str());
    };
    const bool ok=write();
    if(automatic && ok) return true;
    SetDialogue(ok?"저장했습니다.":"[저장 실패] 저장 경로와 여유 공간을 확인하세요.");
    return ok;
}

std::unique_ptr<PrototypeWorld> PrototypeWorld::LoadGame(const std::wstring& path,Renderer* renderer,int width,int height)
{
    int format=0;
    std::string data;
    if(!ReadSaveFile(path,format,data)) return {};
    uint32_t seed=0;
    std::istringstream input(data);
    if(!(input>>seed)) return {};
    int layout=0;
    const int latestLayout=format>=21?int(WorldContent::LayoutVersion::WalkableDistricts):
        format>=20?int(WorldContent::LayoutVersion::NeighborhoodBlocks):
        format==19?int(WorldContent::LayoutVersion::StreetFronts):(std::min)(4,format-11);
    if(format>=12 && (!(input>>layout) || layout<0 || layout>latestLayout)) return {};
    bool expanded=format>=17;
    if(format>=18 && !(input>>expanded)) return {};
    auto world=std::make_unique<PrototypeWorld>(renderer,width,height,seed,static_cast<WorldContent::LayoutVersion>(layout),expanded);
    ProgressArchive archive(input);
    if(!world->ArchiveProgress(archive)) return {};
    if(format>=2) {
        archive(world->m_WaterInspected,world->m_WaterServings);
        if(!archive.good() || world->m_WaterServings<0 || world->m_WaterServings>8) return {};
    }
    if(format>=3) {
        int state=0;
        archive(state,world->m_PumpReserve);
        if(!archive.good() || state<0 || state>static_cast<int>(PumpState::Operational) ||
           world->m_PumpReserve<0 || world->m_PumpReserve>8) return {};
        world->m_PumpState=static_cast<PumpState>(state);
    }
    if(format>=4) {
        if(world->m_Guards.empty()) return {};
        int guard=0;
        archive(guard,world->m_Guards.front().timer,world->m_Guards.front().offset);
        if(!archive.good() || guard<0 || guard>static_cast<int>(GuardState::Recovering) ||
           !(world->m_Guards.front().timer>=0.f && world->m_Guards.front().timer<=5.f) ||
           !(world->m_Guards.front().offset>=0.f && world->m_Guards.front().offset<=1.f)) return {};
        world->m_Guards.front().state=static_cast<GuardState>(guard);
        world->m_Guards.front().target=guard==0?NoTarget:PlayerTarget;
    }
    if(format>=5) {
        archive(world->m_Guards.front().target);
        if(!archive.good() || world->m_Guards.front().target<NoTarget ||
           world->m_Guards.front().target>=int(world->m_Residents.size()) ||
           (world->m_Guards.front().state!=GuardState::Idle && world->m_Guards.front().state!=GuardState::Recovering &&
            world->m_Guards.front().target==NoTarget)) return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.machineRecovery);
            if(!archive.good() || !(npc.machineRecovery>=0.f && npc.machineRecovery<=8.f)) return {};
        }
    }
    if(format>=6) {
        archive(world->m_CityWorkshops[world->m_StartCity].heard);
        if(!archive.good()) return {};
    } else if(world->m_PublicKnowledge==0) {
        // Older worlds counted the researcher's starting expertise as a public discovery.
        for(auto& npc:world->m_Residents)
            if(npc.role==2 && npc.personalKnowledge==1) npc.personalKnowledge=0;
    }
    if(format>=7) {
        for(auto& npc:world->m_Residents) {
            archive(npc.carriedCrops);
            if(!archive.good() || npc.carriedCrops<0 || npc.carriedCrops>(npc.role==0?world->ResourceFor(TypeId(WorldContent::FacilityType::CropProduction)).amount:(npc.role==1?1:0))) return {};
        }
    }
    if(format>=8) {
        int stage=0;
        archive(stage);
        if(!archive.good() || stage<0 || stage>static_cast<int>(WorkshopStage::DrillCollected)) return {};
        world->m_CityWorkshops[world->m_StartCity].stage=static_cast<WorkshopStage>(stage);
        for(auto& site:world->m_Facilities)
            if(site.type==TypeId(WorldContent::FacilityType::MineralExtractionSorting)) archive(site.bedrockMined);
        if(!archive.good()) return {};
    }
    if(format>=9) {
        int count=0;
        archive(count);
        if(!archive.good() || count<0 || count>int(world->m_Buildings.size())) return {};
        int last=-1;
        for(int entry=0;entry<count;++entry) {
            int i=-1,x=0,y=0;
            archive(i,x,y);
            if(!archive.good() || i<=last || i>=int(world->m_Buildings.size())) return {};
            last=i;
            auto& parcel=world->m_Buildings[i];
            if(parcel.inspected || x!=parcel.x || y!=parcel.y) return {};
            archive(parcel.studied,parcel.stock.resourceTaken,parcel.stock.resourceReadyAt);
            if(!archive.good() || parcel.stock.resourceTaken<0 || parcel.stock.resourceTaken>world->ResourceFor(parcel.appearance).stock ||
               !(parcel.stock.resourceReadyAt>=0.f)) return {};
            parcel.inspected=true;
            if(format>=10) {
                archive(parcel.inspected,parcel.crateCount,parcel.storedCrops);
                if(!archive.good() || parcel.crateCount<0 || parcel.crateCount>INT_MAX/12 ||
                   parcel.storedCrops<0 || parcel.storedCrops>parcel.crateCount*12 ||
                   (parcel.crateCount && parcel.appearance!=TypeId(WorldContent::FacilityType::FabricationRepairWorkshop))) return {};
            }
        }
        for(int d=0;d<int(world->m_DistrictStores.size());++d) {
            if(d==world->WorkshopDistrict()) continue;
            for(auto& value:world->m_DistrictStores[d]) {
                archive(value);
                if(!archive.good() || value<0) return {};
            }
        }
    }
    if(format>=10) {
        for(auto& village:world->m_Villages) {
            int index=-1;
            archive(index);
            if(!archive.good() || index< -1 || index>=int(world->m_Facilities.size()+world->m_Buildings.size())) return {};
            if(index<0) continue;
            const auto box=world->GetWorkSite(index);
            if(!box.crateCount || world->MonitoringCityForDistrict(box.district)!=village.city) return {};
            world->RegisterCropBox(index,true);
        }
    } else {
        // Before explicit selection, the starter workshop had priority, followed by the lowest facility ID.
        const int home=world->m_LocalWorkshop;
        if(home>=0 && world->m_Facilities[home].crateCount) world->RegisterCropBox(home);
        for(int i=0;i<int(world->m_Facilities.size());++i)
            if(world->m_Facilities[i].crateCount) world->RegisterCropBox(i);
    }
    if(format>=11) {
        for(auto& npc:world->m_Residents) {
            for(auto& item:npc.belongings) { archive(item); if(item<0) return {}; }
            float mealState=0.f;
            archive(npc.meals,npc.personalCrates,npc.pantry,mealState);
            if(!archive.good() || npc.meals<0 || npc.personalCrates<0 || npc.personalCrates>INT_MAX/12 || npc.pantry<0 || npc.pantry>npc.personalCrates*12 || !std::isfinite(mealState) || mealState<0.f) return {};
            if(format>=18) {
                if(mealState>ResidentNpc::MealHunger) return {};
                npc.hunger=mealState;
            } else {
                // Old files stored the next deadline, not hunger or a daily count.
                const float interval=DayLighting::SecondsPerDay/2.f;
                const float firstDinner=6.f*DayLighting::SecondsPerHour;
                const bool scheduled=mealState>=firstDinner && std::fmod(mealState-firstDinner,interval)==0.f;
                const float lastMeal=mealState-(scheduled?interval:90.f);
                const float now=world->m_WorldSeconds;
                if(lastMeal>=0.f && lastMeal<=now && (scheduled || now>=90.f)) {
                    npc.hunger=fminf(ResidentNpc::MealHunger,now-lastMeal);
                    if(DayLighting::WorldDay(lastMeal)==DayLighting::WorldDay(now)) {
                        // A missed earlier meal cannot be recovered from this timestamp.
                        npc.mealsToday=scheduled && (lastMeal==firstDinner || DayLighting::WorldHour(lastMeal)<20.f)?1:2;
                    }
                }
            }
        }
        archive(world->m_Satiety,world->m_Fatigue,world->m_Sleeping);
        if(!archive.good() || !(world->m_Satiety>=0 && world->m_Satiety<=100 && world->m_Fatigue>=0 && world->m_Fatigue<=100) || (world->m_Sleeping && world->m_Interior.model<0)) return {};
        size_t count=0;
        archive(count);
        const size_t sites=world->m_Facilities.size()+world->m_Buildings.size();
        if(!archive.good() || count>sites) return {};
        for(size_t i=0;i<count;++i) {
            int id=-1;
            archive(id);
            if(id<0 || size_t(id)>=sites || world->m_PlayerLockers.count(id)) return {};
            auto& items=world->m_PlayerLockers[id];
            for(int slot=0;slot<ItemArt::Water;++slot) {
                archive(items[slot]);
                if(!archive.good() || items[slot]<0 || items[slot]>kMaxStoredCount) return {};
            }
        }
    }
    if(format>=16) {
        std::string marker;
        if(!(input>>marker) || marker!="REGIONS") return {};
        for(int city=0;city<int(world->m_CityWorkshops.size());++city) {
            auto& shop=world->m_CityWorkshops[city];
            int site=-1,worker=-1,stage=-1;
            archive(site,worker,stage,shop.heard);
            if(!archive.good() || site!=shop.site || stage<0 || stage>int(WorkshopStage::DrillCollected) ||
               (site<0 ? worker!=-1 : worker<0 || worker>=int(world->m_Residents.size()) ||
                world->m_Residents[worker].village!=city)) return {};
            shop.stage=static_cast<WorkshopStage>(stage);
            shop.worker=worker;
        }
        if(!archive.expect(world->m_Guards.size())) return {};
        for(auto& guard:world->m_Guards) {
            int district=-1,state=-1;
            archive(district,state,guard.timer,guard.offset,guard.target);
            if(!archive.good() || district!=guard.district || state<0 || state>int(GuardState::Recovering) ||
               !(guard.timer>=0 && guard.timer<=5) || !(guard.offset>=0 && guard.offset<=1) ||
               guard.target<NoTarget || guard.target>=int(world->m_Residents.size()) ||
               (state!=int(GuardState::Idle) && state!=int(GuardState::Recovering) && guard.target==NoTarget)) return {};
            guard.state=static_cast<GuardState>(state);
        }
    }
    if(expanded) {
        for(auto& machine:world->m_Guards) {
            archive(machine.outbound,machine.facingRight,machine.treadPhase);
            if(!(machine.treadPhase>=0.f && machine.treadPhase<1.f)) return {};
        }
        for(auto& npc:world->m_Residents) {
            archive(npc.facing,npc.gaitPhase,npc.walking,npc.stepDistance);
            if(npc.facing<0 || npc.facing>=8 || !(npc.gaitPhase>=0.f && npc.gaitPhase<1.f) || !(npc.stepDistance>=0.f)) return {};
        }
    }
    if(format>=18) {
        std::string marker;
        if(!(input>>marker) || marker!="MEALS") return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.mealsToday);
            if(!archive.good() || npc.mealsToday<0 || npc.mealsToday>2) return {};
        }
    }
    if(format>=24) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_REST") return {};
        for(auto& npc:world->m_Residents) {
            int rest=0;
            archive(npc.fatigue,rest);
            if(!archive.good() || !(npc.fatigue>=0 && npc.fatigue<=100) ||
               rest<0 || rest>int(format>=57?ResidentRest::LeavingSofa:ResidentRest::Sleeping) || (rest!=0 && npc.home<0)) return {};
            if(rest==int(ResidentRest::Sleeping) || rest==int(ResidentRest::Sitting)) {
                const auto home=world->ResidentHomeEntrance(npc);
                if(npc.interior.model!=home.model || npc.interior.index!=home.index ||
                   npc.interior.facility!=home.facility || npc.floor!=0) return {};
            }
            npc.rest=static_cast<ResidentRest>(rest);
            // Older sleepers were saved just beyond the threshold. Walk the
            // final indoor leg before starting recovery at the mattress.
            if(format<57 && npc.rest==ResidentRest::Sleeping) npc.rest=ResidentRest::Entering;
        }
    }
    if(format>=25) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_SUPPLIES") return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.hydration,npc.drinkingWater,npc.homeWater);
            if(!archive.good() || !(npc.hydration>=0 && npc.hydration<=100) ||
               npc.drinkingWater<0 || npc.drinkingWater>kResidentStorageLimit ||
               npc.homeWater<0 || npc.homeWater>kResidentStorageLimit) return {};
            for(auto& stock:npc.homeSupplies) {
                archive(stock);
                if(!archive.good() || stock<0 || stock>kResidentStorageLimit) return {};
            }
        }
    }
    if(format>=26) {
        std::string marker;
        size_t count=0;
        if(!(input>>marker>>count) || marker!="NEIGHBORHOOD_WATER" ||
            count!=world->m_NeighborhoodWater.size()) return {};
        for(auto& outlet:world->m_NeighborhoodWater) {
            auto& stock=outlet.stock;
            archive(stock.resourceTaken,stock.resourceReadyAt);
            if(!archive.good() || stock.resourceTaken<0 ||
                stock.resourceTaken>world->WaterOutletRule(outlet).stock ||
                !(stock.resourceReadyAt>=0.f) ||
                (stock.resourceTaken>0 && stock.resourceReadyAt==0.f)) return {};
        }
    }
    if(format==22 || format==23 || format>=27) {
        std::string marker;
        if(!(input>>marker) || marker!="BACKPACK") return {};
        bool worn=true;
        archive(worn);
        if(!worn && format>=23) {
            auto& ground=world->m_BackpackGround;
            auto& interior=ground.interior;
            auto& facing=world->m_BackpackFacing;
            archive(ground.x,ground.y,ground.elevation,ground.floor,ground.usesBuildingSurface,
                interior.model,interior.x,interior.y,interior.facingX,interior.facingY,interior.index,
                interior.facility,facing);
            if(!archive.good() || !(std::abs(ground.x)<=kWorldExtent && std::abs(ground.y)<=kWorldExtent &&
                ground.elevation>=0.f && ground.elevation<=64.f) || ground.floor<0 || ground.floor>16 ||
                facing<0 || facing>=8 || interior.model< -1 || interior.model>=ModularBuildings::ModelCount) return {};
            if(interior.model>=0) {
                const auto count=interior.facility?world->m_Facilities.size():world->m_Buildings.size();
                if(!ground.usesBuildingSurface || interior.index<0 || size_t(interior.index)>=count) return {};
            } else if(ground.floor!=0 || interior.index!=-1) return {};
            world->m_BackpackState=BackpackState::Grounded;
            world->m_BackpackAction=1.f;
        } else if(!worn && format==22 && world->FindBackpackPlacement()) {
            world->m_BackpackState=BackpackState::Grounded;
            world->m_BackpackAction=1.f;
        }
    }
    if(format>=28) {
        std::string marker;
        if(!(input>>marker) || marker!="LOOT_INVENTORY" || !world->ArchiveInventoryRange(archive,ItemArt::Water,ItemArt::Chip)) return {};
    }
    if(format>=29) {
        std::string marker;
        if(!(input>>marker) || marker!="PLAYER_SURVIVAL") return {};
        archive(world->m_Bleeding,world->m_WoundRestRemaining);
        if(!archive.good() || !(world->m_WoundRestRemaining>=0.f &&
            world->m_WoundRestRemaining<=kWoundRestSeconds) ||
            (world->m_Bleeding && (world->m_WoundRestRemaining==0.f || world->m_Sleeping))) return {};
    }
    if(format>=30) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_THREATS") return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.threatWait,npc.retreatGuard);
            if(!archive.good() || !(npc.threatWait>=0.f && npc.threatWait<=kGuardWarningSeconds) ||
               npc.retreatGuard<-1 || npc.retreatGuard>=int(world->m_Guards.size())) return {};
        }
    }
    if(format>=31) {
        std::string marker;
        if(!(input>>marker) || marker!="FARMING" || !world->ArchiveFarming(archive)) return {};
    }
    if(format>=32) {
        std::string marker;
        if(!(input>>marker) || marker!="POWER_SYSTEMS" || !world->ArchivePowerSystems(archive)) return {};
    }
    if(format>=33) {
        std::string marker;
        if(!(input>>marker) || marker!="SUCCESSION" || !world->ArchiveSuccession(archive)) return {};
    } else {
        world->m_HasDrill=std::any_of(world->m_CityWorkshops.begin(),world->m_CityWorkshops.end(),[](const auto& shop) {
            return shop.stage==WorkshopStage::DrillCollected;
        });
    }
    if(format>=34) {
        std::string marker;
        if(!(input>>marker) || marker!="HOME_VISITS" || !world->ArchiveHomeVisits(archive)) return {};
    }
    auto& visitor=world->m_HomeVisitor;
    if(format>=35) {
        std::string marker;
        if(!(input>>marker) || marker!="BARTER_OFFER") return {};
        archive(visitor.wantedItem);
        if(!archive.good() || (visitor.resident>=0?!IsBarterItem(visitor.wantedItem):visitor.wantedItem!=-1)) return {};
    } else if(visitor.resident>=0) {
        visitor.wantedItem=ItemArt::Crop;
    }
    if(format>=36) {
        std::string marker;
        if(!(input>>marker) || marker!="ORE_ORDERS" || !world->ArchiveOreOrders(archive)) return {};
    }
    if(format>=37) {
        std::string marker;
        if(!(input>>marker) || marker!="HOME_LAYOUT" || !world->ArchiveHomeLayout(archive)) return {};
    }
    if(format>=38) {
        std::string marker;
        size_t count;
        const auto limit=17*(world->m_Buildings.size()+world->m_Facilities.size());
        if(!(input>>marker>>count) || marker!="ROOM_SUPPLIES" || count>limit) return {};
        for(size_t i=0;i<count;++i) {
            int key;
            unsigned mask;
            if(!(input>>key>>mask) || key<0 || size_t(key)>=limit || !mask || mask>=4096 ||
                !world->m_TakenSupplies.emplace(key,mask).second) return {};
        }
    }
    if(format>=39) {
        std::string marker;
        if(!(input>>marker) || marker!="SOCIAL" || !world->ArchiveSocial(archive)) return {};
    } else {
        // Keep the old liking score without inventing actions that never occurred.
        for(auto& npc:world->m_Residents) {
            npc.relationship=(std::max)(-100,(std::min)(100,npc.relationship));
            npc.social.trust=npc.relationship/2;
            npc.social.agedAt=world->m_WorldSeconds;
        }
    }
    if(format>=40) {
        std::string marker;
        if(!(input>>marker) || marker!="REST") return {};
        archive(world->m_WakeAt,world->m_SleepStart,world->m_SleepStartFatigue,world->m_SleepOnSofa);
        if(!archive.good() || !(world->m_WakeAt>=0.f && world->m_WakeAt<=world->m_WorldSeconds+DayLighting::SecondsPerDay+1.f) ||
            !(world->m_SleepStart>=0.f && world->m_SleepStart<=world->m_WorldSeconds) ||
            !(world->m_SleepStartFatigue>=0.f && world->m_SleepStartFatigue<=100.f)) return {};
    } else {
        world->m_SleepStart=world->m_WorldSeconds;
        world->m_SleepStartFatigue=world->m_Fatigue;
    }
    if(format>=41) {
        std::string marker;
        if(!(input>>marker) || marker!="MACHINES") return {};
        archive(world->m_InjurySite,world->m_Wrapped);
        if(!archive.expect(world->m_Guards.size()) || world->m_InjurySite<0 || world->m_InjurySite>3 ||
           (world->m_Wrapped && world->m_Bleeding)) return {};
        for(auto& g:world->m_Guards) {
            archive(g.health,g.salvaged,g.collapseRemaining,g.impactRemaining);
            if(!archive.good() || !(g.health>=0.f && g.health<=100.f) ||
               !(g.collapseRemaining>=0.f && g.collapseRemaining<=1.25f) ||
               !(g.impactRemaining>=0.f && g.impactRemaining<=.22f)) return {};
            g.disabled=g.health==0.f;
            if(g.disabled?(g.state!=GuardState::Idle || g.target!=NoTarget):
                (g.salvaged || g.collapseRemaining>0.f)) return {};
        }
    }
    if(format>=42) {
        std::string marker;
        if(!(input>>marker) || marker!="JOBS" || !world->ArchiveJobs(archive)) return {};
    }
    if(format>=43) {
        std::string marker;
        if(!(input>>marker) || marker!="HOUSEHOLD" || !world->ArchiveHousehold(archive)) return {};
    }
    if(format<44 && !world->m_Resources[ItemArt::Flashlight]) world->m_FlashlightCharge=0.f;
    if(format>=44) {
        std::string marker;
        if(!(input>>marker) || marker!="GEAR" || !world->ArchiveGear(archive)) return {};
    }
    if(format>=45) {
        std::string marker;
        if(!(input>>marker) || marker!="WELLBEING") return {};
        archive(world->m_Stress,world->m_RecreationReady);
        if(!archive.good()) return {};
    }
    if(format>=46) {
        std::string marker;
        if(!(input>>marker) || marker!="CLOTHING") return {};
        archive(world->m_Boots,world->m_HandTool);
        if(!archive.good()) return {};
    } else if(world->m_Outfit==ItemArt::Boots) {
        world->m_Boots=true;world->m_Outfit=-1;
    }
    if(format>=47) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_HEALTH") return {};
        for(auto& n:world->m_Residents) {
            archive(n.dryTime,n.hungryTime,n.woundAge,n.diedAt,n.deathCause,n.interred,n.lostFriend,n.mournUntil);
            if(!archive.good() || !std::isfinite(n.dryTime+n.hungryTime+n.woundAge+n.diedAt) ||
               (n.interred && n.health>0) || n.lostFriend< -1 || n.lostFriend>=int(world->m_Residents.size()) ||
               !std::isfinite(n.mournUntil) || n.mournUntil<0 ||
               n.dryTime<0 || n.hungryTime<0 || n.woundAge<0 || n.deathCause<0 || n.deathCause>Infection ||
               (n.deathCause==0?n.diedAt!=-1.f:n.diedAt<0 || n.diedAt>world->m_WorldSeconds || n.health>0)) return {};
        }
    }
    if(format>=48) {
        std::string marker;
        if(!(input>>marker) || marker!="EXPOSURE") return {};
        archive(world->m_Wetness,world->m_Chill);
    }
    if(format>=49) {
        std::string marker;
        if(!(input>>marker) || marker!="PROPERTY") return {};
        for(auto& n:world->m_Residents) {
            archive(n.missingItem,n.thefts,n.theftWitnessed,n.noticedLoss);
            const int item=n.missingItem;
            if(!archive.good() || n.thefts<0 || n.thefts>100 || (item==-1 && (n.theftWitnessed || n.noticedLoss)) ||
               (item!=-1 && item!=ItemArt::Water && item!=ItemArt::Crop && item!=ItemArt::Wood &&
                item!=ItemArt::MedicalSupplies && item!=ItemArt::MachinePart && item!=ItemArt::Scrap)) return {};
        }
    }
    if(format>=50) {
        std::string marker;
        if(!(input>>marker) || marker!="INTERRUPTED") return {};
        archive(world->m_InterruptedRecipe,world->m_InterruptedSeconds);
        if(world->m_InterruptedRecipe< -1 || world->m_InterruptedRecipe>=HouseholdRecipeCount() ||
           !(world->m_InterruptedSeconds>=0.f && world->m_InterruptedSeconds<=5.f) ||
           (world->m_InterruptedRecipe<0)!=(world->m_InterruptedSeconds==0.f) ||
           (world->m_InterruptedRecipe>=0 && world->m_Recipe>=0)) return {};
    }
    if(format>=51) {
        std::string marker;
        if(!(input>>marker) || marker!="LOANS") return {};
        for(auto& n:world->m_Residents) {
            archive(n.cropDue,n.debtOverdue);
            if(!archive.good() || (n.cropDue!=-1.f && !(n.cropDue>=0.f &&
                n.cropDue<=world->m_WorldSeconds+2.f*DayLighting::SecondsPerDay)) ||
               (n.debtOverdue && (n.cropDue<0.f || n.cropDue>world->m_WorldSeconds || !n.social.cropDebt))) return {};
        }
    }
    if(format>=52) {
        std::string marker;
        if(!(input>>marker) || marker!="CITY_HISTORY") return {};
        for(auto& local:world->m_Monitor.history) {
            int count=0;
            archive(count);
            if(!archive.good() || count<0 || count>Monitor::HistoryLimit) return {};
            local.resize(count);
            for(auto& entry:local) {
                archive(entry.time,entry.message);
                if(!archive.good() || !(entry.time>=0.f && entry.time<=world->m_WorldSeconds) ||
                   entry.message.empty() || entry.message.size()>2048 ||
                   !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,entry.message.data(),int(entry.message.size()),nullptr,0))
                    return {};
            }
        }
    }
    if(format>=53) {
        std::string marker;
        if(!(input>>marker) || marker!="LIFE_LOG") return {};
        for(auto& n:world->m_Residents) archive(n.addressKnown);
        int samples=0,previous=-1;
        archive(samples);
        if(!archive.good() || samples<0 || samples>24) return {};
        world->m_VitalLog.resize(samples);
        for(auto& sample:world->m_VitalLog) {
            archive(sample.hour);
            if(!archive.good() || sample.hour<=previous || sample.hour>world->HourStamp()) return {};
            previous=sample.hour;
            for(auto& v:sample.values) {
                archive(v);
                if(!archive.good() || v<0 || v>100) return {};
            }
        }
    } else {
        for(auto& n:world->m_Residents) n.addressKnown=n.social.lastTalk>=0.f;
    }
    if(format>=54) {
        std::string marker;
        if(!(input>>marker) || marker!="DETAILS" || !world->ArchiveDetails(archive)) return {};
    } else world->m_LastAging=world->m_WorldSeconds;
    if(format>=55) {
        std::string marker;
        if(!(input>>marker) || marker!="LOTS" || !world->ArchiveLots(archive)) return {};
    } else {
        // Capture legacy quantities before a new pickup can join the stack.
        const auto migrate=[](Condition& age,const PlayerInventory& items) {
            for(int i=0;i<ItemArt::Count;++i) if(items[i]) age.Sync(i,items[i]);
        };
        migrate(world->m_Age,world->m_Resources);
        for(auto& l:world->m_PlayerLockers) migrate(world->m_StoredAge[l.first],l.second);
        for(auto& r:world->m_Remains) {
            migrate(r.age,r.items);
            for(auto& l:r.lockers) migrate(r.storedAge[l.first],l.second);
        }
        const int base=int(world->m_Facilities.size());
        for(int i=0;i<base+int(world->m_Buildings.size());++i) {
            const int n=i<base?world->m_Facilities[i].storedCrops:world->m_Buildings[i-base].storedCrops;
            if(n) world->m_CrateAge[i].Sync(ItemArt::Crop,n);
        }
    }
    if(format>=56) {
        std::string marker;
        if(!(input>>marker) || marker!="CONTAINERS" || !world->ArchiveContainers(archive)) return {};
    }
    if(format>=58) {
        std::string marker;
        if(!(input>>marker) || marker!="TRANSIT" || !world->ArchiveTransit(archive)) return {};
        // Early v58 saves predate lane-aware parking. Occupied cars keep their
        // interpolated position and revalidate the route at the next cell.
        for(int i=0;i<int(world->m_Cars.size());++i) world->AlignParkedCar(i);
        // Older trips can occupy the strip now reserved for pedestrians.
        // Repair only affected routes, after all other cars have been read.
        for(int i=0;i<int(world->m_Cars.size());++i) {
            auto& c=world->m_Cars[i];
            if(c.passenger==EmptyCar) continue;
            if(world->MotorRoad(c.tile) && std::all_of(c.route.begin(),c.route.end(),
                [&](WalkTile p){return world->MotorRoad(p);})) {
                // A save from before protected crossings may already be part
                // way into a forbidden shift. Resume in the original lane
                // and let the normal step validator replan before moving.
                if(c.progress<=0 || c.route.empty() || world->TrafficStep(c.tile,c.route.back())) continue;
                c.progress=0;
                c.direction=world->LaneHeading(c.tile);
            } else {
                WalkTile start,stop;
                if(!world->ParkingNear(c.tile,i,start)) return {};
                c.tile=start;c.progress=0;c.direction=world->LaneHeading(start);
                if(!c.stopping && world->ParkingNear(c.destination,i,stop))
                    c.route=world->DriveRoute(i,stop,int(c.fuel/4.f));
                else c.route.clear();
                if(c.route.empty()) {world->ReleaseCar(i,false);continue;}
            }
            if(c.passenger==PlayerPassenger) {
                world->m_PlayerX=c.X();world->m_PlayerY=c.Y();
            } else {
                auto& n=world->m_Residents[c.passenger];
                n.worldX=n.goalX=c.X();n.worldY=n.goalY=c.Y();
            }
        }
    }
    if(!world->ValidPersonalState()) return {};
    if(world->IsIncapacitated()) world->m_Sleeping=false;
    if(!world->m_Sleeping) world->m_WakeAt=0.f;
    if(!archive.good() || !(input>>std::ws).eof()) return {};
    if(!expanded) {
        world->ExpandDistrictPopulation();
        world->InitializeResidentFood(world->m_OriginalResidents);
    }
    if(format<34) world->AssignStarterHome();
    if(!expanded) world->ClearHomePatrols();
    if(!expanded || format<34) {world->PlaceWaterStation();world->PlaceOutletFixtures();}
    world->m_CameraX=world->m_PlayerX;
    world->m_CameraY=world->m_PlayerY;
    world->m_PlayerYaw=PlayerMotion::FacingAngle(world->m_PlayerFacing);
    world->RebuildSceneGraph();
    for(size_t i=0;i<world->m_Loot.size();++i) {
        auto* actor=world->m_SceneGraph.FindActor(world->m_LootActors[i]);
        if(!actor) return {};
        actor->SetEnabled(!world->m_Loot[i].collected);
    }
    if(world->m_WorldEnded) world->SetDialogue("[생존 종료] 살아 있는 주민이 없습니다. F9 불러오기 · N 새 게임");
    else world->DismissDialogue();
    return world;
}

void PrototypeWorld::ReportLoadFailure()
{
    SetDialogue("[이어하기] 저장 파일이 없거나 읽을 수 없습니다. 현재 월드에서 계속합니다.");
}
