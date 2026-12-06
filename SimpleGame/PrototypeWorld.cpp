#include "stdafx.h"
#include <numeric>
#include "PrototypeWorld.h"
#include "ScreenScale.h"
#include "BuildingDoors.h"
#include "BuildingInterior.h"
#include "BuildingMapMetadata.h"
#include "BuildingModel.h"
#include "Renderer.h"
#include "ItemArt.h"

#include <Windows.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <random>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <future>
#include <limits>
#include <mutex>
#include <sstream>
#include <iomanip>
#include <system_error>
#include <thread>
#include "FacilityCatalog.h"
#include "FacilityBalance.h"
#include "UrbanPlanning.h"
#include "GroundMaterials.h"
#include "BlockAlleys.h"
#include "BridgeRoad.h"

namespace {
using WorldContent::FacilityType;
using WorldContent::TypeId;
constexpr float kCoastalYardMargin=9.f;
constexpr float kRiverYardMargin=8.5f;
constexpr float kBackgroundBoundaryMargin=.125f;
constexpr float kDoorReach=2.f;
constexpr float kDoorApproachDepth=6.f;
constexpr float kDoorMotionSeconds=.55f;

unsigned DoorKey(bool facility,int index) {
    return unsigned(index)*2u+unsigned(facility);
}

std::string MonitorQuote(const std::string& text) {
    static const char hex[]="0123456789abcdef";
    std::string out;
    out.reserve(text.size()+2);
    out.push_back('"');
    for(unsigned char c:text) {
        if(c=='"' || c=='\\') out.push_back('\\');
        else if(c<32) {
            out+="\\u00";
            out.push_back(hex[c>>4]);
            out.push_back(hex[c&15]);
            continue;
        }
        out.push_back(char(c));
    }
    out.push_back('"');
    return out;
}
std::string InteriorId(uint32_t seed,const char* kind,int x,int y) {
    return "interior-"+std::to_string(seed)+"-"+kind+"-"+std::to_string(x)+"-"+std::to_string(y);
}
std::string MonitoringBuildingCatalog(WorldContent::LayoutVersion layout) {
    std::ostringstream out;
    out << '[';
    const char* separator="";
    for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) {
        if(!WorldContent::SiteAvailable(type,layout)) continue;
        const int model=ModularBuildings::ForFacility(type);
        out << separator << "{\"typeId\":" << type << ",\"name\":" << MonitorQuote(WorldContent::kSites[type].name)
            << ",\"category\":" << MonitorQuote(WorldContent::FacilityCategoryAt(type))
            << ",\"modelSlug\":" << MonitorQuote(ModularBuildings::DefinitionAt(model).slug) << '}';
        separator=",";
    }
    out << ']';
    return out.str();
}

}

void PrototypeWorld::RecordMonitorEvent(int city,const std::string& type,const std::string& message,int district) {
    // Keep a bounded recent history for each city, including quiet cities.
    int count=0;
    for(const auto& e:m_MonitorEvents) if(e.city==city) ++count;
    if(count>=100) {
        auto it=std::find_if(m_MonitorEvents.begin(),m_MonitorEvents.end(),[city](const MonitorEvent& e){return e.city==city;});
        m_MonitorEvents.erase(it);
    }
    if(district<0) district=MonitoringDistrictAt(m_PlayerX,m_PlayerY,city);
    m_MonitorEvents.push_back({++m_MonitorEventId,city,m_WorldSeconds,type,message,district});
}

struct PrototypeWorld::MonitoringMap {
    struct FeatureState {
        int amount,flags;
        WorldContent::DevelopmentStage stage;
        bool operator==(const FeatureState& other) const {
            return amount==other.amount && flags==other.flags && stage==other.stage;
        }
    };
    std::string revision;
    std::vector<Facility> facilities;
    std::vector<BuildingParcel> buildings;
    std::vector<FeatureState> initial;
    std::string catalog;
    std::vector<Terrain> terrain;
    std::vector<unsigned char> roads;
    std::once_flag metadataReady;
    std::string terrainJson;
    std::vector<std::string> featureMetadata;
    std::array<std::string,10> cityFields;
    std::array<std::string,29> districtFields;
};

struct PrototypeWorld::MonitoringSnapshot {
    std::shared_ptr<MonitoringMap> map;
    std::array<City,10> m_Cities;
    std::vector<Village> m_Villages;
    struct Resident {
        int village,role,relationship,meals,materials,crops,home,personalKnowledge,workDone,workDestination,floor;
        float worldX,worldY,machineRecovery;
        bool walking,hasRoute;
        InteriorTarget interior;
        std::vector<std::string> knownNews;
    };
    std::vector<Resident> m_Residents;
    std::vector<MonitorEvent> m_MonitorEvents;
    std::vector<MonitoringMap::FeatureState> features;
    uint32_t m_WorldSeed;
    WorldContent::LayoutVersion m_Layout;
    int extentX,extentY;
    float m_WorldSeconds, m_PlayerX, m_PlayerY;
    std::vector<DistrictGuard> guards;
    std::array<int,29> machines;
    InteriorTarget m_Interior;
    int m_PlayerFloor;
    float m_PlayerElevation;
    long long timestamp;

    std::string ToJson(bool split=false) const;
    void WriteFeatures(std::ostream& out,const std::vector<MonitoringMap::FeatureState>& values,bool changes) const;
    std::string StaticJson() const;
    void PrepareMetadata() const;
};

PrototypeWorld::MonitoringSnapshot PrototypeWorld::CaptureMonitoringSnapshot() const {
    std::vector<MonitoringMap::FeatureState> features;
    features.reserve(m_Facilities.size()+m_Buildings.size());
    for(const auto& f:m_Facilities) {
        const int flags=int(f.exteriorObserved||f.signRead||f.inspected) | (int(f.inspected)<<1) | (int(f.studied)<<2);
        features.push_back({f.stock.resourceTaken,flags,f.developmentStage});
    }
    for(const auto& b:m_Buildings) features.push_back({b.damage,0,b.developmentStage});
    if(!m_MonitorMap) {
        auto map=std::make_shared<MonitoringMap>();
        FILETIME created,exited,kernel,user;
        GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user);
        static std::atomic<unsigned long long> generation{0};
        map->revision=std::to_string(GetCurrentProcessId())+"-"+std::to_string(created.dwHighDateTime)+"-"+
            std::to_string(created.dwLowDateTime)+"-"+std::to_string(++generation);
        map->facilities=m_Facilities;
        map->buildings=m_Buildings;
        map->initial=features;
        map->catalog=MonitoringBuildingCatalog(m_Layout);
        map->terrain=m_Terrain;
        map->roads=m_RoadClasses;
        m_MonitorMap=std::move(map);
    }
    const auto timestamp=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::array<int,29> machines{};
    for(const auto& guard:m_Guards)
        if(guard.district>=0 && size_t(guard.district)<machines.size()) ++machines[guard.district];
    std::vector<MonitoringSnapshot::Resident> residents;
    residents.reserve(m_Residents.size());
    for(const auto& n:m_Residents) {
        residents.push_back({n.village,n.role,n.relationship,n.meals,n.belongings[0],n.belongings[5]+n.pantry,
            n.home,n.personalKnowledge,n.workDone,n.workDestination,n.floor,n.worldX,n.worldY,n.machineRecovery,
            n.walking,!n.workRoute.empty(),n.interior,n.knownNews});
    }
    return {m_MonitorMap,m_Cities,m_Villages,std::move(residents),m_MonitorEvents,std::move(features),
        m_WorldSeed,m_Layout,PlayableExtentX(),PlayableExtentY(),
        m_WorldSeconds,m_PlayerX,m_PlayerY,m_Guards,
        machines,m_Interior,
        m_PlayerFloor,m_PlayerElevation,timestamp};
}

std::string PrototypeWorld::GetMonitoringJson() const {
    return CaptureMonitoringSnapshot().ToJson();
}

std::string PrototypeWorld::MonitoringSnapshot::ToJson(bool split) const {
    std::call_once(map->metadataReady,[this] { PrepareMetadata(); });
    std::ostringstream out; out.imbue(std::locale::classic());
    out << "{\"schemaVersion\":2,\"type\":\"snapshot\",\"source\":\"game\",\"timestamp\":" << timestamp
        << ",\"coordinateUnit\":\"tile\",\"metersPerTile\":" << WorldContent::kTileMetres
        << ",\"referencePlayerHeightMeters\":" << WorldContent::kPlayerHeightMetres
        << ",\"worldSeed\":" << m_WorldSeed << ",\"worldSeconds\":" << m_WorldSeconds
        << ",\"counts\":{\"npcs\":" << m_Residents.size() << ",\"monsters\":" << guards.size() << "},\"player\":{\"position\":{\"x\":" << m_PlayerX << ",\"y\":" << m_PlayerY << "},\"districtId\":";
    const int playerDistrict=MonitoringDistrictAt(m_Cities,m_Layout,m_PlayerX,m_PlayerY);
    const int playerCity=MonitoringCityForDistrict(m_Cities,playerDistrict);
    out << (playerDistrict<0?"null":MonitorQuote("district-"+std::to_string(playerDistrict))) << ",\"cityId\":"
        << (playerCity<0?"null":MonitorQuote("city-"+std::to_string(playerCity))) << ",\"interiorId\":"
        << (m_Interior.model<0?"null":MonitorQuote(InteriorId(m_WorldSeed,
            m_Interior.facility?"facility":"building",m_Interior.x,m_Interior.y)))
        << ",\"floor\":" << (m_Interior.model<0?"null":std::to_string(m_PlayerFloor+1))
        << ",\"elevationMeters\":" << m_PlayerElevation << "},\"cities\":[";
    struct CityTotals {int count=0,trust=0,food=0,materials=0;};
    std::array<CityTotals,10> cityTotals{};
    for(const auto& n:m_Residents) if(n.village>=0 && size_t(n.village)<cityTotals.size()) {
        auto& city=cityTotals[n.village];++city.count;city.trust+=n.relationship;city.food+=n.meals;city.materials+=n.materials;
    }
    for(size_t i=0;i<m_Villages.size();++i) {
        if(i) out << ',';
        const auto& v=m_Villages[i];const auto& city=cityTotals[i];
        const int count=city.count,trust=city.trust,food=city.food,materials=city.materials;
        const float average=count?float(trust)/count:0.f;
        out << "{\"id\":" << MonitorQuote("city-"+std::to_string(i));
        if(!split) out << map->cityFields[i];
        out << ",\"mood\":" << MonitorQuote(average>=18?"우호":average< -12?"경계":"중립")
            << ",\"developmentStage\":" << MonitorQuote(v.improvements>=10?"성장":v.improvements>0?"복구 진행":"정착")
            << ",\"averageRelationship\":" << average << ",\"food\":" << food << ",\"materials\":" << materials
            << ",\"improvements\":" << v.improvements << ",\"npcCount\":" << count
            << ",\"monsterCount\":" << std::accumulate(machines.begin()+m_Cities[i].firstDistrict,machines.begin()+m_Cities[i].firstDistrict+m_Cities[i].districtCount,0)
            << '}';
    }
    out << "],\"districts\":[";
    bool firstDistrict=true;
    static const char* stages[]={"\"폐허\"","\"안정화\"","\"복구\"","\"고도화\""};
    struct Totals { int people=0,trust=0,hostile=0,buildings=0,facilities=0,stages[4]={}; };
    std::array<Totals,29> totals{};
    for(const auto& n:m_Residents) {
        const int d=MonitoringDistrictAt(m_Cities,m_Layout,n.worldX,n.worldY,n.village);
        if(d<0 || size_t(d)>=totals.size() || MonitoringCityForDistrict(m_Cities,d)!=n.village) continue;
        auto& t=totals[d];++t.people;t.trust+=n.relationship;t.hostile+=n.relationship< -45;
    }
    for(size_t i=0;i<features.size();++i) {
        const bool facility=i<map->facilities.size();
        const int d=facility?map->facilities[i].district:map->buildings[i-map->facilities.size()].district;
        if(d<0 || size_t(d)>=totals.size()) continue;
        auto& t=totals[d];++(facility?t.facilities:t.buildings);++t.stages[int(features[i].stage)];
    }
    for(size_t city=0;city<m_Cities.size();++city) {
        const auto& c=m_Cities[city];
        for(int d=c.firstDistrict;d<c.firstDistrict+c.districtCount;++d) {
            if(!firstDistrict) out << ',';firstDistrict=false;
            const auto& t=totals[d];
            const int people=t.people,trust=t.trust,hostile=t.hostile,buildings=t.buildings,facilities=t.facilities;
            const auto& stageCounts=t.stages;
            int dominant=0;for(int j=1;j<4;++j) if(stageCounts[j]>stageCounts[dominant]) dominant=j;
            const float average=people?float(trust)/people:0.f;
            out << "{\"id\":" << MonitorQuote("district-"+std::to_string(d));
            if(!split) out << map->districtFields[d];
            out << ",\"npcCount\":" << people
                << ",\"monsterCount\":" << machines[d] << ",\"buildingCount\":" << buildings << ",\"facilityCount\":" << facilities
                << ",\"mood\":" << MonitorQuote(!people?"주민 없음":average>=18?"우호":average< -12?"경계":"중립")
                << ",\"developmentStage\":" << stages[dominant] << ",\"hostileNpcCount\":" << hostile << '}';
        }
    }
    out << "],\"npcs\":[";
    static const char* names[]={"서린","도윤","하진","민서","유라","태오","지안","시온","나래","윤호","소담","해준"};
    static const char* roles[]={"보급 담당","식량 담당","기술 연구자"};
    for(size_t i=0;i<m_Residents.size();++i) {
        if(i) out << ','; const auto& n=m_Residents[i];
        const int facilityCount=int(map->facilities.size());
        std::string destinationId;
        if(n.walking && n.hasRoute && n.workDestination>=0) {
            const bool facility=n.workDestination<facilityCount;
            destinationId=(facility?"facility-":"building-")+std::to_string(facility?n.workDestination:n.workDestination-facilityCount);
        }
        out << "{\"id\":" << MonitorQuote("npc-"+std::to_string(i)) << ",\"name\":" << MonitorQuote(names[i%12])
            << ",\"cityId\":" << MonitorQuote("city-"+std::to_string(n.village))
            << ",\"districtId\":" << MonitorQuote("district-"+std::to_string(MonitoringDistrictAt(m_Cities,m_Layout,n.worldX,n.worldY,n.village))) << ",\"role\":" << MonitorQuote(roles[n.role])
            << ",\"state\":" << MonitorQuote(n.machineRecovery>0.f?"피격 후 휴식":n.walking?"이동 중":"작업 대기")
            << ",\"buildingId\":" << (n.interior.model<0?"null":MonitorQuote((n.interior.facility?"facility-":"building-")+std::to_string(n.interior.index)))
            << ",\"floor\":" << (n.interior.model<0?"null":std::to_string(n.floor+1))
            << ",\"destinationId\":" << (destinationId.empty()?"null":MonitorQuote(destinationId))
            << ",\"personalMeals\":" << n.meals << ",\"personalCrops\":" << n.crops
            << ",\"homeSite\":" << n.home << ",\"relationship\":" << n.relationship << ",\"knowledge\":" << n.personalKnowledge << ",\"workDone\":" << n.workDone
            << ",\"position\":{\"x\":" << n.worldX << ",\"y\":" << n.worldY << "},\"hostileTo\":[";
        if(n.relationship< -45) out << "\"player\"";
        out << "],\"knownNews\":[";
        for(size_t j=0;j<n.knownNews.size();++j) {if(j) out << ',';out << MonitorQuote(n.knownNews[j]);}
        out << "]}";
    }
    out << "],\"enemies\":[";
    static const char* states[]={"대기","경고","추적","공격 예고","회복"};
    for(size_t i=0;i<guards.size();++i) {
        const auto& g=guards[i];
        const auto point=g.Position();
        const bool targeting=g.state==GuardState::Warning || g.state==GuardState::Pursuit || g.state==GuardState::Windup;
        std::string targetId;
        if(targeting && g.target==PlayerTarget) targetId="player";
        else if(targeting && g.target>=0 && size_t(g.target)<m_Residents.size()) targetId="npc-"+std::to_string(g.target);
        if(i) out << ',';
        out << "{\"id\":" << MonitorQuote("machine-"+std::to_string(i))
            << ",\"role\":" << MonitorQuote(g.patrol?"순찰 경비":"시설 경비")
            << ",\"state\":" << MonitorQuote(g.patrol && g.state==GuardState::Idle?"순찰":states[int(g.state)])
            << ",\"targetId\":" << (targetId.empty()?"null":MonitorQuote(targetId))
            << ",\"districtId\":" << MonitorQuote("district-"+std::to_string(g.district))
            << ",\"cityId\":" << MonitorQuote("city-"+std::to_string(MonitoringCityForDistrict(m_Cities,g.district)))
            << ",\"position\":{\"x\":" << point[0] << ",\"y\":" << point[1] << "}}";
    }
    out << "],\"events\":[";
    for(size_t i=0;i<m_MonitorEvents.size();++i) {
        if(i) out << ','; const auto& e=m_MonitorEvents[i];
        out << "{\"id\":" << MonitorQuote("event-"+std::to_string(e.id)) << ",\"cityId\":" << MonitorQuote("city-"+std::to_string(e.city))
            << ",\"districtId\":" << MonitorQuote("district-"+std::to_string(e.district))
            << ",\"time\":" << e.time << ",\"type\":" << MonitorQuote(e.type) << ",\"message\":" << MonitorQuote(e.message) << '}';
    }
    out << "],\"developerMode\":true";
    if(split) {
        out << ",\"storageVersion\":1,\"worldRevision\":" << MonitorQuote(map->revision) << ",\"featureChanges\":{";
        WriteFeatures(out,features,true);
        out << "}}";
    } else {
        out << ",\"buildingCatalog\":" << map->catalog << ",\"features\":[";
        WriteFeatures(out,features,false);
        out << "],\"worldMap\":" << map->terrainJson << '}';
    }
    return out.str();
}

void PrototypeWorld::MonitoringSnapshot::WriteFeatures(std::ostream& out,
    const std::vector<MonitoringMap::FeatureState>& values,bool changes) const {
    static const char* stages[]={"폐허","안정화","복구","고도화"};
    bool first=true;
    for(size_t i=0;i<values.size();++i) {
        const auto& value=values[i];
        if(changes && value==map->initial[i]) continue;
        if(!first) out << ',';
        first=false;
        if(changes) out << '"' << i << "\":{";
        else out << map->featureMetadata[i] << ',';
        if(i<map->facilities.size()) {
            out << "\"discovered\":" << ((value.flags&1)?"true":"false")
                << ",\"inspected\":" << ((value.flags&2)?"true":"false")
                << ",\"studied\":" << ((value.flags&4)?"true":"false")
                << ",\"resourceTaken\":" << value.amount;
        } else out << "\"damage\":" << value.amount;
        out << ",\"developmentStage\":\"" << stages[int(value.stage)] << "\"}";
    }
}

std::string PrototypeWorld::MonitoringSnapshot::StaticJson() const {
    std::call_once(map->metadataReady,[this]{PrepareMetadata();});
    std::ostringstream out;out.imbue(std::locale::classic());
    out << "{\"storageVersion\":1,\"worldRevision\":" << MonitorQuote(map->revision)
        << ",\"worldSeed\":" << m_WorldSeed << ",\"buildingCatalog\":" << map->catalog;
    auto writeAreas=[&](const char* key,const char* prefix,const auto& fields) {
        out << ",\"" << key << "\":{";
        bool first=true;
        for(size_t i=0;i<fields.size();++i) if(!fields[i].empty()) {
            if(!first) out << ',';
            first=false;
            out << '"' << prefix << i << "\":{" << fields[i].substr(1) << '}';
        }
        out << '}';
    };
    writeAreas("cities","city-",map->cityFields);
    writeAreas("districts","district-",map->districtFields);
    out << ",\"features\":[";
    WriteFeatures(out,map->initial,false);
    out << "],\"worldMap\":" << map->terrainJson << '}';
    return out.str();
}

void PrototypeWorld::MonitoringSnapshot::PrepareMetadata() const {
    static const auto buildingMetadata=BuildingMapMetadata::ReadMapRecords();
    for(size_t i=0;i<m_Cities.size();++i) {
        const auto& c=m_Cities[i];
        const auto cityBounds=WorldContent::CityBounds(int(i),m_Layout);
        std::ostringstream fields;
        fields << ",\"name\":" << MonitorQuote(MonitoringCityName(c.firstDistrict))
            << ",\"position\":{\"x\":" << c.x << ",\"y\":" << c.y << "},\"radius\":" << c.radius
            << ",\"bounds\":{\"minX\":" << cityBounds.minX << ",\"minY\":" << cityBounds.minY
            << ",\"maxX\":" << cityBounds.maxX << ",\"maxY\":" << cityBounds.maxY << '}'
            << ",\"districtCount\":" << c.districtCount << ",\"hostileTo\":null,\"hostilityStatus\":\"미구현\"";
        map->cityFields[i]=fields.str();
        for(int j=0;j<c.districtCount;++j) {
            const int d=c.firstDistrict+j;
            int x,y;WorldContent::DistrictCenter(int(i),j,x,y,m_Layout);
            const auto bounds=WorldContent::DistrictBounds(int(i),j,m_Layout);
            std::ostringstream district;
            district << ",\"cityId\":" << MonitorQuote("city-"+std::to_string(i)) << ",\"name\":" << MonitorQuote(DistrictName(d))
                << ",\"position\":{\"x\":" << x << ",\"y\":" << y << '}'
                << ",\"bounds\":{\"minX\":" << bounds.minX << ",\"minY\":" << bounds.minY
                << ",\"maxX\":" << bounds.maxX << ",\"maxY\":" << bounds.maxY << '}';
            map->districtFields[d]=district.str();
        }
    }
    // Addresses and overview terrain are immutable within a generated world.
    std::vector<std::string> features;
    features.reserve(map->facilities.size()+map->buildings.size());
    {
        auto prefix=[&](const std::string& id,int district,int x,int y,const char* kind,
            const std::string& name,const std::string& type,const std::string& category,const std::string& address) {
            std::ostringstream item;
            item << "{\"id\":" << MonitorQuote(id) << ",\"districtId\":" << MonitorQuote("district-"+std::to_string(district))
                << ",\"cityId\":" << MonitorQuote("city-"+std::to_string(MonitoringCityForDistrict(m_Cities,district)))
                << ",\"position\":{\"x\":" << x << ",\"y\":" << y << "},\"kind\":" << MonitorQuote(kind)
                << ",\"name\":" << MonitorQuote(name) << ",\"type\":" << MonitorQuote(type)
                << ",\"category\":" << MonitorQuote(category) << ",\"address\":" << MonitorQuote(address);
            return item.str();
        };
        auto interior=[&](const char* kind,int model,int x,int y,int doorX,int doorY,int facingX,int facingY,unsigned seed,const std::string& templateType) {
            const bool available=model>=0 && model<int(buildingMetadata.size()) && buildingMetadata[model].enterable;
            std::ostringstream item;
            item << ",\"entrance\":{\"x\":" << doorX << ",\"y\":" << doorY << ",\"facingX\":" << facingX << ",\"facingY\":" << facingY
                << "},\"interior\":{\"id\":" << MonitorQuote(InteriorId(m_WorldSeed,kind,x,y))
                << ",\"seed\":" << seed << ",\"templateType\":" << MonitorQuote(templateType)
                << ",\"status\":\"" << (available?"available":"planned")
                << "\",\"generated\":false,\"entryEnabled\":" << (available?"true":"false") << '}';
            return item.str();
        };
        auto modularPlacement=[&](int model,int x,int y,int facingX,int facingY) {
            const auto& entry=ModularBuildings::MainEntry(model);
            const auto scale=ModularBuildings::AssetScale(model);
            const auto local=ModularBuildings::Rotate(entry.position,facingX,facingY);
            std::ostringstream item;
            item << ",\"modularModel\":{\"id\":" << model << ",\"slug\":" << MonitorQuote(ModularBuildings::DefinitionAt(ModularBuildings::SourceModel(model)).slug);
            if(model!=ModularBuildings::SourceModel(model))
                item << ",\"variantSlug\":" << MonitorQuote(ModularBuildings::DefinitionAt(model).slug);
            item << ",\"origin\":\"body_ground_center\",\"unitScale\":1,\"upAxis\":\"Z\",\"frontAxis\":\"-Y\""
                << ",\"positionMeters\":{\"x\":" << WorldContent::TilesToMetres(float(x))
                << ",\"y\":" << WorldContent::TilesToMetres(float(y)) << ",\"z\":0}"
                << ",\"facingX\":" << facingX << ",\"facingY\":" << facingY
                << ",\"entryWorldMeters\":{\"x\":" << WorldContent::TilesToMetres(float(x))+local.x
                << ",\"y\":" << WorldContent::TilesToMetres(float(y))+local.y << ",\"z\":" << local.z
                << "},\"entryOpeningMeters\":{\"width\":" << entry.width << ",\"height\":" << entry.height << "}"
                << ",\"sourceCategory\":" << MonitorQuote(ModularBuildings::Directory(model))
                << ",\"runtimeAsset\":" << MonitorQuote(ModularBuildings::AssetPath(model))
                << ",\"assetScale\":[" << scale.x << ',' << scale.y << ",1]";
            auto boundsJson=[&](const char* name,const ModularBuildings::Bounds& b) {
                item << ",\"" << name << "\":{\"min\":[" << b.minimum.x << ',' << b.minimum.y << ',' << b.minimum.z
                    << "],\"max\":[" << b.maximum.x << ',' << b.maximum.y << ',' << b.maximum.z << "]}";
            };
            if(model>=0 && model<int(buildingMetadata.size()) && buildingMetadata[model].present)
                boundsJson("outerLocalBoundsMeters",buildingMetadata[model].bounds);
            boundsJson("reservationLocalBoundsMeters",ModularBuildings::Reservation(model));
            item << ",\"approachAnchors\":[";
            bool first=true;
            for(const auto& anchor:ModularBuildings::ApproachAnchors(model)) {
                if(!first)item << ',';first=false;
                const auto rotated=ModularBuildings::Rotate(anchor.position,facingX,facingY);
                item << "{\"name\":" << MonitorQuote(anchor.name) << ",\"side\":" << anchor.side
                    << ",\"kind\":" << MonitorQuote(anchor.kind)
                    << ",\"localMeters\":[" << anchor.position.x << ',' << anchor.position.y << ',' << anchor.position.z
                    << "],\"worldMeters\":[" << WorldContent::TilesToMetres(float(x))+rotated.x << ','
                    << WorldContent::TilesToMetres(float(y))+rotated.y << ',' << rotated.z
                    << "],\"openingMeters\":[" << anchor.width << ',' << anchor.height << "],\"clearanceMeters\":" << anchor.clearance << '}';
            }
            item << "]}";
            return item.str();
        };
        for(size_t i=0;i<map->facilities.size();++i) {
            const auto& f=map->facilities[i];const auto& info=WorldContent::kSites[f.type];const auto& rule=WorldContent::kSiteBalance[f.type];
            const auto dimensions=WorldContent::FacilityPhysicalRule(f.type);
            const int model=ModularBuildings::ForFacility(f.type);
            const auto access=WorldContent::FacilityAccessOffset(f.type);
            features.push_back(prefix("facility-"+std::to_string(i),f.district,f.x,f.y,"facility",FacilityName(f,m_WorldSeed),info.name,WorldContent::FacilityCategoryAt(f.type),FacilityAddress(f,map->roads))
                +",\"typeId\":"+std::to_string(f.type)+",\"researchMaterial\":"+MonitorQuote(f.ResearchMaterial())
                +",\"physicalSizeMeters\":{\"width\":"+std::to_string(dimensions.lengthMeters)
                +",\"depth\":"+std::to_string(dimensions.widthMeters)+",\"height\":"+std::to_string(dimensions.heightMeters)+"}"
                +",\"resourceType\":"+std::to_string(rule.ruinResource)+",\"resourceStock\":"+std::to_string(rule.ruinStock)
                +",\"architectureSeed\":"+std::to_string(f.architectureSeed)
                +modularPlacement(model,f.x,f.y,0,-1)
                +interior("facility",model,f.x,f.y,f.x+access.x,f.y+access.y,0,-1,f.architectureSeed,info.name));
        }
        for(size_t i=0;i<map->buildings.size();++i) {
            const auto& b=map->buildings[i];
            const auto& info=WorldContent::kSites[b.appearance];
            const std::string address=BuildingAddress(b,map->roads);
            const auto dimensions=WorldContent::OrdinaryBuildingDimensions(b.model);
            const int model=b.model;
            const int entranceStep=WorldContent::OrdinaryAccessStep(b.model);
            std::ostringstream placement;
            placement << ",\"physicalSizeMeters\":{\"width\":" << dimensions.widthMetres
                << ",\"depth\":" << dimensions.depthMetres << ",\"height\":" << dimensions.heightMetres << '}';
            features.push_back(prefix("building-"+std::to_string(i),b.district,b.x,b.y,"building",info.name,info.name,
                    WorldContent::FacilityCategoryAt(b.appearance),address)
                +",\"typeId\":"+std::to_string(b.appearance)+",\"architectureSeed\":"+std::to_string(b.architectureSeed)
                +placement.str()+modularPlacement(model,b.x,b.y,b.facingX,b.facingY)
                +interior("building",model,b.x,b.y,b.x+b.facingX*entranceStep,b.y+b.facingY*entranceStep,
                    b.facingX,b.facingY,b.architectureSeed,info.name));
        }
    }
    {
        const int step=4,columns=(extentX*2+step)/step,rows=(extentY*2+step)/step;
        const char* symbols="rbuqcwfam"; // Road, Bridge, Ruin, Rubble, Chasm, Water, Forest, Field, Mountain
        auto tileAt=[this](int x,int y) {
            if(x<=-kWorldExtent+2 || x>=kWorldExtent-2 || y<=-kWorldExtent+2 || y>=kWorldExtent-2)
                return Terrain::Rubble;
            return map->terrain[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
        };
        std::ostringstream terrain;
        terrain << "{\"minX\":" << -extentX << ",\"minY\":" << -extentY << ",\"maxX\":" << extentX
            << ",\"maxY\":" << extentY << ",\"step\":" << step << ",\"rows\":[";
        for(int row=0;row<rows;++row) {
            if(row) terrain << ',';std::string cells;
            for(int col=0;col<columns;++col) {
                Terrain tile=tileAt(col*step-extentX,row*step-extentY);
                // Preserve narrow roads and bridges in the overview instead of skipping them.
                for(int dy=0;dy<step;++dy) for(int dx=0;dx<step;++dx) {
                    const int x=col*step+dx-extentX,y=row*step+dy-extentY;
                    if(x>extentX||y>extentY) continue;
                    const Terrain t=tileAt(x,y);
                    if(t==Terrain::Bridge) tile=t;
                    else if(t==Terrain::Road && tile!=Terrain::Bridge) tile=t;
                }
                cells+=symbols[int(tile)];
            }
            terrain << MonitorQuote(cells);
        }
        terrain << "]}";
        map->terrainJson=terrain.str();
    }
    map->featureMetadata=std::move(features);
    // The immutable address and terrain summaries now own everything used by later publications.
    std::vector<Terrain>().swap(map->terrain);
    std::vector<unsigned char>().swap(map->roads);
}

struct PrototypeWorld::MonitoringPublisher {
    std::mutex mutex;
    std::condition_variable ready;
    std::unique_ptr<MonitoringSnapshot> pending;
    bool stopping=false;
    std::thread worker;

    MonitoringPublisher() : worker([this] { WriteSnapshots(); }) {}

    ~MonitoringPublisher() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping=true;
        }
        ready.notify_one();
        worker.join();
    }

    void Submit(MonitoringSnapshot snapshot) {
        auto latest=std::make_unique<MonitoringSnapshot>(std::move(snapshot));
        {
            std::lock_guard<std::mutex> lock(mutex);
            pending.swap(latest);
        }
        ready.notify_one();
    }

    static std::wstring SnapshotPath() {
        wchar_t configured[32768]={};
        const DWORD length=GetEnvironmentVariableW(L"GAME_MONITOR_PATH",configured,32768);
        if(length && length<32768) return configured;
        wchar_t exe[32768]={};
        GetModuleFileNameW(nullptr,exe,32768);
        std::wstring directory(exe);
        directory=directory.substr(0,directory.find_last_of(L"\\/"));
        const auto fallback=directory+L"\\monitoring-snapshot.json";
        for(int i=0;i<5;++i) {
            if(GetFileAttributesW((directory+L"\\SimpleGame.sln").c_str())!=INVALID_FILE_ATTRIBUTES)
                return directory+L"\\monitoring-snapshot.json";
            const auto split=directory.find_last_of(L"\\/");
            if(split==std::wstring::npos) break;
            directory.resize(split);
        }
        return fallback;
    }

    void WriteSnapshots() {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
        const auto path=SnapshotPath();
        const auto temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        std::string published;
        const auto worldPath=path+L".world.json";
        FILETIME worldWriteTime{};
        auto publish=[&](const std::wstring& dest,const std::string& json,FILETIME* written) {
            std::ofstream file(temporary.c_str(),std::ios::binary|std::ios::trunc);
            file.write(json.data(),static_cast<std::streamsize>(json.size()));
            file.close();
            WIN32_FILE_ATTRIBUTE_DATA info{};
            if(written && GetFileAttributesExW(temporary.c_str(),GetFileExInfoStandard,&info))
                *written=info.ftLastWriteTime;
            if(!file.fail() && MoveFileExW(temporary.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING)) return true;
            DeleteFileW(temporary.c_str());
            return false;
        };
        for(;;) {
            std::unique_ptr<MonitoringSnapshot> snapshot;
            {
                std::unique_lock<std::mutex> lock(mutex);
                ready.wait(lock,[this] { return stopping || pending; });
                if(!pending) return;
                snapshot=std::move(pending);
            }
            WIN32_FILE_ATTRIBUTE_DATA info{};
            if(published!=snapshot->map->revision || !GetFileAttributesExW(worldPath.c_str(),GetFileExInfoStandard,&info)
                || CompareFileTime(&info.ftLastWriteTime,&worldWriteTime)!=0) {
                if(!publish(worldPath,snapshot->StaticJson(),&worldWriteTime)) continue;
                published=snapshot->map->revision;
            }
            publish(path,snapshot->ToJson(true),nullptr);
        }
    }
};

struct PrototypeWorld::BackgroundRequest {
    struct Source {
        int x,y,radius;
        WorldContent::DevelopmentStage stage;
    };

    int originX,originY,radius,width,height;
    bool detailedGround,referenceLook;
    unsigned stageHash;
    std::vector<Source> sources;

    bool SameSettings(const BackgroundRequest& other) const {
        return radius==other.radius && width==other.width && height==other.height && stageHash==other.stageHash &&
            detailedGround==other.detailedGround && referenceLook==other.referenceLook;
    }

    bool SameScene(const BackgroundRequest& other) const {
        return originX==other.originX && originY==other.originY && SameSettings(other);
    }
};

struct PrototypeWorld::PreparedBackground {
    Background::RenderMesh mesh;
    std::vector<Background::GroundOccluder> occluders;
};

struct PrototypeWorld::BackgroundPreparer {
    struct ModelRequest {
        int id;
        bool entrance;
        float distance;
    };
    std::vector<ModelRequest> modelQueue;
    std::array<bool,ModularBuildings::ModelCount> geometryRequested{},entranceRequested{};
    std::future<void> modelJob;
    int modelCenterX=0,modelCenterY=0,modelRadius=-1;

    BackgroundRequest pendingRequest{},stagedRequest{};
    std::future<PreparedBackground> future;
    std::vector<Background::GroundOccluder> stagedOccluders;
    bool staged=false;
    bool enabled=true;

    bool Ready() const {
        return future.valid() && future.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    }
};

PrototypeWorld::~PrototypeWorld() {
    // The worker reads immutable world topology. Join before destroying it.
    m_BackgroundPreparer.reset();
}

void PrototypeWorld::EnableBackgroundPrefetch() {
    if(m_BackgroundPreparer) return;
    m_RenderBuildingColumns.resize(kWorldSide);
    for(int index=0;index<int(m_Buildings.size());++index) {
        const auto& parcel=m_Buildings[index];
        m_RenderBuildingColumns[parcel.x+kWorldExtent].push_back(index);
    }
    // The painted road layout stays fixed after world generation.
    m_RoadPaintByX.resize(m_RoadPaintSegments.size());
    for(size_t index=0;index<m_RoadPaintByX.size();++index) m_RoadPaintByX[index]=index;
    std::sort(m_RoadPaintByX.begin(),m_RoadPaintByX.end(),[this](size_t a,size_t b) {
        return m_RoadPaintSegments[a].x<m_RoadPaintSegments[b].x;
    });
    m_BackgroundPreparer=std::make_unique<BackgroundPreparer>();
}

void PrototypeWorld::BuildingRenderCandidates(int centerX,int centerY,int radius,std::vector<int>& candidates) const {
    candidates.clear();
    if(m_RenderBuildingColumns.empty()) {
        for(int index=0;index<int(m_Buildings.size());++index) {
            const auto& parcel=m_Buildings[index];
            if(std::abs(parcel.x-centerX)<=radius && std::abs(parcel.y-centerY)<=radius)
                candidates.push_back(index);
        }
        return;
    }
    const int firstX=(std::max)(-kWorldExtent,centerX-radius);
    const int lastX=(std::min)(kWorldExtent,centerX+radius);
    for(int x=firstX;x<=lastX;++x)
        for(int index:m_RenderBuildingColumns[x+kWorldExtent])
            if(std::abs(m_Buildings[index].y-centerY)<=radius) candidates.push_back(index);
    // Stable depth sorts rely on the original parcel order for equal-depth objects.
    std::sort(candidates.begin(),candidates.end());
}

void PrototypeWorld::PrefetchBuildingModels(int centerX,int centerY,int viewRadius) {
    if(!m_BackgroundPreparer) return;
    auto& prep=*m_BackgroundPreparer;
    // Reconsider the look-ahead ring after crossing four tiles or changing zoom.
    constexpr int stride=4;
    if(prep.modelRadius!=viewRadius || std::abs(centerX-prep.modelCenterX)>=stride ||
       std::abs(centerY-prep.modelCenterY)>=stride) {
        prep.modelCenterX=centerX;
        prep.modelCenterY=centerY;
        prep.modelRadius=viewRadius;
        prep.modelQueue.clear();
        const int radius=viewRadius+stride;
        std::array<float,ModularBuildings::ModelCount> nearest;
        nearest.fill((std::numeric_limits<float>::max)());
        auto consider=[&](int id,int x,int y,int fx,int fy) {
            if(id<0 || id>=ModularBuildings::ModelCount || prep.entranceRequested[id]) return;
            const auto entry=ModularBuildings::Rotate(ModularBuildings::MainEntry(id).position,fx,fy);
            const float dx=x+WorldContent::MetresToTiles(entry.x)-m_PlayerX;
            const float dy=y+WorldContent::MetresToTiles(entry.y)-m_PlayerY;
            nearest[id]=(std::min)(nearest[id],dx*dx+dy*dy);
        };
        BuildingRenderCandidates(centerX,centerY,radius,m_RenderBuildingCandidates);
        for(int index:m_RenderBuildingCandidates) {
            const auto& parcel=m_Buildings[index];
            consider(parcel.model,parcel.x,parcel.y,parcel.facingX,parcel.facingY);
        }
        for(const auto& site:m_Facilities) {
            if(std::abs(site.x-centerX)<=radius && std::abs(site.y-centerY)<=radius)
                consider(ModularBuildings::ForFacility(site.type),site.x,site.y,0,-1);
        }
        const float entranceRadius=stride+WorldContent::MetresToTiles(kDoorApproachDepth);
        for(int id=0;id<ModularBuildings::ModelCount;++id) {
            if(nearest[id]==(std::numeric_limits<float>::max)()) continue;
            const bool entrance=nearest[id]<=entranceRadius*entranceRadius;
            if(entrance || !prep.geometryRequested[id])
                prep.modelQueue.push_back({id,entrance,nearest[id]});
        }
        std::sort(prep.modelQueue.begin(),prep.modelQueue.end(),[](const auto& a,const auto& b) {
            return a.distance>b.distance;
        });
    }
    if(prep.modelQueue.empty()) return;
    if(prep.modelJob.valid() && prep.modelJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
        return;
    // Only one CPU job is in flight. OpenGL uploads remain on the render thread.
    const auto next=prep.modelQueue.back();
    prep.modelQueue.pop_back();
    try {
        prep.modelJob=std::async(std::launch::async,[next] {
            if(next.entrance) {
                BuildingInterior::Get(next.id);
                BuildingDoors::Get(next.id);
            } else {
                ModularBuildings::Get(next.id);
            }
        });
        prep.geometryRequested[next.id]=true;
        if(next.entrance) prep.entranceRequested[next.id]=true;
    } catch(const std::system_error&) {
        // A required model can still be prepared by its normal caller.
    }
}

void PrototypeWorld::PublishMonitoringSnapshot() {
    if(!m_MonitorPublisher) m_MonitorPublisher=std::make_unique<MonitoringPublisher>();
    m_MonitorPublisher->Submit(CaptureMonitoringSnapshot());
}

namespace
{
	uint32_t NewWorldSeed()
    {
        static std::atomic<uint32_t> sequence{0};
        static const uint32_t origin=[]() {
            std::random_device random;
            return uint32_t(random()) ^ uint32_t(std::chrono::high_resolution_clock::now().time_since_epoch().count());
        }();
        // Unique within this process until the 32-bit counter wraps.
        return origin + sequence.fetch_add(1) * 2654435761u;
    }
    const float kTileWidth=WorldContent::kTileHalfWidthPixels*2.f;
    const float kTileHeight=WorldContent::kTileHalfHeightPixels*2.f;
    const auto kActorMargins=[] {
        std::array<float,3> margins={{190.f*WorldContent::kGameplayZoom,
            290.f*WorldContent::kGameplayZoom,100.f*WorldContent::kGameplayZoom}};
        for(int type=0;type<int(WorldContent::kSiteTypeCount);type++) {
            const auto size=WorldContent::FacilityPhysicalRule(type);
            margins[0]=(std::max)(margins[0],WorldContent::ProjectedWidth(size.lengthMeters,size.widthMeters)*.5f);
            margins[1]=(std::max)(margins[1],WorldContent::ProjectedBuildingHeight(
                size.lengthMeters,size.widthMeters,size.heightMeters));
            margins[2]=(std::max)(margins[2],WorldContent::ProjectedGroundDepth(size.lengthMeters,size.widthMeters)*.5f);
        }
        return margins;
    }();
	const float kPlayerSpeed = PlayerMotion::WalkSpeed;
	const int kChunkTileSize = 16;

	// Soft-edged, irregular silhouettes, all submitted through the existing batch renderer.
	void LandscapePatch(Renderer* renderer, float x, float y, float rx, float ry,
		float seed, float r, float g, float b, float alpha = 1.f)
	{
		float points[18];
		for (int i = 0; i < 9; ++i)
		{
			static const float unitX[]={1.f,0.766044f,0.173648f,-0.5f,-0.939693f,-0.939693f,-0.5f,0.173648f,0.766044f};
			static const float unitY[]={0.f,0.642788f,0.984808f,0.866025f,0.342020f,-0.342020f,-0.866025f,-0.984808f,-0.642788f};
			const float radius = 0.90f + 0.025f * ((i * 7 + static_cast<int>(seed * 3)) % 5);
			points[i * 2] = x + unitX[i] * rx * radius;
			points[i * 2 + 1] = y + unitY[i] * ry * radius;
		}
		renderer->DrawPolygon(points, 9, r, g, b, alpha);
	}
}

PrototypeWorld::PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight)
    : PrototypeWorld(renderer,windowWidth,windowHeight,NewWorldSeed()) {}

PrototypeWorld::PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight, uint32_t seed, WorldContent::LayoutVersion layout,bool expandPopulation)
	: m_WorldSeed(seed), m_Layout(layout), m_Renderer(renderer), m_WindowWidth(windowWidth), m_WindowHeight(windowHeight)
{
	InitializeExploration();
    InitializeBackgroundPilot();
    InitializeBlockGround();
    InitializeBlockAlleys();
    InitializeAlleySurfaces();
    // Exploration cached edges against the terrain before block and alley construction.
    m_OutdoorStepCosts.clear();
    InitializeVillageWalk();
    AssignCityWorkshops();
    PlaceSupplyGuards();
    m_OriginalResidents=m_Residents.size();
    if(expandPopulation) ExpandDistrictPopulation();
    InitializeResidentFood(0);
	std::cout << "\n[기록 보관소] 신호가 감지되었습니다. WASD 또는 방향키로 폐허를 탐험하세요.\n";
	std::cout << "[레벨 1] F: 줍기·채집·마시기, B: 배낭, Z: 근접 공격, X: 사격, C: 장전.\n";
	SetDialogue("[정착] 보급품이나 시설 곁에서 F로 줍거나 채집하세요. 식수 탱크에서는 F로 마십니다. B로 배낭을 열고 물품을 클릭해 사용하세요. F1 도보 안내 / F5 저장 / F9 이어하기.");

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		m_Loot[index].worldX += m_StartX + (Noise(index, 1, 2001) - 0.5f) * 1.2f;
		m_Loot[index].worldY += m_StartY + (Noise(index, 2, 2002) - 0.5f) * 1.6f;
	}

	RebuildSceneGraph();
	RecordMonitorEvent(m_StartCity,"world_started","월드 생성 및 정착 시작");
}

void PrototypeWorld::RebuildSceneGraph()
{
	m_SceneGraph.Clear();
	m_FacilityActors.clear();
	m_ResidentActors.clear();

	m_PlayerActor = m_SceneGraph.AddActor(ActorType::Player, m_PlayerX, m_PlayerY);
	m_EquipmentCacheActor = m_SceneGraph.AddActor(ActorType::EquipmentCache, m_StartX - 2.f, static_cast<float>(m_StartY));
    for(auto& guard:m_Guards) {
        const auto pos=guard.Position();
        guard.actor=m_SceneGraph.AddActor(ActorType::MachineEnemy,pos[0],pos[1]);
    }

	for (const Facility& facility : m_Facilities)
	{
		m_FacilityActors.push_back(m_SceneGraph.AddActor(ActorType::Facility,
			static_cast<float>(facility.x), static_cast<float>(facility.y)));
	}

	for (const ResidentNpc& resident : m_Residents)
	{
		m_ResidentActors.push_back(m_SceneGraph.AddActor(ActorType::Resident,
			resident.worldX, resident.worldY));
	}

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		const LootItem& loot = m_Loot[index];
		m_LootActors[index] = m_SceneGraph.AddActor(ActorType::Loot, loot.worldX, loot.worldY);
	}

	SyncSceneActors();
	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, ActiveChunkRadius());
}

void PrototypeWorld::SyncSceneActors()
{
    for(const auto& guard:m_Guards) {
        const auto pos=guard.Position();
        if(auto* actor=m_SceneGraph.FindActor(guard.actor)) actor->SetPosition(pos[0],pos[1]);
    }
	Actor* player = m_SceneGraph.FindActor(m_PlayerActor);

	if (player != nullptr)
	{
		player->SetPosition(m_PlayerX, m_PlayerY);
	}
}

bool PrototypeWorld::IsActorActive(ActorId id) const
{
	return m_SceneGraph.IsActorActive(id);
}

void PrototypeWorld::SetMoveKey(int direction, bool pressed)
{
	switch (direction)
	{
	case 0: m_MoveLeft = pressed; break;
	case 1: m_MoveRight = pressed; break;
	case 2: m_MoveUp = pressed; break;
	case 3: m_MoveDown = pressed; break;
	default: break;
	}
}

int PrototypeWorld::VisibleTileRadius() const
{
    // Inverse of the 64 x 32 isometric projection, plus tall sprites at the edges.
    return (std::max)(30,int(ceilf(m_WindowWidth/(kTileWidth*2.f)+m_WindowHeight/(kTileHeight*2.f)))+12);
}
int PrototypeWorld::ActiveChunkRadius() const
{
    return (VisibleTileRadius()+kChunkTileSize-1)/kChunkTileSize;
}
void PrototypeWorld::Resize(int width,int height)
{
    if(width<=0 || height<=0) return;
    if(width!=m_WindowWidth || height!=m_WindowHeight) m_BackgroundRadius=0;
    m_WindowWidth=width;m_WindowHeight=height;
    m_SceneGraph.Cull(m_CameraX,m_CameraY,kChunkTileSize,ActiveChunkRadius());
}

void PrototypeWorld::FinishResidentWork(ResidentNpc& npc)
{
    ++npc.workDone;
    if(npc.role==2 && npc.workDone%3==0)
    {
        ++m_Villages[npc.village].improvements;
        RecordMonitorEvent(npc.village,"development","마을 기술 개선이 진행되었습니다.",MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
    }
}

void PrototypeWorld::Update(float deltaTime)
{
    const float motionDt=(std::max)(0.f,(std::min)(deltaTime,.25f));
    AdvanceDoors(motionDt);
    const auto previousMotion=m_PlayerMotion;
    float actualDistance=0.f;
    const float previousDay=DayLighting::WorldDay(m_WorldSeconds);
	m_WorldSeconds += motionDt;
	float screenMoveX = 0.f;
	float screenMoveY = 0.f;

	if (m_MoveLeft) screenMoveX -= 1.f;

	if (m_MoveRight) screenMoveX += 1.f;

	if (m_MoveUp) screenMoveY += 1.f;

	if (m_MoveDown) screenMoveY -= 1.f;
	m_PlayerMoving = screenMoveX != 0.f || screenMoveY != 0.f;
    if(m_PlayerMoving) m_Sleeping=false;
    m_Satiety=fmaxf(0.f,m_Satiety-motionDt*(m_PlayerMoving?.09f:.05f));
    m_Fatigue=m_Sleeping?fmaxf(0.f,m_Fatigue-motionDt*2.f):fminf(100.f,m_Fatigue+motionDt*(m_PlayerMoving?.1f:.04f));
    if(m_Sleeping && m_Fatigue<=0.f) {m_Sleeping=false;SetDialogue("[수면] 충분히 쉬었습니다.");}

	if (m_PlayerMoving)
	{
		const float length = sqrtf(screenMoveX * screenMoveX + screenMoveY * screenMoveY);
		screenMoveX /= length;
		screenMoveY /= length;

		// 화면 기준 8방향 입력을 등각 월드 축으로 변환한다.
		const float worldMoveX = (screenMoveX + screenMoveY) * 0.70710678f;
		const float worldMoveY = (screenMoveY - screenMoveX) * 0.70710678f;
		const float oldX = m_PlayerX;
		const float oldY = m_PlayerY;
		// Door leaves and stair treads are narrower than outdoor navigation cells.
		const float distance = (m_RunHeld?PlayerMotion::RunSpeed:kPlayerSpeed) * motionDt;
		const auto nearby=m_Interior.model<0?FindInteriorEntrance(true):m_Interior;
		const int steps = static_cast<int>(ceilf(distance / (nearby.model<0?.1f:.04f)));
		for (int step = 0; step < steps; ++step)
		{
			const float dx = worldMoveX * distance / steps;
			const float dy = worldMoveY * distance / steps;
			if(dx!=0.f) TryMovePlayer(m_PlayerX+dx,m_PlayerY,nearby);
			if(dy!=0.f) TryMovePlayer(m_PlayerX,m_PlayerY+dy,nearby);
		}
		const float traveled = hypotf(m_PlayerX - oldX, m_PlayerY - oldY);
        actualDistance=traveled;
		m_PlayerMoving = traveled > 0.0001f;
        if(m_PlayerMoving) {
            const float dx=m_PlayerX-oldX,dy=m_PlayerY-oldY;
            m_PlayerFacing=PlayerMotion::Direction(dx-dy,dx+dy);
        } else m_PlayerFacing=PlayerMotion::Direction(screenMoveX,screenMoveY);
		m_Stamina = fmaxf(18.f, m_Stamina - traveled * (m_RunHeld?.66f:.22f));
		m_ExerciseDistance += traveled;

		if (m_ExerciseDistance >= 24.f)
		{
			m_ExerciseDistance = 0.f;
			AddSurvivalExperience(6.f);
		}
	}
	else
	{
		m_Stamina = fminf(100.f, m_Stamina + deltaTime * 7.f * (m_Satiety<20.f?.45f:1.f) * (m_Thirst<20.f?.5f:1.f) * (m_Fatigue>75.f?.5f:1.f));
	}
    IndexGuardCandidates();
    for(auto& guard:m_Guards) {
        const float offset=guard.offset;
        UpdateSupplyGuard(guard,motionDt);
        const float segment=std::hypot(float(guard.approach[0]-guard.home[0]),float(guard.approach[1]-guard.home[1]));
        if(guard.offset!=offset) {
            const int dx=guard.approach[0]-guard.home[0],dy=guard.approach[1]-guard.home[1];
            guard.facingRight=(guard.offset-offset)*(dx-dy)>0.f;
        }
        guard.treadPhase=std::fmod(guard.treadPhase+(guard.offset-offset)*segment*5.f+10.f,1.f);
    }
    m_PlayerMotion=m_PlayerMoving?(m_RunHeld?PlayerMotion::Run:PlayerMotion::Walk):PlayerMotion::Idle;
    if(previousMotion!=m_PlayerMotion) {
        m_PreviousPlayerMotion=previousMotion;
        m_PreviousPlayerPhase=m_PlayerGaitPhase;
        m_PlayerTransition=0.f;
    }
    m_PlayerTransition=(std::min)(1.f,m_PlayerTransition+motionDt/.12f);
    if((previousMotion==PlayerMotion::Idle)!=(m_PlayerMotion==PlayerMotion::Idle)) {
        m_PlayerGaitPhase=0.f;
        m_PlayerEntryDistance=0.f;
    }
    if(m_PlayerMotion!=PlayerMotion::Idle) m_PlayerEntryDistance+=actualDistance;
    m_PlayerGaitPhase=PlayerMotion::Advance(m_PlayerGaitPhase,actualDistance,m_PlayerMotion,motionDt);
	m_Thirst = fmaxf(0.f, m_Thirst - deltaTime * 0.12f);
	// Equal offsets on both ground axes raise the fixed camera without
	// changing the shared projection used by terrain and building meshes.
	const float elevationOffset=WorldContent::ProjectedHeight(m_PlayerElevation)/kTileHeight;
	m_CameraX += (m_PlayerX + elevationOffset - m_CameraX) * fminf(1.f, deltaTime * 5.f);
	m_CameraY += (m_PlayerY + elevationOffset - m_CameraY) * fminf(1.f, deltaTime * 5.f);
	SyncSceneActors();
    const bool newDay=DayLighting::WorldDay(m_WorldSeconds)!=previousDay;
	for(size_t i=0;i<m_Residents.size();++i) {
		ResidentNpc& npc=m_Residents[i];
		const float previousX=npc.worldX,previousY=npc.worldY;
        if(newDay) npc.mealsToday=0;
        const float energyUsed=motionDt*(npc.walking && npc.machineRecovery<=0.f?1.25f:1.f);
        npc.hunger=fminf(ResidentNpc::MealHunger,npc.hunger+energyUsed);
        if(npc.machineRecovery>0.f) {
            npc.walking=false; npc.stepDistance=0.f;
            npc.machineRecovery=fmaxf(0.f,npc.machineRecovery-motionDt);
            continue;
        }
        EatResidentMeal(npc);
        auto& shop=m_CityWorkshops[npc.village];
        const bool crateReady=npc.crateOrderPending && npc.belongings[0]>=kCrateWood;
        const bool poweredWork=int(i)==shop.worker &&
            npc.personalKnowledge>0 && npc.belongings[2]>0 && npc.belongings[11]>0 &&
            (shop.stage==WorkshopStage::ShaftOrdered || shop.stage==WorkshopStage::Powered);
        if(crateReady) {
            if(AtWorkStation(npc,npc.crateWorkshop)) {
                npc.belongings[0]-=kCrateWood;
                ++npc.personalCrates;
                npc.crateOrderPending=false;
                RecordMonitorEvent(npc.village,"crate_produced","주민이 개인 보관 상자를 만들었습니다.",GetWorkSite(npc.crateWorkshop).district);
                FinishResidentWork(npc);
            }
        } else if(poweredWork) {
            UpdatePoweredWork(npc,shop);
        } else if(npc.home>=0) {
            const bool provision=i>=m_OriginalResidents || m_WorldSeconds>=30.f;
            if(!provision || !UpdateFoodWork(npc)) {
                const int destination=int(i)==shop.worker && shop.site>=0?shop.site:npc.home;
                AtWorkStation(npc,destination);
            }
        }

		const float dx=npc.goalX-npc.worldX,dy=npc.goalY-npc.worldY;
		const float distance=sqrtf(dx*dx+dy*dy);
		if(distance>.003f) {
            const float step=(std::min)(distance,motionDt*PlayerMotion::WalkSpeed);
            const auto nearby=FindResidentEntrance(npc);
            const int substeps=(std::max)(1,int(std::ceil(step/.04f)));
            const float stepX=dx/distance*step/substeps,stepY=dy/distance*step/substeps;
            for(int move=0;move<substeps;++move) {
                if(stepX!=0.f) TryMoveResident(npc,npc.worldX+stepX,npc.worldY,nearby);
                if(stepY!=0.f) TryMoveResident(npc,npc.worldX,npc.worldY+stepY,nearby);
            }
			Actor* actor=m_SceneGraph.FindActor(m_ResidentActors[i]);
			if(actor) actor->SetPosition(npc.worldX,npc.worldY);
		}
        const float movedX=npc.worldX-previousX,movedY=npc.worldY-previousY;
        const float moved=std::hypot(movedX,movedY);
        const bool walking=moved>.00001f;
        if(walking!=npc.walking) { npc.gaitPhase=0.f; npc.stepDistance=0.f; }
        npc.walking=walking;
        if(walking) {
            npc.stepDistance+=moved;
            npc.facing=PlayerMotion::Direction(movedX-movedY,movedX+movedY);
        }
        npc.gaitPhase=PlayerMotion::Advance(npc.gaitPhase,moved,walking?PlayerMotion::Walk:PlayerMotion::Idle,motionDt);
    }
	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, ActiveChunkRadius());
	if(!m_BagOpen) m_DialogueRemaining = fmaxf(0.f, m_DialogueRemaining - deltaTime);
	m_BagSiteCheckTimer -= deltaTime;
	if(m_BagSiteCheckTimer <= 0.f) {
        m_BagSiteCheckTimer=.3f;
        if(m_BagOpen && CurrentWorkSite()!=m_BagSite) ShowResources();
    }

	if (m_Reloading)
	{
		m_ReloadRemaining -= deltaTime;

		if (m_ReloadRemaining <= 0.f)
		{
			const int neededAmmo = 6 - m_Ammo;
			const int loadedAmmo = m_AmmoReserve < neededAmmo ? m_AmmoReserve : neededAmmo;
			m_Ammo += loadedAmmo;
			m_AmmoReserve -= loadedAmmo;
			m_Reloading = false;
			SetDialogue("[장전 완료] 전투 경험치가 높을수록 장전 시간이 짧아집니다.");
		}
	}

}

void PrototypeWorld::Interact(bool conversationOnly)
{
    const auto target=FindInteriorEntrance();
    const auto* door=BuildingDoors::Get(target.model);
    if(!conversationOnly && door && !door->leaves.empty()) {
        const unsigned key=DoorKey(target.facility,target.index);
        const bool opening=!IsInteriorDoorOpen(target.facility,target.index);
        const float progress=DoorProgress(target.facility,target.index);
        if(DoorSweepBlocked(target,progress,opening?1.f:0.f)) {
            SetDialogue("[문] 문짝이 움직일 공간을 비워 주세요.");
            return;
        }
        m_InteriorDoors[key]={target,progress,opening};
        DismissDialogue();
        return;
    }
    const int npc=FindNearbyResident();
    if(npc<0) {
        SetDialogue("[행동] 문이나 대화할 주민에게 가까이 가세요.");
        return;
    }
    m_Residents[npc].relationship=(std::min)(100,m_Residents[npc].relationship+2);
    PrintGeneratedNpcDialogue(npc);
}

void PrototypeWorld::HelpResident(bool parts)
{
    const int index=FindNearbyResident();
    if(index<0) {SetDialogue("[인계] 물건을 건넬 주민에게 가까이 가세요.");return;}
    auto& npc=m_Residents[index];
    int given=0;
    for(int item:{0,5,2,11}) {
        if(parts!=(item==2 || item==11) || m_Resources[item]<=0) continue;
        --m_Resources[item];
        ++npc.belongings[item];
        ++given;
        if(!parts) break;
    }
    if(!given) {SetDialogue("[인계] Y 목재 또는 작물 한 개 · Shift+Y 고철·기계부품 한 개씩");return;}
    npc.relationship=(std::min)(100,npc.relationship+2);
    RecordMonitorEvent(npc.village,"supplies","플레이어가 대면한 주민에게 물건을 직접 건넸습니다.");
    ShowVillage();
}

void PrototypeWorld::ExchangeCrop(bool request)
{
    const int i=FindNearbyResident();
    if(i<0) {SetDialogue("[작물 인계] 주민 가까이에서 사용하세요."); return;}
    auto& npc=m_Residents[i];
    if(request) {
        if(npc.relationship<0 || npc.belongings[5]<2 || ResourceLoad()>=120) {
            SetDialogue("[작물 요청] 주민에게 여분이 있고 관계와 배낭 공간이 충분해야 합니다."); return;
        }
        --npc.belongings[5]; ++m_Resources[5];
    } else {
        if(!m_Resources[5]) {SetDialogue("[작물 인계] 배낭에 작물이 없습니다."); return;}
        --m_Resources[5]; ++npc.belongings[5];
    }
    ShowVillage();
}

void PrototypeWorld::ToggleSleep()
{
    if(m_Sleeping) {m_Sleeping=false; SetDialogue("[수면] 잠에서 깼습니다.");return;}
    if(m_Interior.model<0) {SetDialogue("[수면] 실내에 들어가서 잠을 청하세요.");return;}
    if(HomeResident(CurrentWorkSite())>=0) {SetDialogue("[수면] 거주자가 있는 집입니다. 빈 건물을 찾으세요.");return;}
    m_Sleeping=true;
    SetDialogue("[수면] 쉬는 중 · 이동하거나 Shift+R로 일어납니다.");
}

void PrototypeWorld::EatCrop(int food)
{
    if((food!=ItemArt::Crop && food!=ItemArt::Fish) || !m_Resources[food]) {SetDialogue("[식사] 배낭에 먹을 식량이 없습니다.");return;}
    if(m_Satiety>=99.f && m_Stamina>=100.f && m_Health>=100.f) {SetDialogue("[식사] 지금은 충분히 회복했습니다.");return;}
    --m_Resources[food];
    m_Satiety=fminf(100.f,m_Satiety+24.f);
    m_Stamina=fminf(100.f,m_Stamina+15.f);
    m_Health=fminf(100.f,m_Health+5.f);
    SetDialogue(food==ItemArt::Fish?"[식사] 수산물을 먹었습니다.":"[식사] 작물을 먹었습니다.");
    m_FeedbackItem=food;
}

void PrototypeWorld::PioneerKnowledge()
{
	if(m_PlayerDiscovery>0) {SetDialogue("[근본 연구] 이미 이 시제품의 첫 지식 경계를 개척했습니다. U로 주민에게 공개하세요.");return;}
    const int site=CurrentWorkSite(),city=WorkshopCityAt(site);
    if(city<0) {
        SetDialogue("[근본 연구] F1에 표시되는 현지 동력 공방에서 P로 연구하세요."); return;
    }
    const bool studied=site<int(m_Facilities.size())?m_Facilities[site].studied:m_Buildings[site-m_Facilities.size()].studied;
    if(!studied || (!GetWorkSite(site).inspected && !m_CityWorkshops[city].heard)) {
        SetDialogue("[근본 연구] 정비서(K)를 현장 조사(Q) 또는 공방 주민 전언(E)과 대조하세요."+WorkshopResearchNote(city));
        return;
    }
	m_PlayerDiscovery=1;
	SetDialogue("[근본 연구] 플레이어가 복구 동력의 새로운 원리를 처음 확정했습니다. NPC는 이 경계를 독자적으로 넘지 못합니다. 주민과 대면해 U로 직접 가르치세요.");
}

void PrototypeWorld::ShareKnowledge()
{
	const int index=FindNearbyResident();
	if(index<0) {SetDialogue("[지식 공개] 주민에게 가까이 가서 U를 누르세요.");return;}
	ResidentNpc& npc=m_Residents[index];
    if(m_PlayerDiscovery==0) {SetDialogue("[전수] 아직 주민에게 전할 동력 연구가 없습니다.");return;}
    auto& shop=m_CityWorkshops[npc.village];
    // A resident taught before this city had a workshop can also take the job.
    const bool takingOver=shop.worker>=0 && shop.worker!=index && !m_Residents[shop.worker].personalKnowledge &&
        shop.site>=0 && npc.home>=0 && !VillagePath(GetWorkSite(npc.home).access,GetWorkSite(shop.site).access,100).empty();
    if(takingOver) shop.worker=index;
    if(m_PlayerDiscovery<=npc.personalKnowledge) {
        SetDialogue(takingOver?"[전수] 이 주민이 이미 배운 기술로 현지 공방의 작업을 맡습니다.":
            "[전수] 이 주민에게 전수할 새로운 연구가 없습니다.");
        return;
    }
    npc.personalKnowledge=m_PlayerDiscovery;
    m_PublicKnowledge=m_PlayerDiscovery;
    npc.relationship=(std::min)(100,npc.relationship+12);
	RecordMonitorEvent(npc.village,"knowledge_shared","플레이어가 새로운 원리를 공개했습니다.");
	SetDialogue(shop.worker==index?"[전수] 이 주민이 현지 공방의 동력 작업을 맡습니다. Shift+Y로 고철과 기계부품을 건네세요.":
        "[전수] 이 주민이 동력 원리를 배웠습니다. F1에서 현지 공방을, 주민과 떨어진 곳에서 I로 담당자의 위치를 확인하세요.");
}

void PrototypeWorld::ShowVillage()
{
	const int i=FindNearbyResident();
    if(i<0) {
        const int city=PlayerCity();
        if(city<0 || m_CityWorkshops[city].worker<0) {SetDialogue("[생활] 가까운 주민 앞에서 I로 살펴보세요.");return;}
        const auto& worker=m_Residents[m_CityWorkshops[city].worker];
        SetDialogue("[공방 주민] "+DirectionTo(worker.worldX,worker.worldY)+" · 약 "+
            std::to_string(int(std::hypot(worker.worldX-m_PlayerX,worker.worldY-m_PlayerY)*WorldContent::TilesToMetres(1.f)))+
            "m\n주민 가까이에서 I로 개인 상태 확인 · Shift+F 내 작물 먹기");
        return;
    }
    const auto& npc=m_Residents[i];
    SetDialogue("[주민 "+std::to_string(i+1)+"] "+(npc.home>=0?WorkSiteAddress(npc.home):"거처 미정")+
        "\n개인 작물 "+std::to_string(npc.belongings[5])+" · 간편식(통조림·빵) "+std::to_string(npc.meals)+" · 목재 "+std::to_string(npc.belongings[0])+
        " · 상자 "+std::to_string(npc.personalCrates)+" · 개인 보관 작물 "+std::to_string(npc.pantry)+"\n동력 지식 "+std::to_string(npc.personalKnowledge)+
        "\nY 물건 인계 · Shift+Y 부품 · Ctrl+Y 작물 주기 · Alt+Y 작물 요청 · U 전수");
}

void PrototypeWorld::SetDialogue(const std::string& utf8Text)
{
    m_BagOpen=false;m_FeedbackItem=-1;
	m_InspectionPanel=false;
	const int length = MultiByteToWideChar(CP_UTF8, 0, utf8Text.c_str(), -1, nullptr, 0);

	if (length <= 1)
	{
		m_DialogueText.clear();
		return;
	}
	m_DialogueText.resize(static_cast<size_t>(length));
	MultiByteToWideChar(CP_UTF8, 0, utf8Text.c_str(), -1, &m_DialogueText[0], length);
	m_DialogueText.resize(static_cast<size_t>(length - 1));
	// Cap each page to four readable lines; preserve explicit paragraph breaks.
	m_DialoguePages.clear();
	std::wstring page, remaining=m_DialogueText;
	int lines=0;
	while(!remaining.empty())
	{
		size_t count=remaining.find(L'\n');
		if(count==std::wstring::npos) count=remaining.size();
		if(count>46)
		{
			count=46;
			const size_t space=remaining.rfind(L' ',count);
			if(space!=std::wstring::npos && space>20) count=space;
		}
		page+=remaining.substr(0,count)+L"\n";
		remaining.erase(0,count);
		if(!remaining.empty() && (remaining.front()==L'\n' || remaining.front()==L' ')) remaining.erase(0,1);
		if(++lines==4 || remaining.empty()) { m_DialoguePages.push_back(page); page.clear(); lines=0; }
	}
	m_DialoguePage=m_DialoguePages.size()-1;
	m_DialogueRemaining = 1.f;
	NextDialoguePage();
}

const std::wstring& PrototypeWorld::GetDialogueText() const
{

	static const std::wstring empty;
	return m_DialogueRemaining > 0.f ? m_DialogueText : empty;
}
void PrototypeWorld::QuickCollect()
{
    if(NearWaterPoint()) {
        m_WaterInspected=true;
        Pickup();
        return;
    }
    if(m_Interior.model<0 && ((IsNearEquipmentCache() && !m_HasGun) || FindNearbyItem()>=0)) {
        Pickup();
        return;
    }
    const int site=CurrentWorkSite();
    if(site<0) {SetDialogue("물품이나 시설 입구에 가까이 가세요. B 배낭");return;}
    if(m_Interior.model>=0 && !m_Interior.facility && HomeResident(site)>=0) {GatherResource();return;}
    if(!GetWorkSite(site).inspected) InspectFacility();
    if(site<int(m_Facilities.size()) && HasDrill() && !m_Facilities[site].bedrockMined &&
       m_Facilities[site].type==WorldContent::TypeId(WorldContent::FacilityType::MineralExtractionSorting)) {
        DrillBedrock();return;
    }
    GatherResource();
}

void PrototypeWorld::Pickup()
{
    if(NearWaterPoint()) {
        if(!m_WaterInspected) { SetDialogue("[식수 탱크] Q로 식수 표지와 저장량을 먼저 확인하세요."); return; }
        if(m_WaterServings==0) { SetDialogue("[식수 탱크] 탱크가 비었습니다. Enter로 보충 설비를 확인하세요."); return; }
        if(m_Thirst>=99.f) { SetDialogue("[식수 탱크] 지금은 물이 충분합니다."); return; }
        --m_WaterServings;
        m_Thirst=fminf(100.f,m_Thirst+32.f);
        SetDialogue("[식수 탱크] 식수를 마셨습니다. 남은 식수 "+std::to_string(m_WaterServings)+"회분. 녹색 표지를 따라 재배지로 가세요.");
        m_FeedbackItem=ItemArt::Water;
        return;
    }
	if(m_Interior.model>=0) return;
	if (IsNearEquipmentCache() && (!m_HasGun || FindNearbyItem()<0))
	{
		if (!m_HasKnife)
		{
			m_HasKnife = true;
			SetDialogue("[폐허 장비함] 전투 칼을 받았습니다. Z로 근접 공격을 사용하세요.");
            m_FeedbackItem=ItemArt::Knife;
			return;
		}

		if (!m_HasGun)
		{
			m_HasGun = true;
			m_Ammo = 6;
			m_AmmoReserve = 18;
			SetDialogue("[폐허 장비함] 권총과 탄약을 받았습니다. X로 사격하고 C로 장전하세요.");
            m_FeedbackItem=ItemArt::Pistol;
			return;
		}

		SetDialogue("[폐허 장비함] 장비는 충분합니다. 필요할 때 장비를 사용하세요.");
		return;
	}

	const int itemIndex = FindNearbyItem();

	if (itemIndex < 0)
	{
		SetDialogue("[시스템] 가까운 보급품이 없습니다. 빛나는 상자를 찾아 F를 누르세요.");
		return;
	}

	LootItem& item = m_Loot[itemIndex];
	item.collected = true;
	Actor* itemActor = m_SceneGraph.FindActor(m_LootActors[itemIndex]);

	if (itemActor != nullptr) itemActor->SetEnabled(false);

	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, ActiveChunkRadius());

	switch (item.type)
	{
	case ItemType::Water:
		m_Thirst = fminf(100.f, m_Thirst + 32.f);
		AddSurvivalExperience(18.f);
		SetDialogue("[파밍] 정수된 물을 얻었습니다. 갈증이 회복되고 생존 경험치를 얻었습니다.");
		break;
	case ItemType::Food:
		m_Stamina = fminf(100.f, m_Stamina + 38.f);
        m_Satiety=fminf(100.f,m_Satiety+24.f);
		AddSurvivalExperience(15.f);
		SetDialogue("[파밍] 보존 식량을 먹었습니다. 포만과 기력이 회복되었습니다.");
		break;
	case ItemType::MedKit:
		m_Health = fminf(100.f, m_Health + 42.f);
		AddSurvivalExperience(12.f);
		SetDialogue("[파밍] 의료 키트를 사용했습니다. 체력이 회복되었습니다.");
		break;
	case ItemType::WeaponUpgrade:
		++m_WeaponUpgradeLevel;
		AddCombatExperience(25.f);
		SetDialogue("[파밍] 무기 강화 부품을 장착했습니다. 공격력이 증가했습니다.");
		break;
	case ItemType::ExperienceChip:
		AddSurvivalExperience(36.f);
		SetDialogue("[파밍] 생존 훈련 칩을 분석했습니다. 생존 경험치를 얻었습니다.");
		break;
	}
    m_FeedbackItem=ItemArt::Water+int(item.type);
}

void PrototypeWorld::MeleeAttack()
{
	const int guard=NearestGuard(2.8f);
	if (!m_HasKnife || m_Stamina < 14.f || guard<0)
	{
		SetDialogue("[전투] 칼을 준비하고 시야 안의 경비 기계에 접근하세요.");
		return;
	}

	m_Stamina -= 14.f;
	InterruptGuard(guard,24.f + m_WeaponUpgradeLevel * 7.f);
}

void PrototypeWorld::RangedAttack()
{
	if (!m_HasGun || m_Reloading || m_Ammo <= 0)
	{
		SetDialogue("[전투] 권총과 장전된 탄약이 필요합니다.");
		return;
	}

	const int guard=NearestGuard(15.f);
	if (guard<0)
	{
		SetDialogue("[전투] 사격 범위 안에 보이는 경비 기계가 없습니다.");
		return;
	}

	--m_Ammo;
	const float accuracy = fminf(0.92f, 0.58f + m_CombatLevel * 0.07f);
	const bool hit = Noise(static_cast<int>(m_PlayerX * 10.f), static_cast<int>(m_PlayerY * 10.f), m_Ammo + m_CombatLevel * 31) < accuracy;

	if (hit)
	{
		InterruptGuard(guard,18.f + m_CombatLevel * 4.f + m_WeaponUpgradeLevel * 6.f);
	}
	else
	{
		SetDialogue("[전투] 사격이 빗나갔습니다. 전투 레벨을 올리면 정확도가 증가합니다.");
	}
}

void PrototypeWorld::Reload()
{
	if (!m_HasGun || m_Reloading || m_AmmoReserve <= 0 || m_Ammo >= 6)
	{
		SetDialogue("[장전] 장전할 수 없습니다.");
		return;
	}

	m_Reloading = true;
	m_ReloadRemaining = fmaxf(0.45f, 1.65f - (m_CombatLevel - 1) * 0.16f);
	SetDialogue("[장전] 탄창을 교체합니다.");
}

int PrototypeWorld::FindNearbyItem() const
{
	int nearestIndex = -1;
	float nearestDistance = 1.65f;

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		const LootItem& item = m_Loot[index];
		const Actor* actor = m_SceneGraph.FindActor(m_LootActors[index]);

		if (item.collected || actor == nullptr || !actor->IsActive()) continue;
		const float dx = actor->GetWorldX() - m_PlayerX;
		const float dy = actor->GetWorldY() - m_PlayerY;
		const float distance = sqrtf(dx * dx + dy * dy);

		if (distance < nearestDistance)
		{
			nearestDistance = distance;
			nearestIndex = index;
		}
	}

	return nearestIndex;
}

bool PrototypeWorld::IsNearEquipmentCache() const
{
	const Actor* cache = m_SceneGraph.FindActor(m_EquipmentCacheActor);

	if (cache == nullptr || !cache->IsActive()) return false;

	const float dx = cache->GetWorldX() - m_PlayerX;
	const float dy = cache->GetWorldY() - m_PlayerY;
	return dx * dx + dy * dy < 5.8f;
}

int PrototypeWorld::NearestGuard(float range) const
{
    if(m_Interior.model>=0) return -1;
    int selected=-1;
    for(int i=0;i<int(m_Guards.size());++i) {
        const auto point=m_Guards[i].Position();
        const float dx=point[0]-m_PlayerX,dy=point[1]-m_PlayerY;
        const float distance=std::hypot(dx,dy);
        if(distance>range) continue;
        const int steps=(std::max)(1,int(std::ceil(distance*10.f)));
        bool clear=true;
        for(int n=1;n<=steps && clear;++n) clear=CanWalk(m_PlayerX+dx*n/steps,m_PlayerY+dy*n/steps);
        if(clear) {range=distance; selected=i;}
    }
    return selected;
}

void PrototypeWorld::AddCombatExperience(float amount)
{
	m_CombatExperience += amount;

	while (m_CombatExperience >= m_CombatLevel * 60.f)
	{
		m_CombatExperience -= m_CombatLevel * 60.f;
		++m_CombatLevel;
		SetDialogue("[레벨업] 전투 레벨이 올랐습니다. 정확도와 장전 속도가 증가합니다.");
	}
}

void PrototypeWorld::AddSurvivalExperience(float amount)
{
	m_SurvivalExperience += amount;

	while (m_SurvivalExperience >= m_SurvivalLevel * 55.f)
	{
		m_SurvivalExperience -= m_SurvivalLevel * 55.f;
		++m_SurvivalLevel;
		m_Stamina = fminf(100.f, m_Stamina + 20.f);
		SetDialogue("[레벨업] 생존 레벨이 올랐습니다. 정수와 운동 효율이 증가합니다.");
	}
}

void PrototypeWorld::InterruptGuard(int index,float power)
{
    auto& guard=m_Guards[index];
    guard.target=PlayerTarget;
    guard.state=GuardState::Recovering;
    guard.timer=(std::min)(5.f,power*.1f);
    AddCombatExperience(power*.48f);
    SetDialogue("[전투] 명중했습니다. 경비 기계가 잠시 멈춥니다.");
}

void PrototypeWorld::DrawLevelObject(int kind, int index, float elapsedSeconds)
{
    const bool cache=kind==0;
    if(!cache && kind!=1) return;
    if(!cache && m_Loot[index].collected) return;
    const auto* actor=m_SceneGraph.FindActor(cache?m_EquipmentCacheActor:m_LootActors[index]);
    if(!actor || !actor->IsActive()) return;
    float sx,sy;
    WorldToScreen(actor->GetWorldX(),actor->GetWorldY(),&sx,&sy);
    const int art=cache?ItemArt::Cache:ItemArt::Water+int(m_Loot[index].type);
    const float size=WorldContent::GroundItem(art).cellSize;
    if(m_Renderer->HasPhotoAssets()) {
        m_Renderer->DrawGroundShadow(sx,sy,size*.68f,size*.18f,.52f);
        m_Renderer->DrawGroundItem(art,sx,sy);
    } else if(cache) {
        m_Renderer->DrawRect(sx,sy+size*.22f,size*.82f,size*.45f,.13f,.20f,.19f);
        m_Renderer->DrawRect(sx,sy+size*.44f,size*.9f,size*.12f,.20f,.32f,.28f);
        m_Renderer->DrawRect(sx,sy+size*.25f,size*.12f,size*.12f,.84f,.65f,.28f);
    } else {
        static const float colors[][3]={{.22f,.62f,.88f},{.74f,.72f,.24f},{.86f,.24f,.30f},
            {.96f,.52f,.14f},{.55f,.25f,.95f}};
        const auto& rgb=colors[int(m_Loot[index].type)];
        m_Renderer->DrawRect(sx,sy+size*.28f,size*.60f,size*.52f,rgb[0],rgb[1],rgb[2]);
    }
    if(!cache || !m_HasGun) {
        const float x=sx,y=sy+size+6.f+std::sin(elapsedSeconds*2.f)*.7f;
        m_Renderer->DrawDiamond(x,y,7.f,9.f,.08f,.06f,.03f);
        m_Renderer->DrawDiamond(x,y,4.f,6.f,1.f,.82f,.36f);
    }
}

float PrototypeWorld::Noise(int x, int y, int salt) const
{
	unsigned int value = static_cast<unsigned int>(x) * 374761393u + static_cast<unsigned int>(y) * 668265263u + static_cast<unsigned int>(salt) * 1442695041u + m_WorldSeed;
	value = (value ^ (value >> 13)) * 1274126177u;
	value ^= value >> 16;
	return static_cast<float>(value & 0x00ffffffu) / 16777215.f;
}

bool PrototypeWorld::CanTalkToResident(const ResidentNpc& npc,float distance) const
{
    const bool inside=m_Interior.model>=0;
    if(inside!=(npc.interior.model>=0) || npc.floor!=m_PlayerFloor) return false;
    if(inside && (npc.interior.index!=m_Interior.index || npc.interior.facility!=m_Interior.facility)) return false;

    const auto* layout=inside?BuildingInterior::Get(m_Interior.model):nullptr;
    if(inside && !layout) return false;
    const float doorProgress=inside?DoorProgress(m_Interior.facility,m_Interior.index):0.f;
    const int steps=(std::max)(1,int(std::ceil(WorldContent::TilesToMetres(distance)/.10f)));
    for(int i=0;i<=steps;++i) {
        const float t=float(i)/steps;
        const float x=m_PlayerX+(npc.worldX-m_PlayerX)*t, y=m_PlayerY+(npc.worldY-m_PlayerY)*t;
        if(inside) {
            const float z=m_PlayerElevation+(npc.elevation-m_PlayerElevation)*t;
            if(layout->BlocksConversation(InteriorLocalPosition(m_Interior,x,y,z),doorProgress)) return false;
        } else {
            const int tileX=int(std::floor(x+.5f)),tileY=int(std::floor(y+.5f));
            if(std::abs(tileX)>kWorldExtent || std::abs(tileY)>kWorldExtent) return false;
            const int cell=(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent;
            if((m_BuildingFootprints[cell] && BuildingBlocksPoint(x,y,.05f,-1)) ||
               (m_FacilityFootprints[cell] && FacilityBlocksPoint(x,y,.05f,-1))) return false;
        }
    }
    return true;
}

int PrototypeWorld::FindNearbyResident() const
{
    int nearest=-1;
    float nearestDistance=2.6f;
    for(size_t i=0;i<m_Residents.size();++i) {
        const auto& npc=m_Residents[i];
        const auto* actor=m_SceneGraph.FindActor(m_ResidentActors[i]);
        if(!actor || !actor->IsActive()) continue;
        const float distance=hypotf(npc.worldX-m_PlayerX,npc.worldY-m_PlayerY);
        if(distance<nearestDistance && CanTalkToResident(npc,distance)) {
            nearestDistance=distance;
            nearest=int(i);
        }
    }
    return nearest;
}

void PrototypeWorld::WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const
{
    const float localX=worldX-m_CameraX,localY=worldY-m_CameraY;
    *screenX=(localX-localY)*(kTileWidth*0.5f);
    *screenY=((localX+localY)*(kTileHeight*0.5f)-WorldContent::kCameraGroundOffsetPixels);
}

bool PrototypeWorld::IsRoadPaintVisible(const RoadPaintSegment& road) const
{
    float screenX,screenY;
    WorldToScreen(road.x,road.y,&screenX,&screenY);
    // The fixed projection gives both ground axes equal magnitude. Use the
    // full road width and the longest mark, including crossing stop bars.
    const float projectedExtent=road.halfWidth+(road.crossingDirection?.93f:.5f);
    return std::abs(screenX)<=m_WindowWidth*.5f+projectedExtent*WorldContent::kTileHalfWidthPixels &&
        std::abs(screenY)<=m_WindowHeight*.5f+projectedExtent*WorldContent::kTileHalfHeightPixels;
}

Background::AlleySurface::Profile PrototypeWorld::AlleyProfileAt(int cell) const {
    Background::AlleySurface::Profile profile;
    const int depth=m_AlleyDepthCm[cell];
    if(!depth) return profile;
    profile.center=-depth*.01f;
    constexpr int offsets[]={1,kWorldSide,-1,-kWorldSide};
    for(int edge=0;edge<4;++edge) if(m_AlleySurfaceEdges[cell]&(1u<<edge)) {
        const int next=cell+offsets[edge];
        if(m_AlleyDepthCm[next] && (m_AlleySurfaceEdges[next]&(1u<<((edge+2)&3))))
            profile.seams[edge]=-(depth+m_AlleyDepthCm[next])*.005f;
    }
    return profile;
}

float PrototypeWorld::AlleyHeightOffsetAt(float worldX,float worldY) const {
    if(m_AlleySurfaceEdges.empty() || std::abs(worldX)>=kWorldExtent-2 || std::abs(worldY)>=kWorldExtent-2) return 0.f;
    const int x=int(std::floor(worldX+.5f)),y=int(std::floor(worldY+.5f));
    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
    if(!m_AlleyDepthCm[cell]) return 0.f;
    return Background::AlleySurface::HeightOffsetAt(m_AlleySurfaceEdges[cell],AlleyProfileAt(cell),
        (worldX-x)*4.f,(worldY-y)*4.f);
}

float PrototypeWorld::PlayerRenderElevation() const {
    if(m_PlayerUsesBuildingSurface) return m_PlayerElevation;
    return m_BackgroundPilotEnabled && m_Renderer && m_Renderer->HasPhotoAssets() ?
        AlleyHeightOffsetAt(m_PlayerX,m_PlayerY) : 0.f;
}

void PrototypeWorld::ActorWorldToScreen(float worldX,float worldY,float* screenX,float* screenY,bool player) const {
    WorldToScreen(worldX,worldY,screenX,screenY);
    if(player) {
        *screenY+=WorldContent::ProjectedHeight(PlayerRenderElevation());
    } else if(m_BackgroundPilotEnabled && m_Renderer && m_Renderer->HasPhotoAssets()) {
        *screenY+=WorldContent::ProjectedHeight(AlleyHeightOffsetAt(worldX,worldY));
    }
}

ModularBuildings::Visibility PrototypeWorld::BuildingVisibility(int model,int index,bool facility) const
{
    ModularBuildings::Visibility visibility;
    if(m_Interior.model>=0 && m_Interior.facility==facility && m_Interior.index==index) {
        visibility.activeFloor=m_PlayerFloor;
        visibility.hideRoof=true;
    }
    visibility.doorProgress=DoorProgress(facility,index);
    return visibility;
}

void PrototypeWorld::Render(float elapsedSeconds,RenderStageProfile* profile)
{
    using Clock=std::chrono::steady_clock;
    const auto started=profile?Clock::now():Clock::time_point{};
    m_Renderer->SetTerrainCamera(m_CameraX,m_CameraY,kTileHeight*.5f);
    const float entryDistance=m_PlayerMotion==PlayerMotion::Run?.18f:.12f;
    const float entryBlend=(std::min)(1.f,m_PlayerEntryDistance/entryDistance);
    m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,m_PlayerGaitPhase,entryBlend);
    m_Renderer->SetWorldLayout(m_Layout);
    m_Renderer->BeginFrame(elapsedSeconds);
    m_Renderer->SetWorldLight(DayLighting::At(DayLighting::WorldHour(m_WorldSeconds)));
    const auto setupDone=profile?Clock::now():started;
    if(m_Renderer->HasPhotoAssets()) {
        PrepareWorldBackground();
        m_Renderer->SetLandLighting(m_BackgroundPilotEnabled && m_GroundLightingEnabled);
    }
    for(int band=0;!m_Renderer->HasPhotoAssets() && band<8;++band)
    {
        const float y=-m_WindowHeight*.5f+(band+.5f)*m_WindowHeight/8.f;
        const float tint=float(band)/7.f;
        m_Renderer->DrawRect(0.f,y,float(m_WindowWidth),m_WindowHeight/8.f+2.f,
            0.025f+tint*0.025f,0.055f+tint*0.045f,0.072f+tint*0.052f);
    }
    const auto groundStart=profile?Clock::now():setupDone;
    DrawGround(profile?&profile->backgroundDrawMs:nullptr);
    const auto groundDone=profile?Clock::now():groundStart;
    const int centerX=int(floorf(m_CameraX)),centerY=int(floorf(m_CameraY));
    const int radius=VisibleTileRadius();
    constexpr int terrainDecoration=5;
    auto& actors=m_VisibleRenderActors;
    actors.clear();
    actors.reserve(m_Residents.size()+m_Loot.size()+128);
    auto addActor=[&](ActorId id,int kind,int index) {
        const Actor* actor=m_SceneGraph.FindActor(id);
        if(actor && actor->IsActive())
            actors.push_back({actor->GetWorldX(),actor->GetWorldY(),kind,index,actors.size()});
    };
    addActor(m_EquipmentCacheActor,0,0);
    for(int index=0;index<int(m_Loot.size());++index)
        if(!m_Loot[index].collected) addActor(m_LootActors[index],1,index);
    for(int index=0;index<int(m_Residents.size());++index)
        addActor(m_ResidentActors[index],2,index);
    addActor(m_PlayerActor,4,0);
    auto villageMarker=[&](const WalkTile& tile,int kind) {
        if(abs(tile[0]-centerX)<=radius && abs(tile[1]-centerY)<=radius)
            actors.push_back({float(tile[0]),float(tile[1]),kind,0,actors.size()});
    };
    auto trail=[&](const std::vector<WalkTile>& path,int kind) {
        for(size_t i=2;i<path.size();i+=3) villageMarker(path[i],kind);
        if(!path.empty()) villageMarker(path.back(),kind);
    };
    trail(m_FieldPath,7);
    trail(m_WorkshopPath,8);
    villageMarker(m_WaterPoint,6);
    for(int i=0;i<int(m_Guards.size());++i) addActor(m_Guards[i].actor,9,i);
    m_Renderer->ClearActorSightlines();
    const float playerHeight=PlayerRenderElevation();
    auto elevation=[&](const RenderActor& actor) {
        if(actor.kind==2 && m_Residents[actor.index].usesBuildingSurface) return m_Residents[actor.index].elevation;
        return m_BackgroundPilotEnabled && m_Renderer->HasPhotoAssets()?AlleyHeightOffsetAt(actor.x,actor.y):0.f;
    };
    for(const auto& actor:actors) {
        if(actor.kind!=2 && actor.kind!=9) continue;
        float sx,sy; WorldToScreen(actor.x,actor.y,&sx,&sy);
        if(std::abs(sx)>m_WindowWidth*.5f+kActorMargins[0] || std::abs(sy)>m_WindowHeight*.5f+kActorMargins[2]) continue;
        m_Renderer->AddActorSightline({WorldContent::TilesToMetres(actor.x-m_PlayerX),
            WorldContent::TilesToMetres(actor.y-m_PlayerY),elevation(actor)-playerHeight});
    }
    const bool photo=m_Renderer->HasPhotoAssets();
    const bool cacheDecorations=photo && m_BackgroundPreparer!=nullptr;
    if(cacheDecorations && m_TerrainDecorations.empty())
        m_TerrainDecorations.resize(size_t(kWorldSide)*kWorldSide,TerrainDecorationState::Unknown);
    auto propOffset=[&](int x,int y,int salt) {
        return photo?(Noise(x,y,salt)-.5f)*.88f:0.f;
    };
    constexpr int adjacent[][2]={{-1,0},{1,0},{0,-1},{0,1}};
    for(int tileY=centerY-radius;tileY<=centerY+radius;++tileY)
    for(int tileX=centerX-radius;tileX<=centerX+radius;++tileX)
    {
        TerrainDecorationState* cached=nullptr;
        if(cacheDecorations && std::abs(tileX)<=kWorldExtent && std::abs(tileY)<=kWorldExtent)
            cached=&m_TerrainDecorations[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent];
        if(cached && *cached==TerrainDecorationState::Absent) continue;
        const bool present=cached && *cached==TerrainDecorationState::Present;
        const Terrain terrain=present?Terrain::Rubble:GetTerrain(tileX,tileY);
        const bool forest=terrain==Terrain::Forest,rock=terrain==Terrain::Mountain;
        const bool openLot=!present && photo && IsOpenLotGround(tileX,tileY,terrain);
        const bool field=photo && (terrain==Terrain::Field || openLot);
        if(!present && !forest && !rock && !field) {
            if(cached) *cached=TerrainDecorationState::Absent;
            continue;
        }

        const float x=float(tileX)+propOffset(tileX,tileY,857);
        const float y=float(tileY)+propOffset(tileX,tileY,859);
        float sx,sy;
        WorldToScreen(x,y,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*.5f+kActorMargins[0] ||
           sy< -m_WindowHeight*.5f-kActorMargins[1] || sy>m_WindowHeight*.5f+kActorMargins[2]) continue;
        if(present) {
            actors.push_back({x,y,terrainDecoration,0,actors.size()});
            continue;
        }

        const float prominence=Noise(tileX,tileY,310);
        int sameGround=0;
        if(photo) for(const auto& offset:adjacent) {
            const int ax=tileX+offset[0],ay=tileY+offset[1];
            const auto ground=GetTerrain(ax,ay);
            sameGround+=openLot?IsOpenLotGround(ax,ay,ground):ground==terrain;
        }
        const bool coastal=photo && WorldContent::WithinCoast(x,y,26.f,m_Layout);
        const float riverClearance=RiverBankClearance(x,y);
        const bool riverWalk=photo && riverClearance>2.55f && riverClearance<4.f &&
            MonitoringDistrictAt(x,y)>=0;
        const bool reeds=field && riverClearance>1.1f && riverClearance<5.f;
        float threshold=reeds?.86f:coastal?.99f:openLot?.89f:.95f;
        if(forest) threshold=photo?.86f-.034f*sameGround:.74f;
        else if(rock && photo) {
            const float exposed=sinf(tileX*.27f+tileY*.21f)*cosf(tileX*.13f-tileY*.24f);
            threshold=.915f-.017f*sameGround-.045f*exposed+(coastal?.045f:0.f);
        } else if(rock) threshold=.60f;
        if(prominence<=threshold || riverWalk ||
           (photo && (WorldContent::WithinCoast(x,y,field?5.5f:1.4f,m_Layout) || riverClearance<.9f))) {
            if(cached) *cached=TerrainDecorationState::Absent;
            continue;
        }

        bool blocked=false;
        const int clearance=openLot?1:2;
        for(int oy=-clearance;oy<=clearance && !blocked;++oy)
        for(int ox=-clearance;ox<=clearance;++ox)
        {
            const int ax=tileX+ox,ay=tileY+oy;
            if(abs(ax)>=kWorldExtent || abs(ay)>=kWorldExtent) continue;
            const int cell=(ay+kWorldExtent)*kWorldSide+ax+kWorldExtent;
            if(m_FacilityAccess[cell] || m_BuildingAccess[cell] || m_AlleyLinks[cell] ||
               m_RiverRoadLandings[cell] ||
               m_FacilityFootprints[cell] || m_BuildingFootprints[cell] ||
               (abs(ox)<=1 && abs(oy)<=1 && (m_SidewalkTiles[cell] ||
                 m_RoadClasses[cell] || GetTerrain(ax,ay)==Terrain::Bridge)))
            {
                blocked=true;
                break;
            }
        }
        if(photo && !blocked)
        {
            // Allow groves and outcrops, with enough clearance for each
            // silhouette to have its own contact patch.
            const float spacing=rock?1.85f:forest?.92f:.76f;
            for(int oy=-2;oy<=2 && !blocked;++oy)
            for(int ox=-2;ox<=2;++ox)
            {
                const int ax=tileX+ox,ay=tileY+oy;
                const auto ground=GetTerrain(ax,ay);
                if((openLot?!IsOpenLotGround(ax,ay,ground):ground!=terrain) || Noise(ax,ay,310)<=prominence) continue;
                const float dx=float(ax)+propOffset(ax,ay,857)-x;
                const float dy=float(ay)+propOffset(ax,ay,859)-y;
                if(dx*dx+dy*dy<spacing*spacing)
                {
                    blocked=true;
                    break;
                }
            }
        }
        if(cached) *cached=blocked?TerrainDecorationState::Absent:TerrainDecorationState::Present;
        if(!blocked) actors.push_back({x,y,terrainDecoration,0,actors.size()});
    }
    // Preserve equal-depth submission order without allocating a sort buffer.
    std::sort(actors.begin(),actors.end(),[](const RenderActor& a,const RenderActor& b) {
        const float depthA=a.x+a.y,depthB=b.x+b.y;
        return depthA==depthB?a.order<b.order:depthA>depthB;
    });
    size_t nextActor=0;
    const float npcHeight=WorldContent::kNpcScreenHeight;
    auto paintAt=[&](float x,float y,auto draw,bool groundActor=false,bool player=false) {
        float sx,sy;
        if(groundActor) ActorWorldToScreen(x,y,&sx,&sy,player);
        else WorldToScreen(x,y,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*0.5f+kActorMargins[0] ||
           sy< -m_WindowHeight*0.5f-kActorMargins[1] || sy>m_WindowHeight*0.5f+kActorMargins[2]) return;
        m_Renderer->SetObjectScale(sx,sy,1.f);
        m_Renderer->SetDetailedGroundShadows(m_BackgroundPilotEnabled);
        draw(sx,sy);
        m_Renderer->SetDetailedGroundShadows(false);
        m_Renderer->ResetObjectScale();
    };
    // Only the closest outdoor threshold gets a guide, including rear doors in older saves.
    float nearestDoorDistance=8.f*8.f,doorScreenX=0.f,doorScreenY=0.f;
    bool showDoor=false;
    auto considerDoor=[&](int x,int y,int model,int facingX,int facingY) {
        if(m_Interior.model>=0 || std::abs(x-m_PlayerX)>24.f || std::abs(y-m_PlayerY)>24.f) return;
        const auto& entry=ModularBuildings::MainEntry(model);
        auto point=entry.position;
        point.y-=.35f;
        point=ModularBuildings::Rotate(point,facingX,facingY);
        const float wx=x+WorldContent::MetresToTiles(point.x),wy=y+WorldContent::MetresToTiles(point.y);
        const float dx=wx-m_PlayerX,dy=wy-m_PlayerY,distance=dx*dx+dy*dy;
        if(distance>=nearestDoorDistance) return;
        nearestDoorDistance=distance;
        WorldToScreen(wx,wy,&doorScreenX,&doorScreenY);
        doorScreenY+=WorldContent::ProjectedHeight(point.z+entry.height);
        showDoor=true;
    };
    // The camera looks from the negative x+y direction. Process each world
    // diagonal back to front so buildings and actors share the same layers.
    for(int diagonal=radius*2;diagonal>=-radius*2;--diagonal)
    {
        const int firstX=centerX-radius+(std::max)(diagonal,0);
        const int lastX=centerX+radius+(std::min)(diagonal,0);
        for(int tileX=firstX;tileX<=lastX;++tileX)
        {
            const int tileY=centerY+diagonal-(tileX-centerX);
            float sx,sy;
            WorldToScreen(float(tileX),float(tileY),&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+kActorMargins[0] ||
               sy< -m_WindowHeight*0.5f-kActorMargins[1] || sy>m_WindowHeight*0.5f+kActorMargins[2]) continue;
            const int facility=FacilityAt(tileX,tileY);
            if(facility>=0 && IsActorActive(m_FacilityActors[facility]))
            {
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawFacility(facility,x,y);
                    considerDoor(tileX,tileY,ModularBuildings::ForFacility(m_Facilities[facility].type),0,-1);
                });
                continue;
            }
            if(tileX>=-kWorldExtent && tileX<=kWorldExtent &&
               tileY>=-kWorldExtent && tileY<=kWorldExtent &&
               m_FacilityFootprints[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent]) continue;
            const int building=BuildingAt(tileX,tileY);
            if(building>=0)
            {
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawBuilding(tileX,tileY,x,y);
                    const auto& parcel=m_Buildings[building];
                    considerDoor(tileX,tileY,parcel.model,parcel.facingX,parcel.facingY);
                    if(m_Buildings[building].crateCount>0 && m_Renderer->HasPhotoAssets()) {
                        const auto access=GetWorkSite(int(m_Facilities.size())+building).access;
                        float crateX,crateY;
                        WorldToScreen(float(access[0]),float(access[1]),&crateX,&crateY);
                        m_Renderer->DrawGroundItem(ItemArt::Crate,crateX+WorldContent::kPixelsPerMetre*.75f,crateY);
                    }
                });
                continue;
            }
            if(tileX>=-kWorldExtent && tileX<=kWorldExtent &&
               tileY>=-kWorldExtent && tileY<=kWorldExtent &&
               (m_BuildingFootprints[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent] ||
                m_BuildingAccess[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent] ||
                m_FacilityAccess[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent] ||
                m_AlleyLinks[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent] ||
                m_SidewalkTiles[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent])) continue;
            const Terrain terrain=GetTerrain(tileX,tileY);
            const bool blockInterior=abs(tileX)<kWorldExtent && abs(tileY)<kWorldExtent &&
                m_BlockGround[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent];
            if(blockInterior) continue;
            if(terrain==Terrain::Ruin && !IsOpenLotGround(tileX,tileY,terrain))
            {
                const float prominence=Noise(tileX,tileY,390);
                if(prominence>0.35f)
                    paintAt(float(tileX),float(tileY),[&](float x,float y) {
                        DrawUrbanDebris(tileX,tileY,x,y,prominence>0.86f);
                    });
            }
            else if(terrain==Terrain::Rubble && !IsOpenLotGround(tileX,tileY,terrain))
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawStreetProp(tileX,tileY,x,y,elapsedSeconds);
                });
        }
        const float farEdge=float(centerX+centerY+diagonal);
        while(nextActor<actors.size() && actors[nextActor].x+actors[nextActor].y>farEdge-1.f)
        {
            const RenderActor& entry=actors[nextActor++];
            if(entry.x+entry.y>farEdge) continue;
            paintAt(entry.x,entry.y,[&](float sx,float sy) {
                if(entry.kind==9) {
                    // Tracked chassis, sensor housing and articulated strike arm.
                    const float h=npcHeight;
                    const auto& guard=m_Guards[entry.index];
                    m_Renderer->BeginActorDepth(sy,elevation(entry),h);
                    const float suspension=std::sin(guard.treadPhase*6.283185f)*h*.011f;
                    m_Renderer->DrawRect(sx,sy+h*.13f,h*.78f,h*.23f,.16f,.19f,.20f);
                    for(int tread=0;tread<5;++tread)
                        m_Renderer->DrawRect(sx+h*(-.36f+(tread+guard.treadPhase)*.145f),sy+h*.12f,h*.045f,h*.085f,.35f,.39f,.36f);
                    sy+=suspension;
                    m_Renderer->DrawRect(sx,sy+h*.44f,h*.56f,h*.46f,.46f,.51f,.48f);
                    m_Renderer->DrawRect(sx,sy+h*.71f,h*.38f,h*.15f,.14f,.22f,.23f);
                    const float facing=guard.facingRight?1.f:-1.f;
                    const float lift=guard.state==GuardState::Windup?1.f-(std::min)(1.f,guard.timer/1.2f):0.f;
                    m_Renderer->DrawLine(sx+facing*h*.25f,sy+h*.48f,sx+facing*h*.46f,
                        sy+h*(.22f+.61f*lift),h*.055f,.76f,.59f,.28f);
                    const float head=sy+h*.95f;
                    const bool strike=m_Guards[entry.index].state==GuardState::Windup;
                    m_Renderer->DrawDiamond(sx,head,(strike?9.f:7.f),(strike?8.f:5.f),1.f,strike?.15f:.58f,.14f);
                    m_Renderer->EndActorDepth();
                } else if(entry.kind==6) {
                    m_Renderer->DrawRect(sx,sy+9,17,18,.10f,.47f,.55f);
                    m_Renderer->DrawRect(sx,sy+20,21,5,.34f,.86f,.89f);
                    m_Renderer->DrawRect(sx+10,sy+9,7,3,.73f,.80f,.77f);
                } else if(entry.kind==7 || entry.kind==8) {
                    const bool field=entry.kind==7;
                    const float offset=field?-5.f:5.f;
                    m_Renderer->DrawRect(sx+offset,sy+4,2,8,.36f,.29f,.17f);
                    m_Renderer->DrawRect(sx+offset,sy+9,8,4,field?.25f:.96f,field?.83f:.57f,.18f);
                } else if(entry.kind==terrainDecoration)
                    DrawTerrainDecoration(entry.x,entry.y,sx,sy);
                else if(entry.kind==2) {
                    const auto& npc=m_Residents[entry.index];
                    const float z=elevation(entry);
                    if(npc.usesBuildingSurface) sy+=WorldContent::ProjectedHeight(z);
                    if(m_Renderer->HasPlayerAnimation()) {
                        m_Renderer->SetPlayerAnimation(npc.walking?PlayerMotion::Walk:PlayerMotion::Idle,npc.facing,npc.gaitPhase,
                            npc.walking?(std::min)(1.f,npc.stepDistance/.12f):1.f);
                        m_Renderer->DrawPlayerShadow(sx,sy,npcHeight,npc.interior.model<0);
                        m_Renderer->DrawPlayerSprite(sx,sy,npcHeight,z,
                            npc.role==1?.92f:.72f,npc.isLegacy?.68f:.90f,npc.role==2?.94f:.70f);
                        m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,m_PlayerGaitPhase,entryBlend);
                    } else {
                        m_Renderer->BeginActorDepth(sy,z,npcHeight);
                        DrawCharacter(sx,sy,npc.isLegacy,npc.walking,false,npc.gaitPhase);
                        m_Renderer->EndActorDepth();
                    }
                }
                else if(entry.kind==4)
                    DrawCharacter(sx,sy,false,m_PlayerMoving,true);
                else DrawLevelObject(entry.kind,entry.index,elapsedSeconds);
            },entry.kind==4 || entry.kind==9 || (entry.kind==2 && !m_Residents[entry.index].usesBuildingSurface),entry.kind==4);
        }
    }
    m_Renderer->ClearActorSightlines();
    m_Renderer->ResetWorldLight();
    if(showDoor) {
        for(float side:{-1.f,1.f})
            m_Renderer->DrawLine(doorScreenX+side*5,doorScreenY+7,doorScreenX,doorScreenY+2,4,.06f,.12f,.14f);
        for(float side:{-1.f,1.f})
            m_Renderer->DrawLine(doorScreenX+side*5,doorScreenY+7,doorScreenX,doorScreenY+2,2,.56f,.92f,.85f);
    }
    const auto actorsDone=profile?Clock::now():groundDone;
    m_Renderer->EndFrame();
    PrefetchBuildingModels(centerX,centerY,radius);
    if(profile) {
        const auto done=Clock::now();
        using Milliseconds=std::chrono::duration<double,std::milli>;
        profile->setupMs=Milliseconds(setupDone-started).count();
        profile->backgroundPreparationMs=Milliseconds(groundStart-setupDone).count();
        profile->groundMs=Milliseconds(groundDone-groundStart).count()-profile->backgroundDrawMs;
        profile->actorsMs=Milliseconds(actorsDone-groundDone).count();
        profile->frameEndMs=Milliseconds(done-actorsDone).count();
    }
}

float PrototypeWorld::RiverCenterSmooth(float x) const
{
    return WorldContent::RiverCenter(x);
}

float PrototypeWorld::RiverHalfWidthSmooth(float x) const
{
    return WorldContent::RiverHalfWidth(x);
}

float PrototypeWorld::RiverBankClearance(float x,float y) const
{
    if(x<=WorldContent::kRiverMinX || x>=WorldContent::kRiverMaxX) return 1000.f;
    const float delta=y-RiverCenterSmooth(x);
    const float side=delta<0.f?-1.f:1.f;
    const float slope=WorldContent::RiverBankSlope(x,side);
    return (fabsf(delta)-RiverHalfWidthSmooth(x))/sqrtf(1.f+slope*slope);
}

void PrototypeWorld::ReserveRiverRoadEnds()
{
    m_RiverRoadLandings.assign(m_Terrain.size(),0);
    const auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    const auto asphalt=[&](int x,int y) {
        const int cell=index(x,y);
        return m_Terrain[cell]==Terrain::Road && m_RoadClasses[cell]!=0;
    };
    constexpr float landingDepth=3.85f;
    std::vector<std::pair<int,int>> landings;
    for(int x=(std::max)(int(WorldContent::kRiverMinX)+2,-kWorldExtent+16);
        x<(std::min)(int(WorldContent::kRiverMaxX)-2,kWorldExtent-16);++x) {
        const float center=RiverCenterSmooth(float(x));
        for(int y=int(floorf(center))-12;y<=int(ceilf(center))+12;++y) {
            if(!asphalt(x,y) || asphalt(x-1,y)) continue;
            // Retire a complete cross-section so an angled bank cannot
            // leave one lane sticking out past the others.
            constexpr int longestSection=9;
            int breadth=1;
            while(breadth<=longestSection && asphalt(x+breadth,y)) ++breadth;
            if(breadth>longestSection) continue;
            const int axis=x+(breadth-1)/2;
            const float clearance=RiverBankClearance(float(axis),float(y));
            if(clearance<=0.f || clearance>=landingDepth) continue;
            const int inward=y<RiverCenterSmooth(float(axis))?-1:1;
            // Banks mainly run east-west. Only retire road tips with a dry
            // north-south approach, keeping streets that track along the river.
            int approach=0;
            while(approach<12 && asphalt(axis,y+inward*(approach+1))) ++approach;
            if(approach<4) continue;
            const int roadBreadth=int(m_RoadClasses[index(axis,y)])*2+1;
            if(breadth>roadBreadth+2) continue;
            bool reserved=false;
            for(int dx=0;dx<breadth;++dx) {
                if(!IsRiverWater(float(x+dx),float(y)) &&
                    !WorldContent::WithinCoast(float(x+dx),float(y),5.f,m_Layout)) continue;
                reserved=true;
                break;
            }
            for(int oy=-8;oy<=8 && !reserved;++oy) for(int nx=x-8;nx<x+breadth+8;++nx) {
                const int nearby=index(nx,y+oy);
                if(m_Terrain[nearby]==Terrain::Bridge || m_RailTiles[nearby]) {
                    reserved=true;
                    break;
                }
            }
            if(!reserved) for(int dx=0;dx<breadth;++dx) landings.emplace_back(x+dx,y);
        }
    }
    // Keep the former right-of-way protected from parcel foundations.
    for(const auto& landing:landings) {
        const int cell=index(landing.first,landing.second);
        m_RiverRoadLandings[cell]=1;
        m_Terrain[cell]=GetBaseTerrain(landing.first,landing.second);
        m_RoadClasses[cell]=0;
        m_ProtectedRoads[cell]=0;
    }
}

bool PrototypeWorld::IsRiverWater(float x,float y) const
{
    return x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
        fabsf(y-RiverCenterSmooth(x))<RiverHalfWidthSmooth(x);
}

float PrototypeWorld::RiverCenterAt(int x) const
{
    return RiverCenterSmooth(float(x));
}

float PrototypeWorld::RiverHalfWidthAt(int x) const
{
    return RiverHalfWidthSmooth(float(x));
}

PrototypeWorld::Terrain PrototypeWorld::GetBaseTerrain(int x, int y) const
{
    // Geography is resolved before any road, rail or parcel is laid down.
    const float river=RiverCenterAt(x),riverDistance=fabsf(y-river);
    const float riverWidth=RiverHalfWidthAt(x);
    if(x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX && riverDistance<riverWidth)
        return Terrain::Water;
    if(WorldContent::WithinCoast(float(x),float(y),0.f,m_Layout)) return Terrain::Water;
    // Riparian ground remains unbuilt even where it cuts through a city.
    if(x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX && riverDistance<riverWidth+3.5f)
        return Terrain::Field;
    // Keep beach ground clear of dense vegetation, with the city set farther back.
    if(WorldContent::WithinCoast(float(x),float(y),6.f,m_Layout)) return Terrain::Field;
    if(!WorldContent::WithinCoastalSetback(float(x),float(y),0.f,m_Layout))
    {
        for(int cityIndex=0;cityIndex<int(m_Cities.size());++cityIndex)
        {
            if(!WorldContent::CityContains(cityIndex,float(x),float(y),m_Layout) ||
               WorldContent::UrbanFootprintClearance(cityIndex,float(x),float(y),m_Layout)<0.f) continue;
            const City& city=m_Cities[cityIndex];
            const int dx=x-city.x,dy=y-city.y;
            const float radial=hypotf(float(dx),float(dy))/float(city.radius);
            const float blocks=Noise(x/9,y/9,81)*0.62f+Noise(x,y,91)*0.38f;
            const float threshold=0.40f+radial*0.17f+(cityIndex==0?-0.03f:0.f);
            return blocks>threshold?Terrain::Ruin:Terrain::Rubble;
        }
    }
    const float ridge=Noise(x/32,y/32,277)*0.65f+Noise(x/9,y/9,279)*0.35f;
    if((x>150 && y<120 && ridge>0.50f) ||
       (x>380 && y>100 && ridge>0.67f) ||
       (y<-325 && ridge>0.61f))
        return Terrain::Mountain;
    if(x<80 && y>100)
        return Noise(x/13,y/13,171)>0.37f?Terrain::Field:Terrain::Forest;
    if(Noise(x/17,y/17,173)>0.38f) return Terrain::Forest;
    return Terrain::Field;
}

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

PrototypeWorld::InteriorTarget PrototypeWorld::FindInteriorEntrance(bool includeApproach) const
{
    InteriorTarget nearest;
    if(m_BuildingCenters.empty() || m_FacilityCenters.empty()) return nearest;

    float best=includeApproach?kDoorApproachDepth:kDoorReach;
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

PrototypeWorld::InteriorTarget PrototypeWorld::FindResidentEntrance(const ResidentNpc& npc) const
{
    if(npc.interior.model>=0) return npc.interior;
    InteriorTarget nearest;
    float best=kDoorApproachDepth;
    for(const auto& entry:m_InteriorDoors) {
        const auto& state=entry.second;
        if(state.progress<=0.f) continue;
        const auto& target=state.target;
        const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
        const auto& door=ModularBuildings::MainEntry(target.model);
        const float frontage=door.position.y-local.y;
        if(frontage<-.02f || frontage>=best ||
            std::abs(local.x-door.position.x)>door.width*.5f+.30f) continue;
        best=frontage;
        nearest=target;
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

bool PrototypeWorld::DoorSweepBlocked(const InteriorTarget& target,float from,float to) const
{
    const auto wouldTouch=[&](float x,float y,float elevation) {
        const auto feet=InteriorLocalPosition(target,x,y,elevation);
        return BuildingDoors::Sweeps(target.model,feet,from,to);
    };
    if(wouldTouch(m_PlayerX,m_PlayerY,m_PlayerElevation)) return true;
    return std::any_of(m_Residents.begin(),m_Residents.end(),[&](const ResidentNpc& npc) {
        return wouldTouch(npc.worldX,npc.worldY,npc.elevation);
    });
}

void PrototypeWorld::AdvanceDoors(float deltaTime)
{
    if(deltaTime<=0.f) return;
    const float step=deltaTime/kDoorMotionSeconds;
    for(auto it=m_InteriorDoors.begin();it!=m_InteriorDoors.end();) {
        auto& door=it->second;
        const float next=door.opening?(std::min)(1.f,door.progress+step):(std::max)(0.f,door.progress-step);
        if(next!=door.progress) {
            if(!DoorSweepBlocked(door.target,door.progress,next)) door.progress=next;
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
            const float progress=DoorProgress(target.facility,target.index);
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
    if(location.interior.model!=m_Interior.model) m_BagSiteCheckTimer=0.f;
    m_PlayerX=location.x;
    m_PlayerY=location.y;
    m_PlayerElevation=location.elevation;
    m_PlayerFloor=location.floor;
    m_PlayerUsesBuildingSurface=location.usesBuildingSurface;
    m_Interior=location.interior;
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

std::wstring PrototypeWorld::GetInteractionPrompt() const
{
    if(NearWaterPoint()) return m_WaterInspected?L"급수 F 마시기 · Enter 펌프":L"식수 탱크 · F 마시기";
    const auto target=FindInteriorEntrance();
    const auto* door=BuildingDoors::Get(target.model);
    const bool nearbyResident=FindNearbyResident()>=0;
    if(!door || door->leaves.empty()) return nearbyResident?L"E 주민과 대화":L"";
    std::wstring prompt=IsInteriorDoorOpen(target.facility,target.index)?L"E 문 닫기":L"E 문 열기";
    if(nearbyResident) prompt+=L" · Shift+E 주민과 대화";
    return prompt;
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

void PrototypeWorld::InitializeBackgroundPilot() {
    m_BackgroundCrossings.assign(size_t(kWorldSide)*kWorldSide,0);
    for(const auto& paint:m_RoadPaintSegments) if(paint.crossingDirection) {
        // Reserve both approaches and the full width of the crossing and stop lines.
        const float rx=paint.alongX?.93f:paint.halfWidth+1.f;
        const float ry=paint.alongX?paint.halfWidth+1.f:.93f;
        const int x0=(std::max)(-kWorldExtent,int(floorf(paint.x-rx+.5f))),x1=(std::min)(kWorldExtent,int(floorf(paint.x+rx+.5f)));
        const int y0=(std::max)(-kWorldExtent,int(floorf(paint.y-ry+.5f))),y1=(std::min)(kWorldExtent,int(floorf(paint.y+ry+.5f)));
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x)
            m_BackgroundCrossings[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]=1;
    }

    // Select one existing junction, without changing topology, starts, buildings
    // or restoration data. Connected junction cells identify its full interior.
    m_BackgroundPilotHalfX=m_BackgroundPilotHalfY=0;
    const int searchRadius=64;
    std::vector<unsigned char> visited(size_t(kWorldSide)*kWorldSide,0);
    float best=1e30f;
    const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    for(int y=m_StartY-searchRadius;y<=m_StartY+searchRadius;++y)
        for(int x=m_StartX-searchRadius;x<=m_StartX+searchRadius;++x) {
            if(abs(x)>=kWorldExtent-2 || abs(y)>=kWorldExtent-2) continue;
            const int index=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(visited[index] || !m_JunctionTiles[index] || GetTerrain(x,y)!=Terrain::Road) continue;
            std::vector<std::pair<int,int>> cells={{x,y}};visited[index]=1;
            int minX=x,maxX=x,minY=y,maxY=y;
            for(size_t head=0;head<cells.size();++head) {
                const auto cell=cells[head];
                minX=(std::min)(minX,cell.first);maxX=(std::max)(maxX,cell.first);
                minY=(std::min)(minY,cell.second);maxY=(std::max)(maxY,cell.second);
                for(int edge=0;edge<4;++edge) {
                    const int nx=cell.first+dx[edge],ny=cell.second+dy[edge];
                    if(abs(nx)>=kWorldExtent-2 || abs(ny)>=kWorldExtent-2) continue;
                    const int next=(ny+kWorldExtent)*kWorldSide+nx+kWorldExtent;
                    if(!visited[next] && m_JunctionTiles[next] && GetTerrain(nx,ny)==Terrain::Road) {
                        visited[next]=1;cells.push_back({nx,ny});
                    }
                }
            }
            if(maxX-minX>18 || maxY-minY>18) continue;
            const int cx=(minX+maxX)/2,cy=(minY+maxY)/2;
            const float score=float((cx-m_StartX)*(cx-m_StartX)+(cy-m_StartY)*(cy-m_StartY));
            if(score>=best) continue;
            best=score;m_BackgroundPilotX=cx;m_BackgroundPilotY=cy;
            m_BackgroundPilotHalfX=(std::min)(13,(maxX-minX+1)/2+8);
            m_BackgroundPilotHalfY=(std::min)(13,(maxY-minY+1)/2+8);
        }
    if(m_BackgroundPilotHalfX==0) return;
    const int width=m_BackgroundPilotHalfX*2+1,height=m_BackgroundPilotHalfY*2+1;
    std::cout<<"[Background junction] "<<m_BackgroundPilotX<<","<<m_BackgroundPilotY
             <<" | "<<width*4<<" x "<<height*4<<" m\n";
}

bool PrototypeWorld::IsBackgroundPilot(int x,int y) const {
    return m_BackgroundPilotEnabled && m_BackgroundPilotHalfX>0 &&
        abs(x-m_BackgroundPilotX)<=m_BackgroundPilotHalfX &&
        abs(y-m_BackgroundPilotY)<=m_BackgroundPilotHalfY;
}

void PrototypeWorld::InitializeBlockGround() {
    m_BlockGround.assign(m_Terrain.size(),0);
    auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    auto isAccess=[&](int cell) {return m_BuildingAccess[cell] || m_FacilityAccess[cell];};
    auto servesFrontage=[&](int x,int y,int apron) {
        for(int oy=-apron;oy<=apron;++oy) for(int ox=-apron;ox<=apron;++ox) {
            const int nearby=index(x+ox,y+oy);
            if(m_BuildingFootprints[nearby] || m_FacilityFootprints[nearby] ||
               isAccess(nearby) || m_SidewalkTiles[nearby]) return true;
        }
        return false;
    };
    constexpr int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    const float clearingPhase=float(m_WorldSeed&1023u)*(.006135923f);
    std::vector<int> cells;
    auto visit=[&](int x,int y) {
        if(abs(x)>=kWorldExtent-2 || abs(y)>=kWorldExtent-2) return;
        const int cell=index(x,y);
        const auto ground=m_Terrain[cell];
        if(m_BlockGround[cell] || (ground!=Terrain::Ruin && ground!=Terrain::Rubble)) return;
        const int district=MonitoringDistrictAt(float(x),float(y));
        const bool outskirts=district>=0 &&
            WorldContent::UrbanFootprintClearance(MonitoringCityForDistrict(district),float(x),float(y),m_Layout)<12.f;
        const float clearing=sinf(x*.093f+y*.064f+clearingPhase)+
            .62f*sinf(x*.155f-y*.086f-clearingPhase);
        // Keep the paved urban edge close to actual buildings and entrances.
        const bool coastal=WorldContent::WithinCoastalSetback(float(x),float(y),kCoastalYardMargin,m_Layout);
        const bool riverside=RiverBankClearance(float(x),float(y))<kRiverYardMargin;
        if((outskirts || coastal || riverside || clearing>.24f) && !servesFrontage(x,y,clearing<.46f?2:1)) return;
        m_BlockGround[cell]=1;
        cells.push_back(cell);
    };
    // Seed occupied blocks and stop at roads, rail, water and natural ground.
    for(const auto& parcel:m_Buildings) visit(parcel.x,parcel.y);
    for(const auto& site:m_Facilities) visit(site.x,site.y);
    for(size_t cursor=0;cursor<cells.size();++cursor) {
        const int x=cells[cursor]%kWorldSide-kWorldExtent,y=cells[cursor]/kWorldSide-kWorldExtent;
        for(int edge=0;edge<4;++edge) visit(x+dx[edge],y+dy[edge]);
    }
    // Do not leave a single square of exposed ground enclosed on every side
    // by the same paved yard. The larger clearings remain open.
    std::vector<int> enclosedLots;
    for(int y=-kWorldExtent+3;y<kWorldExtent-3;++y)
        for(int x=-kWorldExtent+3;x<kWorldExtent-3;++x) {
            const int cell=index(x,y);
            if(m_BlockGround[cell] || !m_BlockGround[cell-1] || !m_BlockGround[cell+1] ||
               !m_BlockGround[cell-kWorldSide] || !m_BlockGround[cell+kWorldSide]) continue;
            const auto terrain=m_Terrain[cell];
            if(terrain==Terrain::Ruin || terrain==Terrain::Rubble) enclosedLots.push_back(cell);
        }
    for(int cell:enclosedLots) m_BlockGround[cell]=1;
}

void PrototypeWorld::InitializeBlockAlleys() {
    using namespace Background::BlockAlleys;
    std::vector<unsigned char> eligible(m_Terrain.size(),0);
    for(int y=-kWorldExtent+3;y<kWorldExtent-3;++y) for(int x=-kWorldExtent+3;x<kWorldExtent-3;++x) {
        const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
        const auto terrain=m_Terrain[cell];
        if((terrain!=Terrain::Ruin && terrain!=Terrain::Rubble) || m_BuildingFootprints[cell] ||
           m_FacilityFootprints[cell] || m_SidewalkTiles[cell] || m_BackgroundCrossings[cell] ||
           m_RailTiles[cell]) continue;
        eligible[cell]=WalkableLot;
        if(m_BuildingAccess[cell] || m_FacilityAccess[cell]) eligible[cell]|=ReadyPath;
        else if(IsOpenLotGround(x,y,terrain) &&
            !WorldContent::WithinCoastalSetback(float(x),float(y),kCoastalYardMargin,m_Layout) &&
            RiverBankClearance(float(x),float(y))>=kRiverYardMargin) {
            const int district=MonitoringDistrictAt(float(x),float(y));
            if(district>=0 && WorldContent::UrbanFootprintClearance(MonitoringCityForDistrict(district),float(x),float(y),m_Layout)>=4.f)
                eligible[cell]|=OpenGround;
        }
    }
    m_AlleyLinks=Background::ConnectBlockAlleys(kWorldSide,eligible);
    for(size_t cell=0;cell<eligible.size();++cell)
        if((eligible[cell]&OpenGround) || m_AlleyLinks[cell]) m_BlockGround[cell]=1;
    // Placed street decorations previously belonged to the finished blocks.
    // Clear their placement mask too, so the empty pavement is traversable.
    std::vector<unsigned char>().swap(m_StreetPropTiles);
}

void PrototypeWorld::InitializeAlleySurfaces() {
    const auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    constexpr int offsets[]={1,kWorldSide,-1,-kWorldSide};
    std::vector<unsigned char> doors(m_Terrain.size(),0);
    for(const auto& parcel:m_Buildings) {
        const int side=parcel.facingX>0?0:parcel.facingY>0?1:parcel.facingX<0?2:3;
        doors[index(parcel.x,parcel.y)]|=1u<<side;
    }
    for(const auto& site:m_Facilities) {
        const auto access=WorldContent::FacilityAccessOffset(site.type);
        const int x=site.x+access.x,y=site.y+access.y+1;
        if(std::abs(x)<=kWorldExtent && std::abs(y)<=kWorldExtent) doors[index(x,y)]|=8u;
    }

    const auto approach=[&](int cell) {return m_BuildingAccess[cell] || m_FacilityAccess[cell];};
    const auto pedestrianRoad=[&](int cell) {
        return m_Terrain[cell]==Terrain::Road && !m_RoadClasses[cell] && !m_RailTiles[cell];
    };
    const auto motorRoad=[&](int cell) {
        return (m_Terrain[cell]==Terrain::Road || m_Terrain[cell]==Terrain::Bridge) &&
            m_RoadClasses[cell] && !m_BridgeApproachPaving[cell];
    };
    m_AlleySurfaceEdges=m_AlleyLinks;
    m_AlleyDepthCm.assign(m_Terrain.size(),0);
    constexpr int maximumDepth=int(Background::AlleySurface::MaximumDepth*100.f+.5f);
    std::vector<int> paths,queue;
    for(int y=-kWorldExtent+3;y<kWorldExtent-3;++y) for(int x=-kWorldExtent+3;x<kWorldExtent-3;++x) {
        const int cell=index(x,y);
        if(motorRoad(cell) || m_Terrain[cell]==Terrain::Bridge) continue;
        const bool entrance=approach(cell) || pedestrianRoad(cell) || doors[cell];
        if(!entrance && !m_AlleySurfaceEdges[cell]) continue;
        bool atStreet=false;
        for(int edge=0;edge<4;++edge) {
            const int next=cell+offsets[edge];
            const bool road=motorRoad(next);
            atStreet=atStreet || road;
            if(!entrance) continue;
            const bool joins=doors[cell]?(doors[cell]&(1u<<edge)) && approach(next):
                road || approach(next) || pedestrianRoad(next) || (doors[next]&(1u<<((edge+2)&3)));
            if(joins) m_AlleySurfaceEdges[cell]|=1u<<edge;
        }
        if(!m_AlleySurfaceEdges[cell]) continue;
        const bool flush=atStreet || doors[cell] || m_SidewalkTiles[cell] || m_BackgroundCrossings[cell] ||
            m_BuildingFootprints[cell] || m_FacilityFootprints[cell];
        m_AlleyDepthCm[cell]=flush?0:maximumDepth;
        paths.push_back(cell);
    }
    // Street and door mouths stay flush. Lower the tread gradually away from
    // those fixed endpoints so ramps and their shared seams stay continuous.
    for(int cell:paths) {
        for(int edge=0;edge<4;++edge) if(m_AlleySurfaceEdges[cell]&(1u<<edge)) {
            const int next=cell+offsets[edge];
            if(!(m_AlleySurfaceEdges[next]&(1u<<((edge+2)&3)))) m_AlleyDepthCm[cell]=0;
        }
        if(!m_AlleyDepthCm[cell]) queue.push_back(cell);
    }
    for(size_t head=0;head<queue.size();++head) {
        const int cell=queue[head];
        const int depth=m_AlleyDepthCm[cell];
        const int nextDepth=depth+(depth?14:8);
        for(int edge=0;edge<4;++edge) if(m_AlleySurfaceEdges[cell]&(1u<<edge)) {
            const int next=cell+offsets[edge];
            if(!(m_AlleySurfaceEdges[next]&(1u<<((edge+2)&3))) || m_AlleyDepthCm[next]<=nextDepth) continue;
            m_AlleyDepthCm[next]=static_cast<unsigned char>(nextDepth);
            queue.push_back(next);
        }
    }
}

bool PrototypeWorld::IsOpenLotGround(int x,int y,Terrain terrain) const {
    if((terrain!=Terrain::Ruin && terrain!=Terrain::Rubble) ||
       std::abs(x)>kWorldExtent || std::abs(y)>kWorldExtent) return false;
    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
    return !m_BlockGround[cell] && !m_BuildingFootprints[cell] && !m_FacilityFootprints[cell] &&
        !m_BuildingAccess[cell] && !m_FacilityAccess[cell] && !m_SidewalkTiles[cell];
}

bool PrototypeWorld::BridgeApproachPavingAt(int x,int y) const {
    return abs(x)<=kWorldExtent && abs(y)<=kWorldExtent &&
        m_BridgeApproachPaving[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
}

void PrototypeWorld::FocusBackgroundPilot() {
    if(m_BackgroundPilotHalfX==0 || !CanWalk(float(m_BackgroundPilotX),float(m_BackgroundPilotY))) return;
    m_Interior={};
    m_PlayerFloor=0;
    m_PlayerElevation=0.f;
    m_PlayerUsesBuildingSurface=false;
    m_PlayerX=m_CameraX=float(m_BackgroundPilotX);
    m_PlayerY=m_CameraY=float(m_BackgroundPilotY);
    SyncSceneActors();
    m_SceneGraph.Cull(m_CameraX,m_CameraY,kChunkTileSize,ActiveChunkRadius());
}

void PrototypeWorld::PrepareWorldBackground() {
    auto* preparer=m_BackgroundPreparer.get();
    // Camera easing or staggered key changes can nudge one axis across a grid
    // line for a single frame. The mesh already extends past the view bounds.
    const auto sceneOrigin=[preparer](float camera,int current) {
        if(preparer && camera>=current-kBackgroundBoundaryMargin && camera<current+4.f+kBackgroundBoundaryMargin)
            return current;
        return int(std::floor(camera/4))*4;
    };
    BackgroundRequest request{
        sceneOrigin(m_CameraX,m_BackgroundCenterX),sceneOrigin(m_CameraY,m_BackgroundCenterY),VisibleTileRadius()+6,
        m_WindowWidth,m_WindowHeight,m_BackgroundPilotEnabled,m_BackgroundReferenceLook,2166136261u,{}};
    auto addSource=[&](int x,int y,int radius,WorldContent::DevelopmentStage stage) {
        request.sources.push_back({x,y,radius,stage});
        for(unsigned value:{unsigned(x),unsigned(y),unsigned(radius),unsigned(stage)}) {
            request.stageHash^=value;
            request.stageHash*=16777619u;
        }
    };
    for(const auto& site:m_Facilities)
        if(site.developmentStage!=WorldContent::DevelopmentStage::Ruined)
            addSource(site.x,site.y,WorldContent::FacilityParcelRadius(site.type)+4,site.developmentStage);
    for(const auto& parcel:m_Buildings)
        if(parcel.developmentStage!=WorldContent::DevelopmentStage::Ruined)
            addSource(parcel.x,parcel.y,4,parcel.developmentStage);
    request.stageHash^=request.detailedGround?0x91b753u:0u;
    request.stageHash^=request.referenceLook?0xad4c21u:0u;

    const bool changed=request.originX!=m_BackgroundCenterX || request.originY!=m_BackgroundCenterY ||
        request.radius!=m_BackgroundRadius || request.stageHash!=m_BackgroundStageHash;
    const bool stagedMatch=preparer && preparer->staged && preparer->stagedRequest.SameScene(request);
    if(preparer && !stagedMatch && preparer->Ready()) {
        const bool pendingMatch=preparer->pendingRequest.SameScene(request);
        if(preparer->pendingRequest.SameSettings(request) && pendingMatch==changed) {
            auto prepared=preparer->future.get();
            m_Renderer->StageWorldBackground(std::move(prepared.mesh));
            preparer->stagedRequest=std::move(preparer->pendingRequest);
            preparer->stagedOccluders=std::move(prepared.occluders);
            preparer->staged=true;
        } else {
            preparer->future={};
        }
    }

    const bool hasRequestedMesh=preparer && preparer->staged && preparer->stagedRequest.SameScene(request);
    if(preparer && preparer->staged && (!changed || hasRequestedMesh))
        m_Renderer->AdvanceWorldBackgroundUpload();

    if(changed) {
        // The active mesh was built with 190 px of horizontal and 180 px of
        // vertical padding. Keep part of that padding for raised geometry.
        const float dx=m_CameraX-m_BackgroundCenterX,dy=m_CameraY-m_BackgroundCenterY;
        const bool withinActiveMesh=preparer && preparer->enabled && request.radius==m_BackgroundRadius &&
            request.stageHash==m_BackgroundStageHash &&
            std::abs(dx-dy)*WorldContent::kTileHalfWidthPixels<=150.f*WorldContent::kGameplayZoom &&
            std::abs(dx+dy)*kTileHeight*.5f<=140.f*WorldContent::kGameplayZoom;
        if(withinActiveMesh && !(hasRequestedMesh && m_Renderer->IsWorldBackgroundUploadReady())) {
            if(!hasRequestedMesh) QueueBackgroundPreparation(std::move(request));
            return;
        }

        if(hasRequestedMesh) {
            m_Renderer->CommitWorldBackground(request.originX*4.f,request.originY*4.f);
            m_BackgroundOccluders=std::move(preparer->stagedOccluders);
            preparer->staged=false;
        } else {
            auto prepared=BuildBackground(request);
            m_BackgroundOccluders=std::move(prepared.occluders);
            if(preparer) {
                m_Renderer->UploadWorldBackground(std::move(prepared.mesh),request.originX*4.f,request.originY*4.f);
                preparer->staged=false;
                preparer->stagedOccluders.clear();
            } else {
                m_BackgroundMesh=std::move(prepared.mesh);
                m_Renderer->UploadWorldBackground(m_BackgroundMesh,request.originX*4.f,request.originY*4.f);
            }
        }
        m_BackgroundCenterX=request.originX;
        m_BackgroundCenterY=request.originY;
        m_BackgroundRadius=request.radius;
        m_BackgroundStageHash=request.stageHash;
    }
    if(preparer) PrefetchBackground(std::move(request));
}

void PrototypeWorld::PrefetchBackground(BackgroundRequest request) {
    // Use the same camera follow velocity as Update. Keep the active scene in
    // use until the exact next origin is requested by the moving camera.
    const float speedX=(m_PlayerX-m_CameraX)*5.f,speedY=(m_PlayerY-m_CameraY)*5.f;
    auto crossingTime=[](float camera,float velocity,int origin) {
        if(std::abs(velocity)<.10f) return (std::numeric_limits<float>::max)();
        const float boundary=velocity>0?origin+4.f+kBackgroundBoundaryMargin:origin-kBackgroundBoundaryMargin;
        return (boundary-camera)/velocity;
    };
    const float timeX=crossingTime(m_CameraX,speedX,request.originX);
    const float timeY=crossingTime(m_CameraY,speedY,request.originY);
    const float crossing=(std::min)(timeX,timeY);
    if(crossing>.65f) return;
    constexpr float simultaneous=.001f;
    if(timeX<=crossing+simultaneous) request.originX+=speedX>0?4:-4;
    if(timeY<=crossing+simultaneous) request.originY+=speedY>0?4:-4;

    QueueBackgroundPreparation(std::move(request));
}

void PrototypeWorld::QueueBackgroundPreparation(BackgroundRequest request) {
    auto& preparer=*m_BackgroundPreparer;
    if(!preparer.enabled || preparer.future.valid() ||
        (preparer.staged && preparer.stagedRequest.SameScene(request))) return;
    try {
        auto next=std::async(std::launch::async,[this,request] {
            struct RestorePriority {
                int original=GetThreadPriority(GetCurrentThread());
                ~RestorePriority() {
                    if(original!=THREAD_PRIORITY_ERROR_RETURN) SetThreadPriority(GetCurrentThread(),original);
                }
            } priority;
            if(priority.original!=THREAD_PRIORITY_ERROR_RETURN)
                SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            auto prepared=BuildBackground(request);
            Background::BackgroundRenderer::ValidateMesh(prepared.mesh);
            return prepared;
        });
        preparer.pendingRequest=std::move(request);
        preparer.future=std::move(next);
    } catch(const std::system_error&) {
        preparer.enabled=false;
    }
}

PrototypeWorld::PreparedBackground PrototypeWorld::BuildBackground(const BackgroundRequest& request) const {
    // Topology and geometry metadata are fixed after world generation.
    // The caller captures the current development stages and all render settings.
    const int originX=request.originX,originY=request.originY,radius=request.radius;
    const bool detailedGround=request.detailedGround;
    const auto& sources=request.sources;
    const auto withinPilot=[&](int x,int y) {
        return m_BackgroundPilotHalfX>0 && abs(x-m_BackgroundPilotX)<=m_BackgroundPilotHalfX &&
            abs(y-m_BackgroundPilotY)<=m_BackgroundPilotHalfY;
    };
    PreparedBackground result;
    auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    auto isAccess=[&](int cell) {return m_BuildingAccess[cell] || m_FacilityAccess[cell];};
    auto isMotorRoad=[&](int cell,Terrain ground) {
        return (ground==Terrain::Road || ground==Terrain::Bridge) &&
            m_RoadClasses[cell]>0 && !m_BridgeApproachPaving[cell];
    };
    std::vector<Background::WorldTile> tiles;
    constexpr int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    for(int y=originY-radius;y<=originY+radius;y++) for(int x=originX-radius;x<=originX+radius;x++) {
        if(abs(x)>=kWorldExtent-2 || abs(y)>=kWorldExtent-2) continue;
        const float px=((x-originX)-(y-originY))*WorldContent::kTileHalfWidthPixels;
        const float py=((x-originX)+(y-originY))*kTileHeight*.5f-WorldContent::kCameraGroundOffsetPixels;
        if(std::abs(px)>request.width*.5f+190.f*WorldContent::kGameplayZoom ||
           std::abs(py)>request.height*.5f+180.f*WorldContent::kGameplayZoom) continue;
        const int cell=index(x,y);const auto terrain=GetTerrain(x,y);
        // Smooth decks are appended as spans. Small vehicle crossings
        // without a span use the same tile road builder as the approach.
        if(terrain==Terrain::Bridge && (m_BridgeRunTiles[cell] || !m_RoadClasses[cell])) continue;
        const bool road=isMotorRoad(cell,terrain);
        const bool shortcut=m_AlleyLinks[cell]!=0;
        const bool pavedRoute=terrain==Terrain::Road || m_SidewalkTiles[cell] || isAccess(cell) || shortcut;
        const bool parcelGround=(terrain==Terrain::Ruin || terrain==Terrain::Rubble) && !IsOpenLotGround(x,y,terrain);
        if(!road && !pavedRoute && !parcelGround && !m_RiverRoadLandings[cell]) continue;
        const unsigned alleyEdges=detailedGround && !road?m_AlleySurfaceEdges[cell]:0u;
        const bool alley=alleyEdges!=0;
        unsigned edges=0;
        bool besideEntrance=false,besideWater=false;
        for(int e=0;e<4;++e) {
            const int nx=x+dx[e],ny=y+dy[e],next=index(nx,ny);
            const auto neighbor=GetTerrain(nx,ny);
            if(isMotorRoad(next,neighbor)) edges|=1u<<e;
            besideWater=besideWater || neighbor==Terrain::Water;
            besideEntrance=besideEntrance || isAccess(next);
        }
        const bool riverLanding=m_RiverRoadLandings[cell] && edges!=0;
        const bool crossing=detailedGround && (m_BackgroundCrossings[cell] || isAccess(cell) || (!road && besideEntrance));
        const bool walk=!road && (detailedGround ?
            m_SidewalkTiles[cell] || riverLanding || (parcelGround && edges!=0) || (terrain==Terrain::Road && !alley) :
            pavedRoute || parcelGround);
        const bool occupied=m_BuildingFootprints[cell] || m_FacilityFootprints[cell];
        if(parcelGround && besideWater && !pavedRoute && !besideEntrance && !occupied && edges==0) continue;
        const bool blockFloor=detailedGround && !road && parcelGround;
        if(!road && !walk && !alley && !blockFloor) continue;
        auto stage=WorldContent::DevelopmentStage::Ruined;
        for(const auto& source:sources) if(abs(x-source.x)<=source.radius && abs(y-source.y)<=source.radius && int(source.stage)>int(stage)) stage=source.stage;
        const bool junction=m_JunctionTiles[cell]!=0;
        bool alongX=false;
        if(detailedGround && road && !junction && !crossing && edges!=15u) {
            // Infer the direction from both runs through the full road footprint.
            auto run=[&](int vx,int vy) {
                int length=0;
                for(int side:{-1,1}) for(int step=1;step<=16;step++) {
                    const int tx=x+side*vx*step,ty=y+side*vy*step;
                    if(abs(tx)>=kWorldExtent || abs(ty)>=kWorldExtent) break;
                    const int next=(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent;
                    const auto ground=GetTerrain(tx,ty);
                    if(!isMotorRoad(next,ground)) break;
                    ++length;
                }
                return length;
            };
            alongX=run(1,0)>run(0,1);
        }
        // Optional comparison lighting and finish belong to this render tile only.
        const bool referenceLook=request.referenceLook && detailedGround && withinPilot(x,y);
        const auto visualStage=referenceLook?WorldContent::DevelopmentStage::Advanced:stage;
        float bankFadeStart=0.f,bankFadeEnd=0.f;
        if(!road && !alley && !occupied && !crossing) {
            if(riverLanding) {
                bankFadeStart=2.5f;
                bankFadeEnd=3.6f;
            } else if(blockFloor && edges==0 && !m_SidewalkTiles[cell] &&
                RiverBankClearance(float(x),float(y))<kRiverYardMargin+1.f) {
                bankFadeStart=4.4f;
                bankFadeEnd=kRiverYardMargin;
            }
        }
        tiles.push_back({x,y,road,walk,false,junction,edges,visualStage,
            detailedGround,edges,crossing,alongX,referenceLook,blockFloor,alley,alleyEdges,
            alley?AlleyProfileAt(cell):Background::AlleySurface::Profile{},bankFadeStart,bankFadeEnd});
    }
    result.mesh=Background::BuildWorldBackground(tiles,originX,originY,m_WorldSeed,{},
        [this](float x,float y) {return RiverBankClearance(x,y);});
    for(const auto& span:m_BridgeSpans) {
        if(!span.vehicle) continue;
        const float x=(span.corners[0]+span.corners[2]+span.corners[4]+span.corners[6])*.25f;
        const float y=(span.corners[1]+span.corners[3]+span.corners[5]+span.corners[7])*.25f;
        if(fabsf(x-originX)>radius+8 || fabsf(y-originY)>radius+8) continue;
        const int tileX=int(floorf(x+.5f)),tileY=int(floorf(y+.5f));
        auto stage=WorldContent::DevelopmentStage::Ruined;
        for(const auto& source:sources)
            if(abs(tileX-source.x)<=source.radius && abs(tileY-source.y)<=source.radius && int(source.stage)>int(stage))
                stage=source.stage;
        const bool powered=request.referenceLook && detailedGround && withinPilot(tileX,tileY);
        if(powered) stage=WorldContent::DevelopmentStage::Advanced;
        Background::AppendBridgeRoad(result.mesh,span.corners,originX,originY,m_WorldSeed,stage,
            detailedGround,powered,span.shoulderSides);
        const bool alongX=span.corners[0]==span.corners[2];
        const int station=alongX?tileX:tileY;
        const bool wet=GetBaseTerrain(tileX,tileY)==Terrain::Water;
        Background::AppendBridgeStructure(result.mesh,span.corners,originX,originY,span.shoulderSides,
            wet,wet && station%6==0,span.approach);
        if(!span.approach || !wet) continue;
        const int across=alongX?1:0;
        const int center=alongX?tileY:tileX;
        const auto approachTile=[&](int at,int lateral) {
            return alongX?GetTerrain(at,lateral):GetTerrain(lateral,at);
        };
        const auto approachCell=[&](int at,int lateral) {
            return alongX?index(at,lateral):index(lateral,at);
        };
        for(int bank:{station-1,station+1}) {
            if(approachTile(bank,center)!=Terrain::Road || m_JunctionTiles[approachCell(bank,center)]) continue;
            for(int side:{-1,1}) {
                const unsigned shoulder=side<0?2u:1u;
                if(!(span.shoulderSides&shoulder)) continue;
                const float edge=span.corners[(side<0?2:0)+across];
                const int inside=int(std::lround(edge-.5f*side));
                if(!isMotorRoad(approachCell(bank,inside),approachTile(bank,inside)) ||
                    approachTile(bank,inside+side)!=Terrain::Water) continue;
                Background::AppendBridgeApproachCurb(result.mesh,alongX,bank,edge,side,originX,originY);
            }
        }
    }
    if(detailedGround) {
        std::vector<int> candidates;
        BuildingRenderCandidates(originX,originY,radius+WorldContent::OrdinaryBuildingSearchRadius(),candidates);
        for(int index:candidates) {
            const auto& parcel=m_Buildings[index];
            const auto size=WorldContent::OrdinaryBuildingDimensions(parcel.model);
            const auto half=WorldContent::BuildingFootprintHalfExtents(size,parcel.facingX,parcel.facingY);
            const auto tint=parcel.zone==3?CameraProjection::Point{.51f,.53f,.52f}:
                CameraProjection::Point{.72f,.61f,.49f};
            result.occluders.push_back({(parcel.x-originX)*4.f,(parcel.y-originY)*4.f,
                half.x,half.y,size.heightMetres,tint});
        }
        for(const auto& site:m_Facilities) {
            const int margin=6+WorldContent::FacilityParcelRadius(site.type);
            if(abs(site.x-originX)>radius+margin || abs(site.y-originY)>radius+margin) continue;
            const auto physical=WorldContent::FacilityPhysicalRule(site.type);
            result.occluders.push_back({(site.x-originX)*4.f,(site.y-originY)*4.f,
                physical.lengthMeters*.5f,physical.widthMeters*.5f,physical.heightMeters,{.64f,.60f,.53f}});
        }
        result.mesh.groundLight=Background::BuildGroundLightField(radius,result.occluders);
    }
    return result;
}

void PrototypeWorld::DrawWorldBackground() {
    CameraProjection::Camera camera;camera.pixelsPerMetre=WorldContent::kPixelsPerMetre;
    camera.center={(m_CameraX-m_BackgroundCenterX)*4,(m_CameraY-m_BackgroundCenterY)*4,
        WorldContent::kCameraGroundOffsetPixels/(CameraProjection::Fixed35().up.z*camera.pixelsPerMetre)};
    const bool groundLighting=m_BackgroundPilotEnabled && m_GroundLightingEnabled;
    m_Renderer->DrawWorldBackground(nullptr,camera,DayLighting::WorldHour(m_WorldSeconds),groundLighting);
}

void PrototypeWorld::DrawFacadeShadows() {
    const auto light=DayLighting::At(DayLighting::WorldHour(m_WorldSeconds));
    const float horizontal=hypotf(light.direction.x,light.direction.y);
    if(light.strength<.04f || horizontal<.02f || light.direction.z<.03f) return;
    const float dx=-light.direction.x/horizontal,dy=-light.direction.y/horizontal;
    const float uv[]={0.f,0.f,1.f,0.f,1.f,1.f,0.f,1.f};
    for(const auto& wall:m_BackgroundOccluders) {
        const float length=(std::min)(18.f,wall.height*horizontal/light.direction.z)*.85f;
        const float halfLength=length*.58f+(wall.halfX*fabsf(dx)+wall.halfY*fabsf(dy))*.6f;
        const float halfWidth=(std::min)(8.f,(wall.halfX*fabsf(dy)+wall.halfY*fabsf(dx))*.76f)+.38f;
        const float cx=m_BackgroundCenterX+(wall.x+dx*length*.48f)*.25f;
        const float cy=m_BackgroundCenterY+(wall.y+dy*length*.48f)*.25f;
        float sx,sy;
        WorldToScreen(cx,cy,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*.5f+230.f*WorldContent::kGameplayZoom ||
           fabsf(sy)>m_WindowHeight*.5f+152.f*WorldContent::kGameplayZoom) continue;
        float corners[8];
        constexpr int side[]={-1,1,1,-1},along[]={-1,-1,1,1};
        for(int i=0;i<4;++i)
            WorldToScreen(cx+(dx*halfLength*along[i]-dy*halfWidth*side[i])*.25f,
                cy+(dy*halfLength*along[i]+dx*halfWidth*side[i])*.25f,&corners[i*2],&corners[i*2+1]);
        m_Renderer->DrawTexturedQuad(corners,uv,16,.045f,.057f,.069f,.36f*light.strength);
    }
}

void PrototypeWorld::DrawLandCover(int centerX,int centerY,int radius)
{
    // Keep spare samples beyond the view so the shader can blend and distort
    // the material boundary before the next camera-aligned upload.
    constexpr int step=12,pad=6;
    const int firstX=int(floorf(float(centerX)/step))*step-radius-pad;
    const int firstY=int(floorf(float(centerY)/step))*step-radius-pad;
    const int side=(radius+pad)*2+step+1;
    if(!m_Renderer->HasLandCover(firstX,firstY,side,m_WorldSeed)) {
        std::vector<unsigned char> weights(size_t(side)*side*4,0);
        auto sampleRow=[&](int y,int beginX,int endX) {
            auto* sample=weights.data()+(size_t(y-firstY)*side+(beginX-firstX))*4;
            for(int x=beginX;x<endX;++x,sample+=4) {
                const bool inMap=abs(x)<kWorldExtent-2 && abs(y)<kWorldExtent-2;
                Terrain ground=inMap?GetTerrain(x,y):GetBaseTerrain(x,y);
                if(ground==Terrain::Road || ground==Terrain::Bridge) ground=GetBaseTerrain(x,y);
                const bool openLot=IsOpenLotGround(x,y,ground);
                if(openLot) ground=Terrain::Field;
                switch(ground) {
                case Terrain::Forest: sample[0]=244; break;
                case Terrain::Mountain: sample[1]=240; break;
                case Terrain::Chasm: sample[1]=170; sample[2]=61; break;
                case Terrain::Water: sample[2]=190; break;
                case Terrain::Ruin: sample[3]=224; break;
                case Terrain::Rubble: sample[3]=191; sample[2]=42; break;
                default: sample[2]=49; break;
                }
                const float bankClearance=RiverBankClearance(float(x),float(y));
                if(ground==Terrain::Field && bankClearance<6.f)
                    sample[2]=static_cast<unsigned char>(49.f+127.f*(1.f-(std::max)(0.f,bankClearance)/6.f));
                else if(openLot && inMap) {
                    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
                    const bool atPaving=m_BlockGround[cell+1] || m_BlockGround[cell-1] ||
                        m_BlockGround[cell+kWorldSide] || m_BlockGround[cell-kWorldSide];
                    const float wear=.5f+.5f*sinf(x*.22f+y*.16f)*cosf(x*.11f-y*.18f);
                    sample[2]=static_cast<unsigned char>((atPaving?98.f:58.f)+70.f*wear);
                }
            }
        };
        // Each sample is pinned to a world tile, so only the uncovered part
        // of the new window needs to be classified again.
        const auto& previous=m_LandCoverSamples;
        const int sharedStart=(std::max)(firstX,previous.firstX);
        const int sharedEnd=(std::min)(firstX+side,previous.firstX+previous.side);
        for(int y=firstY;y<firstY+side;++y) {
            if(sharedStart>=sharedEnd || y<previous.firstY || y>=previous.firstY+previous.side) {
                sampleRow(y,firstX,firstX+side);
                continue;
            }
            const auto* oldRow=previous.bytes.data()+
                (size_t(y-previous.firstY)*previous.side+(sharedStart-previous.firstX))*4;
            auto* newRow=weights.data()+(size_t(y-firstY)*side+(sharedStart-firstX))*4;
            std::copy_n(oldRow,(sharedEnd-sharedStart)*4,newRow);
            sampleRow(y,firstX,sharedStart);
            sampleRow(y,sharedEnd,firstX+side);
        }
        m_Renderer->SetLandCover(weights.data(),firstX,firstY,side,m_WorldSeed);
        if(m_BackgroundPreparer) m_LandCoverSamples={firstX,firstY,side,std::move(weights)};
    }
    const float x=m_WindowWidth*.5f,y=m_WindowHeight*.5f;
    const float corners[]={-x,-y,x,-y,x,y,-x,y};
    m_Renderer->DrawLandCoverQuad(corners);
}

void PrototypeWorld::DrawGround(double* backgroundDrawMs)
{
    if(backgroundDrawMs) *backgroundDrawMs=0;
	const int cx = static_cast<int>(floorf(m_CameraX));
	const int cy = static_cast<int>(floorf(m_CameraY));
	const int radius=VisibleTileRadius();
    const bool photo=m_Renderer->HasPhotoAssets();
    if(photo) DrawLandCover(cx,cy,radius);
    for(int x=cx-radius;x<=cx+radius;++x) for(int y=cy-radius;y<=cy+radius;++y) {
        float sx,sy;
        WorldToScreen(float(x),float(y),&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*.5f+WorldContent::kTileHalfWidthPixels+1.f ||
           fabsf(sy)>m_WindowHeight*.5f+WorldContent::kTileHalfHeightPixels+1.f) continue;
        const Terrain ground=GetTerrain(x,y);
        const bool inMap=abs(x)<=kWorldExtent && abs(y)<=kWorldExtent;
        const int cell=inMap?(y+kWorldExtent)*kWorldSide+x+kWorldExtent:0;
        const bool approachPaving=inMap && m_BridgeApproachPaving[cell];
        const bool legacyWalk=photo && !m_BackgroundPilotEnabled && inMap && (m_SidewalkTiles[cell] || approachPaving);
        if(photo && ground!=Terrain::Road && ground!=Terrain::Chasm && !legacyWalk) continue;

        float corners[8];
        constexpr float offsets[4][2]={{.5f,.5f},{.5f,-.5f},{-.5f,-.5f},{-.5f,.5f}};
        for(int corner=0;corner<4;++corner)
            WorldToScreen(x+offsets[corner][0],y+offsets[corner][1],
                &corners[corner*2],&corners[corner*2+1]);
        if(!photo) {
            float r=.24f,g=.25f,b=.25f;
            switch(ground) {
            case Terrain::Road: r=.25f; g=.27f; b=.28f; break;
            case Terrain::Bridge: r=.43f; g=.41f; b=.34f; break;
            case Terrain::Ruin: r=.16f; g=.19f; b=.20f; break;
            case Terrain::Rubble: r=.29f; g=.27f; b=.23f; break;
            case Terrain::Chasm: r=.04f; g=.08f; b=.10f; break;
            case Terrain::Water: r=.05f; g=.16f; b=.21f; break;
            case Terrain::Forest: r=.13f; g=.23f; b=.17f; break;
            case Terrain::Field:
                if(x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
                   fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f) {r=.34f; g=.32f; b=.25f;}
                else {r=.31f; g=.31f; b=.21f;}
                break;
            case Terrain::Mountain: r=.28f; g=.32f; b=.33f; break;
            }
            if(approachPaving) {r=.39f;g=.39f;b=.36f;}
            const float variation=Noise(x/7,y/7,307)*.035f+Noise(x,y,308)*.018f;
            m_Renderer->DrawPolygon(corners,4,r+variation,g+variation,b+variation);
            continue;
        }

        auto atlasUv=[](int quadrant,float* uv) {
            const float u=(quadrant%2)*.5f,v=(quadrant/2)*.5f;
            const float values[]={u+.008f,v+.008f,u+.492f,v+.008f,
                u+.492f,v+.492f,u+.008f,v+.492f};
            std::copy(values,values+8,uv);
        };
        if(ground==Terrain::Road && !approachPaving) {
            float uv[8];
            atlasUv(inMap && m_RoadClasses[cell]==0?2:0,uv);
            int edges=0;
            constexpr int dx[]={1,0,-1,0},dy[]={0,-1,0,1};
            for(int edge=0;edge<4;++edge) {
                const auto neighbor=GetTerrain(x+dx[edge],y+dy[edge]);
                if((neighbor!=Terrain::Road && neighbor!=Terrain::Bridge) ||
                    BridgeApproachPavingAt(x+dx[edge],y+dy[edge])) edges|=1<<edge;
            }
            m_Renderer->DrawTerrainQuad(corners,uv,0,edges,Noise(x,y,391),.94f);
        } else if(ground==Terrain::Chasm) {
            float uv[8];
            atlasUv(3,uv);
            m_Renderer->DrawTexturedQuad(corners,uv,1,.89f,.89f,.89f);
        }
        if(legacyWalk) {
            const auto paving=WorldContent::SidewalkGround(WorldContent::GroundBlock(m_WorldSeed,x,y));
            float walkUv[8];
            atlasUv(paving.quadrant,walkUv);
            m_Renderer->DrawTexturedQuad(corners,walkUv,paving.layer,.94f,.94f,.94f);
            constexpr int sideX[]={1,0,-1,0},sideY[]={0,1,0,-1};
            constexpr int first[]={0,3,2,1},second[]={1,0,3,2};
            for(int edge=0;edge<4;++edge) {
                const auto neighbor=GetTerrain(x+sideX[edge],y+sideY[edge]);
                if((neighbor!=Terrain::Road && neighbor!=Terrain::Bridge) ||
                    BridgeApproachPavingAt(x+sideX[edge],y+sideY[edge])) continue;
                const int a=first[edge]*2,b=second[edge]*2;
                m_Renderer->DrawLine(corners[a],corners[a+1],corners[b],corners[b+1],
                    1.5f,.52f,.50f,.44f,.45f);
            }
        }
    }
    // One surface covers the view of both bodies, including their meeting at
    // the river mouth. The bounds check avoids the pass in inland scenes.
    bool waterVisible=false;
    if(photo)
    {
        const float halfWidth=m_WindowWidth*.5f,halfHeight=m_WindowHeight*.5f;
        const float delta=halfWidth/(kTileWidth*.5f);
        const float lo=(WorldContent::kCameraGroundOffsetPixels-halfHeight)/(kTileHeight*.5f);
        const float hi=(WorldContent::kCameraGroundOffsetPixels+halfHeight)/(kTileHeight*.5f);
        const float minX=m_CameraX+(lo-delta)*.5f,maxX=m_CameraX+(hi+delta)*.5f;
        const float minY=m_CameraY+(lo-delta)*.5f,maxY=m_CameraY+(hi+delta)*.5f;
        constexpr float shoreMargin=4.f;
        const auto viewMeetsCoast=[&](float margin){
            return (minX<WorldContent::CoastWest(m_Layout)+13.f+margin && maxY>WorldContent::kCoastNorthGate-margin) ||
                (maxY>WorldContent::CoastSouth(m_Layout)-16.f-margin &&
                 (minX< -WorldContent::kCoastBayHalfWidth+margin || maxX>WorldContent::kCoastBayHalfWidth-margin));
        };
        const float corners[]={-halfWidth,-halfHeight,halfWidth,-halfHeight,
            halfWidth,halfHeight,-halfWidth,halfHeight};
        constexpr float dryShoreMargin=19.f; // Up to 72 m, including the shore normal's slope.
        if(viewMeetsCoast(dryShoreMargin)) m_Renderer->DrawCoastalGroundQuad(corners);
        waterVisible=viewMeetsCoast(shoreMargin);
        const int riverFirst=(std::max)(int(WorldContent::kRiverMinX),int(floorf(minX-shoreMargin)));
        const int riverLast=(std::min)(int(WorldContent::kRiverMaxX),int(ceilf(maxX+shoreMargin)));
        for(int x=riverFirst;!waterVisible && x<=riverLast;++x) {
            const float center=RiverCenterAt(x),reach=RiverHalfWidthAt(x)+shoreMargin;
            waterVisible=minY<center+reach && maxY>center-reach;
        }
        if(waterVisible) m_Renderer->DrawWaterQuad(corners,WaterBody::World);
    }
	// The deck covers the riverbed. Exposed piers are added only beneath
	// its camera-facing edge, with their tops ending at the deck line.
	if(m_Renderer->HasPhotoAssets())
	{
        // Cast one soft outline for each continuous deck interior. All of the
        // deck textures then render over their shadows, including the approaches.
        const auto light=DayLighting::At(DayLighting::WorldHour(m_WorldSeconds));
        if(waterVisible && light.strength>.03f && light.direction.z>.03f) {
            const float reach=(std::min)(2.5f,1.4f/light.direction.z);
            const float shadowUv[]={0,0,1,0,1,1,0,1};
            for(size_t first=0;first<m_BridgeSpans.size();) {
                if(m_BridgeSpans[first].approach) {++first;continue;}
                size_t last=first;
                while(last+1<m_BridgeSpans.size() && !m_BridgeSpans[last+1].approach) ++last;
                float corners[8],centerX=0.f,centerY=0.f;
                for(int corner=0;corner<4;++corner) {
                    const auto& edge=m_BridgeSpans[corner<2?last:first];
                    WorldToScreen(edge.corners[corner*2]-reach*light.direction.x,
                        edge.corners[corner*2+1]-reach*light.direction.y,&corners[corner*2],&corners[corner*2+1]);
                    centerX+=corners[corner*2]*.25f;centerY+=corners[corner*2+1]*.25f;
                }
                if(std::abs(centerX)<m_WindowWidth*.5f+240.f && std::abs(centerY)<m_WindowHeight*.5f+165.f) {
                    for(int corner=0;corner<4;++corner) {
                        corners[corner*2]=centerX+(corners[corner*2]-centerX)*1.17f;
                        corners[corner*2+1]=centerY+(corners[corner*2+1]-centerY)*1.17f;
                    }
                    m_Renderer->DrawTexturedQuad(corners,shadowUv,16,.024f,.039f,.052f,.46f*light.strength);
                }
                first=last+1;
            }
        }
        const float deckUv[]={0.008f,0.008f,0.492f,0.008f,
            0.492f,0.492f,0.008f,0.492f};
        for(const BridgeSpan& span:m_BridgeSpans)
        {
            if(span.vehicle) continue;
            float projected[8];
            for(int corner=0;corner<4;++corner)
                WorldToScreen(span.corners[corner*2],
                    span.corners[corner*2+1],
                    &projected[corner*2],&projected[corner*2+1]);
            const float mx=(projected[0]+projected[2]+
                projected[4]+projected[6])*0.25f;
            const float my=(projected[1]+projected[3]+
                projected[5]+projected[7])*0.25f;
            if(fabsf(mx)>m_WindowWidth*0.5f+190.f*WorldContent::kGameplayZoom ||
               fabsf(my)>m_WindowHeight*0.5f+110.f*WorldContent::kGameplayZoom) continue;
            const float crossA=hypotf(span.corners[6]-span.corners[4],
                span.corners[7]-span.corners[5]);
            const float crossB=hypotf(span.corners[0]-span.corners[2],
                span.corners[1]-span.corners[3]);
            const int strips=(std::max)(1,int(ceilf(
                (std::max)(crossA,crossB))));
            for(int strip=0;strip<strips;++strip)
            {
                const float low=float(strip)/float(strips);
                const float high=float(strip+1)/float(strips);
                float world[8],screen[8];
                for(int axis=0;axis<2;++axis)
                {
                    const float bLow=span.corners[2+axis];
                    const float bHigh=span.corners[axis];
                    const float aLow=span.corners[4+axis];
                    const float aHigh=span.corners[6+axis];
                    world[axis]=bLow+(bHigh-bLow)*high;
                    world[2+axis]=bLow+(bHigh-bLow)*low;
                    world[4+axis]=aLow+(aHigh-aLow)*low;
                    world[6+axis]=aLow+(aHigh-aLow)*high;
                }
                for(int corner=0;corner<4;++corner)
                    WorldToScreen(world[corner*2],world[corner*2+1],
                        &screen[corner*2],&screen[corner*2+1]);
                m_Renderer->DrawTexturedQuad(screen,deckUv,1,
                    0.89f,0.88f,0.85f);
                if(span.approach)
                    m_Renderer->DrawTexturedQuad(screen,deckUv,0,
                        0.80f,0.80f,0.79f,0.23f);
            }
        }
		for(int x=cx-radius;x<=cx+radius;++x)
			for(int y=cy-radius;y<=cy+radius;++y)
			{
				if(GetTerrain(x,y)!=Terrain::Bridge) continue;
                if(x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent) {
                    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
                    if(m_BridgeRunTiles[cell] || m_RoadClasses[cell]) continue;
                }
				float sx,sy;
				WorldToScreen(float(x),float(y),&sx,&sy);
				if(fabsf(sx)>m_WindowWidth*0.5f+45 ||
					fabsf(sy)>m_WindowHeight*0.5f+30) continue;
				float corners[8];
				const float offsets[4][2]={{0.5f,0.5f},{0.5f,-0.5f},
					{-0.5f,-0.5f},{-0.5f,0.5f}};
				for(int corner=0;corner<4;++corner)
					WorldToScreen(x+offsets[corner][0],y+offsets[corner][1],
						&corners[corner*2],&corners[corner*2+1]);
				const float uv[]={0.008f,0.008f,0.492f,0.008f,
					0.492f,0.492f,0.008f,0.492f};
				m_Renderer->DrawTexturedQuad(corners,uv,1,0.91f,0.91f,0.91f);
                const bool shoreApproach=
                    GetTerrain(x+1,y)==Terrain::Road ||
                    GetTerrain(x-1,y)==Terrain::Road ||
                    GetTerrain(x,y+1)==Terrain::Road ||
                    GetTerrain(x,y-1)==Terrain::Road;
                if(shoreApproach)
                {
                    const float roadUv[]={0.008f,0.008f,0.492f,0.008f,
                        0.492f,0.492f,0.008f,0.492f};
                    m_Renderer->DrawTexturedQuad(corners,roadUv,0,
                        0.85f,0.85f,0.85f,0.32f);
                }
			}
		for(int x=cx-radius;x<=cx+radius;++x)
			for(int y=cy-radius;y<=cy+radius;++y)
			{
				if(GetTerrain(x,y)!=Terrain::Bridge ||
					GetBaseTerrain(x,y)!=Terrain::Water) continue;
				if(m_RoadClasses[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) continue;
				const bool frontEdge=GetTerrain(x-1,y)!=Terrain::Bridge ||
					GetTerrain(x,y-1)!=Terrain::Bridge;
				if(!frontEdge ||
					GetBaseTerrain(x-1,y)!=Terrain::Water ||
					GetBaseTerrain(x,y-1)!=Terrain::Water) continue;
				const bool alongY=GetTerrain(x,y-2)==Terrain::Bridge &&
					GetTerrain(x,y+2)==Terrain::Bridge;
				if((alongY?y:x)%5!=0) continue;
				float sx,sy;
				WorldToScreen(float(x),float(y),&sx,&sy);
				if(fabsf(sx)>m_WindowWidth*0.5f+45 ||
					fabsf(sy)>m_WindowHeight*0.5f+65) continue;
				m_Renderer->DrawGroundShadow(sx+5.f,sy-55.f,35.f,13.f,0.46f);
				m_Renderer->DrawSprite(12,0,sx+3.f,sy-56.f,38.f,41.f,0.78f);
			}
	}
	// Surface details are a separate pass so patches can cross cell seams.
	for (int x = cx - radius; x <= cx + radius; ++x)
		for (int y = cy - radius; y <= cy + radius; ++y)
		{
			// Procedural scenery also covers the viewport outside simulation chunks.
			float sx, sy;
			WorldToScreen(static_cast<float>(x),static_cast<float>(y),&sx,&sy);
			if (fabsf(sx)>m_WindowWidth*0.5f+40 || fabsf(sy)>m_WindowHeight*0.5f+24) continue;
            const Terrain terrain=GetTerrain(x,y);
            const float n=Noise(x,y,310);
            if(terrain==Terrain::Bridge)
            {
                if(m_Renderer->HasPhotoAssets() &&
                   x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_BridgeRunTiles[(y+kWorldExtent)*kWorldSide+
                       x+kWorldExtent]) continue;
                // A distinct deck and two guard rails make the crossing
                // legible above water, including on damaged rail routes.
                const bool photo=m_Renderer->HasPhotoAssets();
                if(!photo)
                    m_Renderer->DrawDiamond(sx,sy+4,65,32,0.47f,0.46f,0.39f);
                const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
                const float edges[][4]={{0,16,32,0},{-32,0,0,16},
                    {0,-16,-32,0},{32,0,0,-16}};
                for(int edge=0;edge<4;++edge)
                {
                    if(GetTerrain(x+dx[edge],y+dy[edge])==Terrain::Bridge ||
                       (photo && GetBaseTerrain(x,y)!=Terrain::Water)) continue;
                    const float* e=edges[edge];
                    m_Renderer->DrawLine(sx+e[0],sy+e[1]+5,
                        sx+e[2],sy+e[3]+5,photo?2.3f:3.5f,
                        photo?0.29f:0.78f,photo?0.32f:0.67f,
                        photo?0.30f:0.43f);
                    const float mx=sx+(e[0]+e[2])*0.5f;
                    const float my=sy+(e[1]+e[3])*0.5f;
                    m_Renderer->DrawLine(mx,my,mx,my+(photo?11.f:17.f),
                        photo?1.6f:2.8f,photo?0.34f:0.60f,
                        photo?0.35f:0.56f,photo?0.31f:0.43f);
                }
                if((x+y)%4==0)
                {
                    const bool alongX=
                        GetTerrain(x-1,y)==Terrain::Bridge &&
                        GetTerrain(x+1,y)==Terrain::Bridge;
                    m_Renderer->DrawLine(sx-9,sy+(alongX?-4.f:4.f),
                        sx+9,sy+(alongX?4.f:-4.f),1.2f,
                        0.62f,0.58f,0.43f,0.24f);
                }
                continue;
            }
            if(terrain==Terrain::Water)
            {
                if(!m_Renderer->HasPhotoAssets() && n>0.68f) m_Renderer->DrawLine(sx-17,sy-1,sx+14,sy+4,1.2f,0.28f,0.48f,0.52f,0.45f);
                continue;
            }
            if(terrain==Terrain::Forest)
            {
                if(!m_Renderer->HasPhotoAssets() && n>0.74f)
                    LandscapePatch(m_Renderer,sx+6,sy-3,24,9,n,0.06f,0.13f,0.10f,0.43f);
                continue;
            }
            if(terrain==Terrain::Field)
            {
                const bool bank=x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
                    fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f;
                if(m_Renderer->HasPhotoAssets()) continue;
                if(bank)
                {
                    if(n>0.55f)
                    {
                        m_Renderer->DrawLine(sx-12,sy-3,sx-14,sy+8,1.2f,0.45f,0.48f,0.31f);
                        m_Renderer->DrawLine(sx+8,sy-2,sx+10,sy+7,1.f,0.43f,0.46f,0.30f);
                        LandscapePatch(m_Renderer,sx+3,sy-4,11,4,n,0.42f,0.39f,0.31f,0.52f);
                    }
                }
                else if(n>0.45f)
                    for(int furrow=0;furrow<3;++furrow)
                        m_Renderer->DrawLine(sx-21,sy-7+furrow*6,sx+17,sy+1+furrow*6,
                            1.4f,0.49f,0.44f,0.27f,0.42f);
                continue;
            }
            if(terrain==Terrain::Mountain) continue;
			if (terrain==Terrain::Road)
			{
                if(BridgeApproachPavingAt(x,y)) continue;
				if (!m_Renderer->HasPhotoAssets() && n>0.88f)
					LandscapePatch(m_Renderer,sx+7*(n-0.5f),sy,26,9,n*17,0.35f,0.37f,0.38f,0.24f);
				if (!m_Renderer->HasPhotoAssets() && n<0.13f)
				{
					m_Renderer->DrawLine(sx-14,sy-3,sx-3,sy+2,0.8f,0.17f,0.19f,0.17f,0.65f);
					m_Renderer->DrawLine(sx-3,sy+2,sx+6,sy-1,0.8f,0.17f,0.19f,0.17f,0.65f);
				}
                if(x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_RailTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent] &&
                   !m_JunctionTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent] && (x+y)%3==0)
                    m_Renderer->DrawLine(sx-10,sy-5,sx+10,sy+5,1.8f,
                        0.57f,0.53f,0.36f,0.45f);
                const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
                const float edges[][4]={{0,16,32,0},{-32,0,0,16},
                    {0,-16,-32,0},{32,0,0,-16}};
                for(int edge=0;edge<4;++edge)
                {
                    const Terrain adjacent=GetTerrain(x+dx[edge],y+dy[edge]);
                    if((adjacent==Terrain::Road || adjacent==Terrain::Bridge) &&
                       !BridgeApproachPavingAt(x+dx[edge],y+dy[edge]))
                        continue;
                    const float* e=edges[edge];
                    if(!m_Renderer->HasPhotoAssets())
                    {
                        m_Renderer->DrawLine(sx+e[0],sy+e[1],
                            sx+e[2],sy+e[3],2.5f,0.40f,0.44f,0.44f);
                        continue;
                    }
                    if(Noise(x+dx[edge],y+dy[edge],312)<0.82f) continue;
                    const float ax=sx+e[0]*0.65f+e[2]*0.35f;
                    const float ay=sy+e[1]*0.65f+e[3]*0.35f;
                    const float bx=sx+e[0]*0.25f+e[2]*0.75f;
                    const float by=sy+e[1]*0.25f+e[3]*0.75f;
                    m_Renderer->DrawLine(ax,ay,bx,by,1.0f,
                        0.43f,0.43f,0.40f,0.24f);
                }
			}
			else
			{
				if (terrain==Terrain::Chasm && !m_Renderer->HasPhotoAssets())
				{
					if(n>0.65f)
						m_Renderer->DrawLine(sx-13,sy,sx+9,sy+1,1,0.27f,0.38f,0.34f,0.40f);
					const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
					for(int edge=0;edge<4;++edge)
						if(GetTerrain(x+dx[edge],y+dy[edge])!=Terrain::Chasm)
						{
							const float bx=sx+(dx[edge]-dy[edge])*16.f;
							const float by=sy+(dx[edge]+dy[edge])*8.f;
							LandscapePatch(m_Renderer,bx,by,15,7,n,0.25f,0.29f,0.30f);
							m_Renderer->DrawLine(bx,by,bx-3,by+11,1.4f,0.47f,0.31f,0.22f);
						}
				}
				else if(n>0.40f && !m_Renderer->HasPhotoAssets())
					LandscapePatch(m_Renderer,sx-5,sy,34,14,n*20,0.23f,0.26f,0.28f,0.35f);
			}
		}
    if(m_Renderer->HasPhotoAssets()) {
        if(backgroundDrawMs) {
            const auto started=std::chrono::steady_clock::now();
            DrawWorldBackground();
            *backgroundDrawMs=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-started).count();
        } else {
            DrawWorldBackground();
        }
    }
    if(m_Renderer->HasPhotoAssets())
    {
        enum class RoadMark { WhitePaint, YellowPaint, MineralInlay };
        const float halfScreenWidth=m_WindowWidth*.5f,halfScreenHeight=m_WindowHeight*.5f;
        // World-space paint uses the measured asphalt centre and both road edges.
        auto paint=[&](const RoadPaintSegment& road,float a0,float a1,
                       float b0,float b1,RoadMark mark,float opacity) {
            // Reject the complete polygon if any covered cell belongs to a junction.
            const float wx0=road.x+(road.alongX?a0:b0),wx1=road.x+(road.alongX?a1:b1);
            const float wy0=road.y+(road.alongX?b0:a0),wy1=road.y+(road.alongX?b1:a1);
            for(int y=int(floorf(wy0+.5f));y<=int(floorf(wy1+.5f));++y)
                for(int x=int(floorf(wx0+.5f));x<=int(floorf(wx1+.5f));++x) {
                    if(abs(x)>=kWorldExtent || abs(y)>=kWorldExtent) return;
                    if(m_JunctionTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) return;
                }
            const float local[8]={a0,b0,a1,b0,a1,b1,a0,b1};
            float points[8];
            for(int i=0;i<4;++i) {
                const float wx=road.x+(road.alongX?local[i*2]:local[i*2+1]);
                const float wy=road.y+(road.alongX?local[i*2+1]:local[i*2]);
                const int tx=int(floorf(wx+0.5f)),ty=int(floorf(wy+0.5f));
                const Terrain ground=GetTerrain(tx,ty);
                if(!road.bridgeDeck && ((ground!=Terrain::Road && ground!=Terrain::Bridge) ||
                    m_RoadClasses[(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent]==0)) return;
                WorldToScreen(wx,wy,&points[i*2],&points[i*2+1]);
            }
            const auto horizontal=std::minmax({points[0],points[2],points[4],points[6]});
            const auto vertical=std::minmax({points[1],points[3],points[5],points[7]});
            if(horizontal.second < -halfScreenWidth || horizontal.first > halfScreenWidth ||
                vertical.second < -halfScreenHeight || vertical.first > halfScreenHeight) return;
            if(mark==RoadMark::MineralInlay) m_Renderer->DrawRoadPaintQuad(points,.56f,.70f,.75f,opacity);
            else if(mark==RoadMark::YellowPaint) m_Renderer->DrawRoadPaintQuad(points,.96f,.76f,.26f,opacity);
            else m_Renderer->DrawRoadPaintQuad(points,.92f,.92f,.86f,opacity);
        };
        const float paintRadius=radius+2.f;
        auto drawRoad=[&](const RoadPaintSegment& road) {
            if(fabsf(road.x-m_CameraX)>paintRadius || fabsf(road.y-m_CameraY)>paintRadius) return;
            if(!IsRoadPaintVisible(road)) return;
            const int roadX=int(floorf(road.x+.5f)),roadY=int(floorf(road.y+.5f));
            const auto carriageway=GetTerrain(roadX,roadY);
            const bool detailedRoad=m_BackgroundPilotEnabled &&
                (road.bridgeDeck || carriageway==Terrain::Road || carriageway==Terrain::Bridge);
            const bool referenceLook=m_BackgroundReferenceLook && IsBackgroundPilot(roadX,roadY);
            if(referenceLook && detailedRoad && !road.crossingDirection) return;
            const float wear=Noise(int(road.x),int(road.y),1201);
            const float alpha=.73f+wear*.16f;
            const float edge=road.halfWidth-0.30f;
            if(road.crossingDirection) {
                if(detailedRoad) {
                    // Twin inset strips and short threshold marks delimit the pedestrian zone.
                    paint(road,-.52f,-.44f,-edge,edge,RoadMark::MineralInlay,alpha);
                    paint(road,.44f,.52f,-edge,edge,RoadMark::MineralInlay,alpha);
                    for(int sign:{-1,1}) for(int bar=0;bar<3;++bar) {
                        const float lateral=sign*(edge-.13f-bar*.19f);
                        paint(road,-.27f,.27f,lateral-.028f,lateral+.028f,RoadMark::MineralInlay,.64f);
                    }
                    const float stop=road.crossingDirection>0?-.89f:.89f;
                    const float from=road.crossingDirection>0?-edge:.13f;
                    const float to=road.crossingDirection>0?-.13f:edge;
                    paint(road,stop-.033f,stop+.033f,from,to,RoadMark::MineralInlay,alpha);
                    return;
                }
                // Zebra bars run ALONG traffic, repeated ACROSS the road width.
                const int bars=int(floorf((2.f*edge)/0.25f));
                const float start=-float(bars-1)*0.125f;
                for(int bar=0;bar<bars;++bar) {
                    const float b=start+bar*0.25f;
                    paint(road,-0.50f,0.50f,b-0.065f,b+0.065f,RoadMark::WhitePaint,alpha);
                }
                // Stop lines are outside the crossing, one per incoming half-road.
                // Only the incoming carriageway gets a stop line, behind its crossing.
                if(road.crossingDirection>0)
                    paint(road,-0.92f,-0.85f,-edge,-0.13f,RoadMark::WhitePaint,alpha);
                else paint(road,0.85f,0.92f,0.13f,edge,RoadMark::WhitePaint,alpha);
                return;
            }
            if(road.nearJunction) return;
            const float station=road.alongX?road.x:road.y;
            const bool laneDash=int(floorf(station))%2!=0;
            const int lanesPerDirection=(std::min)(5,(std::max)(1,int((road.halfWidth*4.f-.9f)/3.5f)));
            const float laneWidth=(edge-.17f)/lanesPerDirection;
            for(int sign : {-1,1}) {
                if(detailedRoad) {
                    // An interrupted datum keeps opposing traffic and lanes legible beside the optical modules.
                    const float center=lanesPerDirection>1?sign*.062f:0.f;
                    if(lanesPerDirection>1 || sign==1)
                        paint(road,-.34f,.34f,center-.024f,center+.024f,RoadMark::MineralInlay,.59f);
                    if(laneDash) for(int lane=1;lane<lanesPerDirection;++lane) {
                        const float b=sign*lane*laneWidth;
                        paint(road,-.24f,.24f,b-.019f,b+.019f,RoadMark::MineralInlay,.44f);
                    }
                    continue;
                }
                if(lanesPerDirection>1) {
                    const float offset=sign*0.05f;
                    paint(road,-0.50f,0.50f,offset-0.018f,offset+0.018f,RoadMark::YellowPaint,alpha);
                } else if(sign==1) paint(road,-0.50f,0.50f,-0.020f,0.020f,RoadMark::YellowPaint,alpha);
                paint(road,-0.50f,0.50f,sign*edge-0.025f,sign*edge+0.025f,RoadMark::WhitePaint,alpha*0.85f);
                for(int lane=1;lane<lanesPerDirection;++lane) {
                    if(!laneDash) continue;
                    const float b=sign*lane*laneWidth;
                    paint(road,-0.375f,0.375f,b-0.020f,b+0.020f,RoadMark::WhitePaint,alpha);
                }
            }
        };
        if(m_RoadPaintByX.empty() || m_RoadPaintByX.size()!=m_RoadPaintSegments.size()) {
            for(const auto& road:m_RoadPaintSegments) drawRoad(road);
        } else {
            auto& nearby=m_VisibleRoadPaint;
            nearby.clear();
            const auto first=std::lower_bound(m_RoadPaintByX.begin(),m_RoadPaintByX.end(),-paintRadius,
                [this](size_t index,float edge) {return m_RoadPaintSegments[index].x-m_CameraX<edge;});
            for(auto it=first;it!=m_RoadPaintByX.end();++it) {
                const auto& road=m_RoadPaintSegments[*it];
                if(road.x-m_CameraX>paintRadius) break;
                if(fabsf(road.y-m_CameraY)<=paintRadius) nearby.push_back(*it);
            }
            // The paint polygons blend, so keep their original submission order.
            std::sort(nearby.begin(),nearby.end());
            for(size_t index:nearby) drawRoad(m_RoadPaintSegments[index]);
        }
    }
    if(m_Renderer->HasPhotoAssets())
    {
        // Continuous fascia and guardrails follow the same smoothed band
        // as the deck. Posts are sparse and stop at shore approaches.
        int visibleSpan=0;
        for(const BridgeSpan& span:m_BridgeSpans)
        {
            if(span.vehicle) continue;
            float projected[8];
            for(int corner=0;corner<4;++corner)
                WorldToScreen(span.corners[corner*2],
                    span.corners[corner*2+1],
                    &projected[corner*2],&projected[corner*2+1]);
            const float mx=(projected[0]+projected[2]+
                projected[4]+projected[6])*0.25f;
            const float my=(projected[1]+projected[3]+
                projected[5]+projected[7])*0.25f;
            if(fabsf(mx)>m_WindowWidth*0.5f+190.f*WorldContent::kGameplayZoom ||
               fabsf(my)>m_WindowHeight*0.5f+110.f*WorldContent::kGameplayZoom) continue;
            const int sides[][2]={{0,6},{2,4}};
            for(unsigned side=0;side<2;++side)
            {
                if(!(span.shoulderSides&(1u<<side))) continue;
                const auto& edge=sides[side];
                const int a=edge[0],b=edge[1];
                m_Renderer->DrawLine(projected[a],projected[a+1]-3.f,
                    projected[b],projected[b+1]-3.f,3.2f,
                    0.25f,0.28f,0.27f,0.55f);
                m_Renderer->DrawLine(projected[a],projected[a+1]+6.f,
                    projected[b],projected[b+1]+6.f,2.0f,
                    0.41f,0.44f,0.40f,0.74f);
                if(!span.approach && visibleSpan%3==0)
                    m_Renderer->DrawLine(projected[a],
                        projected[a+1]-3.f,projected[a],
                        projected[a+1]+16.f,1.6f,
                        0.38f,0.40f,0.35f,0.73f);
            }
            ++visibleSpan;
        }
    }
    if(m_Renderer->HasPhotoAssets() && !m_BackgroundPilotEnabled) {
        const float uv[]={0.008f,0.008f,0.492f,0.008f,0.492f,0.492f,0.008f,0.492f};
        auto paving=[&](float x0,float y0,float x1,float y1) {
            float corners[8];
            WorldToScreen(x0,y0,&corners[0],&corners[1]);
            WorldToScreen(x1,y0,&corners[2],&corners[3]);
            WorldToScreen(x1,y1,&corners[4],&corners[5]);
            WorldToScreen(x0,y1,&corners[6],&corners[7]);
            m_Renderer->DrawTexturedQuad(corners,uv,0,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,1.f);
        };
        for(int y=cy-radius;y<=cy+radius;++y) for(int x=cx-radius;x<=cx+radius;++x) {
            if(abs(x)>=kWorldExtent-1 || abs(y)>=kWorldExtent-1) continue;
            const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(!m_FacilityAccess[cell] || GetTerrain(x,y)==Terrain::Road || GetTerrain(x,y)==Terrain::Bridge) continue;
            auto joins=[&](int nx,int ny) {
                return m_FacilityAccess[(ny+kWorldExtent)*kWorldSide+nx+kWorldExtent] || GetTerrain(nx,ny)==Terrain::Road;
            };
            paving(x-0.30f,y-0.30f,x+0.30f,y+0.30f);
            if(joins(x+1,y)) paving(x+0.30f,y-0.30f,x+0.53f,y+0.30f);
            if(joins(x-1,y)) paving(x-0.53f,y-0.30f,x-0.30f,y+0.30f);
            if(joins(x,y+1)) paving(x-0.30f,y+0.30f,x+0.30f,y+0.53f);
            if(joins(x,y-1)) paving(x-0.30f,y-0.53f,x+0.30f,y-0.30f);
        }
    }
    if(m_Renderer->HasPhotoAssets() && !m_BackgroundPilotEnabled)
        for(const auto& site:m_Facilities) {
            if(std::abs(site.x-cx)>31 || std::abs(site.y-cy)>31) continue;
            DrawBuildingFootpath(site.x+WorldContent::FacilityAccessOffset(site.type).x,site.y+WorldContent::FacilityAccessOffset(site.type).y+2,0,-1,3);
        }
    if(m_Renderer->HasPhotoAssets() && !m_BackgroundPilotEnabled)
        for(const BuildingParcel& parcel:m_Buildings)
        {
            if(std::abs(parcel.x-cx)>31 || std::abs(parcel.y-cy)>31)
                continue;
            float sx,sy;
            WorldToScreen(float(parcel.x),float(parcel.y),&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+95.f ||
               fabsf(sy)>m_WindowHeight*0.5f+90.f) continue;
            DrawBuildingFootpath(parcel.x,parcel.y,
                parcel.facingX,parcel.facingY,parcel.roadDistance);
        }
    if(m_Renderer->HasPhotoAssets() && m_BackgroundPilotEnabled && m_GroundLightingEnabled) {
        DrawFacadeShadows();
    }
}

namespace
{
void DrawPhotoProp(Renderer* renderer,float sx,float sy,int quadrant,
    float width,float height,float alpha=1.f,int layer=5,
    bool mirror=false,float tint=0.88f)
{
    renderer->DrawGroundShadow(sx+4.f*WorldContent::kGameplayZoom,sy-5.f*WorldContent::kGameplayZoom,
        width*0.72f,13.f*WorldContent::kGameplayZoom,0.48f*alpha);
    renderer->DrawSprite(layer,quadrant,sx,sy-6.f*WorldContent::kGameplayZoom,width,height,
        tint,alpha,mirror);
}
}

void PrototypeWorld::DrawTerrainDecoration(float worldX,float worldY,float sx,float sy)
{
    const int x=int(floorf(worldX+.5f)),y=int(floorf(worldY+.5f));
    const Terrain terrain=GetTerrain(x,y);
    const float n=Noise(x,y,310);
    if(m_Renderer->HasPhotoAssets())
    {
        const float size=Noise(x,y,861);
        const float variety=Noise(x,y,812);
        const float tint=.79f+.19f*Noise(x,y,865);
        const bool mirror=Noise(x,y,863)>.5f;
        auto prop=[&](int layer,int quadrant,float width,float height,float opacity) {
            width*=WorldContent::kGameplayZoom;height*=WorldContent::kGameplayZoom;
            m_Renderer->DrawGroundShadow(sx,sy-2.f*WorldContent::kGameplayZoom,width*.64f,height*.105f,opacity);
            m_Renderer->DrawSprite(layer,quadrant,sx,sy-2.f*WorldContent::kGameplayZoom,width,height,tint,1.f,mirror);
        };
        if(terrain==Terrain::Forest)
        {
            const float scale=.67f+size*.51f;
            if(variety<.055f) prop(23,3,74.f*scale,102.f*scale,.38f);
            else if(variety<.40f) prop(36,0,80.f*scale,143.f*scale,.49f);
            else if(variety<.73f) prop(36,1,115.f*scale,128.f*scale,.48f);
            else if(variety<.82f) prop(36,2,96.f*scale,130.f*scale,.45f);
            else prop(36,3,74.f*scale,141.f*scale,.43f);
        }
        else if(terrain==Terrain::Mountain)
        {
            const bool coastal=WorldContent::WithinCoast(worldX,worldY,26.f,m_Layout);
            const float scale=size>.84f && !coastal?.82f+size*.36f:.32f+size*.51f;
            prop(23,0,79.f*scale,58.f*scale,.36f);
        }
        else
        {
            const float riverClearance=RiverBankClearance(worldX,worldY);
            const bool reeds=riverClearance>1.1f && riverClearance<5.f;
            const float scale=.44f+size*.47f;
            prop(23,reeds?2:1,45.f*scale,(reeds?44.f:33.f)*scale,.29f);
        }
        return;
    }
    if(terrain==Terrain::Forest && n>0.74f)
    {
        LandscapePatch(m_Renderer,sx+8,sy-7,23,8,n,0.025f,0.06f,0.05f,0.48f);
        m_Renderer->DrawLine(sx,sy,sx,sy+29,3.5f,0.30f,0.25f,0.18f);
        const float crown[]={sx-18,sy+23,sx,sy+65,sx+20,sy+19};
        m_Renderer->DrawPolygon(crown,3,0.12f+n*0.05f,0.31f,0.22f);
        m_Renderer->DrawLine(sx-9,sy+32,sx+3,sy+59,1,0.35f,0.47f,0.32f,0.54f);
    }
    else if(terrain==Terrain::Mountain && n>0.60f)
    {
        LandscapePatch(m_Renderer,sx+9,sy-7,30,8,n,0.07f,0.10f,0.11f,0.48f);
        const float ridge[]={sx-25,sy-2,sx-7,sy+14,sx+4,sy+33,sx+26,sy-3};
        m_Renderer->DrawPolygon(ridge,4,0.34f,0.38f,0.38f);
        m_Renderer->DrawLine(sx+4,sy+31,sx+9,sy+8,1.6f,0.55f,0.55f,0.49f,0.7f);
    }
}

void PrototypeWorld::DrawUrbanDebris(int x, int y, float sx, float sy, bool upright)
{
	const float n=Noise(x,y,333);
    if(m_Renderer->HasPhotoAssets())
    {
        int zone=255;
        if(x>=-kWorldExtent && x<=kWorldExtent &&
           y>=-kWorldExtent && y<=kWorldExtent &&
           !m_UrbanZones.empty())
            zone=m_UrbanZones[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
        const float threshold=zone==2?0.83f:
            zone==1?0.87f:zone==3?0.86f:0.90f;
        if(n<threshold) return;
        const float choice=Noise(x,y,335);
        int layer=5,prop=0;
        float width=102.f,height=77.f;
        if(zone==2 && choice>0.40f)
        {
            layer=13;prop=choice>0.77f?2:3;
            width=choice>0.77f?96.f:89.f;height=88.f;
        }
        else if(zone==1 && choice>0.69f)
        {
            layer=13;prop=choice>0.86f?1:2;
            width=choice>0.86f?112.f:96.f;height=86.f;
        }
        else if(zone==3 && choice>0.62f)
        {
            layer=13;prop=2;width=96.f;height=84.f;
        }
        else if(upright && n>0.985f)
            {prop=3;width=87.f;height=145.f;}
        else if(n>0.985f && choice>0.74f)
            {layer=13;prop=1;width=112.f;height=86.f;}
        else if(n>0.985f && choice>0.44f)
            {layer=13;prop=2;width=96.f;height=84.f;}
        else if(n>0.985f)
            {layer=13;prop=3;width=89.f;height=90.f;}
        const float size=0.79f+Noise(x,y,334)*0.30f;
        const bool mirror=Noise(x,y,337)>0.52f;
        DrawPhotoProp(m_Renderer,sx+(Noise(x,y,338)-0.5f)*9.f,
            sy,prop,width*size*0.42f*WorldContent::kGameplayZoom,
            height*size*0.42f*WorldContent::kGameplayZoom,1.f,layer,mirror,
            0.84f+0.10f*Noise(x,y,339));
        return;
    }
	sx+=(n-0.5f)*15;
	sy+=(Noise(x,y,334)-0.5f)*6;
	// Leave scattered dust and small fragments between the larger debris piles.
	if(!upright && n<0.42f)
	{
		LandscapePatch(m_Renderer,sx-6,sy+1,10+n*12,4+n*5,n,0.25f,0.29f,0.30f,0.7f);
		m_Renderer->DrawLine(sx+3,sy+4,sx+13,sy+7,1.5f,0.36f,0.28f,0.23f);
		return;
	}
	// Broken layered alloys, concrete slabs, exposed rebar and severed conduits.
	const float slab[]={sx-24,sy+2,sx-9,sy+13,sx+15,sy+7,sx+22,sy-3,sx-6,sy-9};
	m_Renderer->DrawPolygon(slab,5,0.22f+n*0.08f,0.27f+n*0.06f,0.29f+n*0.06f);
	m_Renderer->DrawLine(sx-19,sy+2,sx-4,sy+8,2,0.43f,0.45f,0.43f);
	m_Renderer->DrawLine(sx-4,sy+8,sx+8,sy+3,1.5f,0.07f,0.11f,0.13f);
	if(upright)
	{
		const float h=35+n*45;
		const float shell[]={sx-13,sy+3,sx+8,sy-3,sx+5,sy+h-13,sx-7,sy+h};
		m_Renderer->DrawPolygon(shell,4,0.18f,0.24f,0.28f);
		m_Renderer->DrawLine(sx-8,sy+9,sx-5,sy+h-4,3,0.39f,0.44f,0.44f);
		m_Renderer->DrawLine(sx-2,sy+h-7,sx+4,sy+h+12,2,0.44f,0.29f,0.20f);
		m_Renderer->DrawLine(sx+2,sy+16,sx+3,sy+30,2,0.12f,0.39f,0.46f);
	}
	else if(n>0.55f)
	{
		m_Renderer->DrawLine(sx-14,sy+10,sx+8,sy+20,4,0.26f,0.30f,0.31f);
		m_Renderer->DrawLine(sx+8,sy+20,sx+20,sy+14,3,0.34f,0.24f,0.18f);
	}
	// Only occasional moss survives in cracks; vegetation is no longer the setting.
	if(n>0.94f)
		LandscapePatch(m_Renderer,sx-13,sy+4,9,4,n,0.19f,0.27f,0.16f,0.7f);
}
int PrototypeWorld::BuildingAt(int x,int y) const
{
    if(x<-kWorldExtent || x>kWorldExtent ||
       y<-kWorldExtent || y>kWorldExtent ||
       m_BuildingCenters.empty()) return -1;
    return m_BuildingCenters[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
}

bool PrototypeWorld::FindBuildingFrontage(int x,int y,
    int* facingX,int* facingY,int* distance,int minimumDistance,int maximumDistance) const
{
    if(GetTerrain(x,y)!=Terrain::Ruin) return false;
    // A photo facade extends past its center tile. Reserve the entire
    // immediate parcel before looking for a street-facing entrance.
    for(int ox=-1;ox<=1;++ox)
        for(int oy=-1;oy<=1;++oy)
        {
            const int px=x+ox,py=y+oy;
            const Terrain ground=GetTerrain(px,py);
            if(ground==Terrain::Road || ground==Terrain::Bridge ||
               ground==Terrain::Water || ground==Terrain::Chasm ||
               ground==Terrain::Mountain) return false;
            if(px>=-kWorldExtent && px<=kWorldExtent &&
               py>=-kWorldExtent && py<=kWorldExtent &&
               (m_FacilityFootprints[(py+kWorldExtent)*kWorldSide+px+kWorldExtent] ||
                m_FacilityAccess[(py+kWorldExtent)*kWorldSide+px+kWorldExtent])) return false;
        }
    const int directions[][2]={{-1,0},{0,-1},{1,0},{0,1}};
    int best=100000;
    bool found=false;
    for(const auto& direction:directions) {
        if(m_Layout>=WorldContent::LayoutVersion::StreetFronts && direction[0]+direction[1]>0) continue;
        for(int step=minimumDistance;step<=maximumDistance;++step)
        {
            const int px=x+direction[0]*step;
            const int py=y+direction[1]*step;
            if(GetTerrain(px,py)!=Terrain::Road || m_RoadClasses[(py+kWorldExtent)*kWorldSide+px+kWorldExtent]==0) continue;
            bool open=true;
            for(int path=1;path<step;++path)
            {
                const int qx=x+direction[0]*path;
                const int qy=y+direction[1]*path;
                const Terrain ground=GetTerrain(qx,qy);
                if((m_Layout>=WorldContent::LayoutVersion::WalkableDistricts && ground==Terrain::Road) ||
                   ground==Terrain::Water || ground==Terrain::Bridge || ground==Terrain::Mountain || ground==Terrain::Chasm)
                    open=false;
                if(qx>=-kWorldExtent && qx<=kWorldExtent &&
                   qy>=-kWorldExtent && qy<=kWorldExtent &&
                   m_FacilityFootprints[(qy+kWorldExtent)*kWorldSide+
                       qx+kWorldExtent]) open=false;
            }
            if(!open) continue;
            const int perpX=-direction[1],perpY=direction[0];
            const int streetSpan=
                int(GetTerrain(px+perpX,py+perpY)==Terrain::Road)+
                int(GetTerrain(px-perpX,py-perpY)==Terrain::Road);
            const int score=step*10-streetSpan*2+
                (direction[0]+direction[1]>0?1:0);
            if(score>=best) continue;
            best=score;
            *facingX=direction[0];
            *facingY=direction[1];
            *distance=step;
            found=true;
        }
    }
    return found;
}

void PrototypeWorld::DrawBuildingFootpath(int x,int y,
    int facingX,int facingY,int distance)
{
    // Ground projection happens before the depth-sorted actors and facades.
    const float pathEnd=float(distance)-0.35f;
    const float pathStart=0.85f;
    const float sideX=-float(facingY)*0.30f;
    const float sideY=float(facingX)*0.30f;
    float walk[8];
    const float fromX=float(x)+facingX*pathStart;
    const float fromY=float(y)+facingY*pathStart;
    const float toX=float(x)+facingX*pathEnd;
    const float toY=float(y)+facingY*pathEnd;
    WorldToScreen(fromX+sideX,fromY+sideY,&walk[0],&walk[1]);
    WorldToScreen(toX+sideX,toY+sideY,&walk[2],&walk[3]);
    WorldToScreen(toX-sideX,toY-sideY,&walk[4],&walk[5]);
    WorldToScreen(fromX-sideX,fromY-sideY,&walk[6],&walk[7]);
    const float pathUv[]={0.008f,0.008f,0.492f,0.008f,
        0.492f,0.492f,0.008f,0.492f};
    const float tint=.88f+(Noise(x/7,y/7,307)*.035f+Noise(x,y,308)*.018f)*1.5f;
    m_Renderer->DrawTexturedQuad(walk,pathUv,0,tint,tint,tint,1.f);
}

void PrototypeWorld::DrawBuilding(int x,int y,float sx,float sy)
{
    const int index=BuildingAt(x,y);
    if(index<0)return;
    const auto& parcel=m_Buildings[index];
    const int model=parcel.model;
    m_Renderer->DrawBuildingModel(model,sx,sy,parcel.facingX,parcel.facingY,
        {WorldContent::TilesToMetres(m_PlayerX-x),WorldContent::TilesToMetres(m_PlayerY-y),
         1.55f+PlayerRenderElevation()},BuildingVisibility(model,index,false));
}

bool PrototypeWorld::StreetPropAt(int x,int y,
    StreetPropSpec* result) const
{
    if(x>=-kWorldExtent && x<=kWorldExtent && y>=-kWorldExtent && y<=kWorldExtent && !m_FacilityAccess.empty() &&
       m_FacilityAccess[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) return false;

    const float prominence=Noise(x,y,101);
    if(GetTerrain(x,y)!=Terrain::Rubble || prominence<.90f) return false;
    if(x>=-kWorldExtent && x<=kWorldExtent &&
       y>=-kWorldExtent && y<=kWorldExtent)
    {
        const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
        if((!m_SidewalkTiles.empty() && m_SidewalkTiles[cell]) ||
           (!m_BuildingFootprints.empty() &&
            m_BuildingFootprints[cell]) ||
           (!m_FacilityFootprints.empty() &&
            m_FacilityFootprints[cell]))
            return false;
    }
    if(x>=-kWorldExtent+1 && x<kWorldExtent &&
       y>=-kWorldExtent+1 && y<kWorldExtent &&
       !m_BuildingAccess.empty())
        for(int oy=-1;oy<=1;++oy)
            for(int ox=-1;ox<=1;++ox)
                if(m_BuildingAccess[(y+oy+kWorldExtent)*kWorldSide+x+ox+kWorldExtent] ||
                   m_FacilityAccess[(y+oy+kWorldExtent)*kWorldSide+x+ox+kWorldExtent]) return false;
    const bool curb=GetTerrain(x+1,y)==Terrain::Road ||
        GetTerrain(x-1,y)==Terrain::Road ||
        GetTerrain(x,y+1)==Terrain::Road ||
        GetTerrain(x,y-1)==Terrain::Road;
    const auto streetClass=[&](int sx,int sy) {
        if(abs(sx)>=kWorldExtent-2 || abs(sy)>=kWorldExtent-2) return 0;
        const int cell=(sy+kWorldExtent)*kWorldSide+sx+kWorldExtent;
        return int(m_RoadClasses[cell]);
    };
    int avenue=0;
    for(int distance=1;distance<=3;++distance) {
        avenue=(std::max)({avenue,streetClass(x+distance,y),streetClass(x-distance,y),
            streetClass(x,y+distance),streetClass(x,y-distance)});
    }
    if(prominence<(avenue?.916f:.978f)) return false;
    // Leave clear intervals between fixtures instead of repeating the same
    // hardware along every spare paving cell.
    for(int oy=-2;oy<=2;++oy) for(int ox=-2;ox<=2;++ox) {
        if(ox*ox+oy*oy>5 || Noise(x+ox,y+oy,101)<=prominence) continue;
        if(GetTerrain(x+ox,y+oy)==Terrain::Rubble) return false;
    }
    const float choice=Noise(x,y,103);
    StreetPropSpec spec={5,0,94.f,70.f,
        0.76f+Noise(x,y,102)*0.32f,
        Noise(x,y,105)>0.5f,0.48f,0.37f};
    if(curb && choice>0.84f)
        {spec.layer=13;spec.quadrant=0;spec.width=140.f;
         spec.height=75.f;spec.lengthRadius=1.24f;
         spec.widthRadius=0.61f;}
    else if(curb && choice>0.67f)
        {spec.quadrant=2;spec.width=118.f;spec.height=86.f;
         spec.lengthRadius=0.92f;spec.widthRadius=0.51f;}
    else if(curb && choice>0.54f)
        {spec.quadrant=3;spec.width=84.f;spec.height=144.f;
         spec.lengthRadius=0.22f;spec.widthRadius=0.22f;}
    else if(choice>0.36f)
        {spec.layer=13;spec.quadrant=2;spec.width=91.f;
         spec.height=79.f;spec.lengthRadius=0.72f;
         spec.widthRadius=0.47f;}
    if(Noise(x,y,814)>0.45f) {
        if(curb && choice>0.67f) {spec.layer=35;spec.quadrant=0;}
        else if(curb && choice>0.54f) {spec.layer=35;spec.quadrant=1;}
        else if(choice>0.36f) {spec.layer=35;spec.quadrant=3;}
        else if(choice<0.20f) {
            spec.layer=35;spec.quadrant=2;spec.width=82.f;spec.height=49.f;
            spec.lengthRadius=0.72f;spec.widthRadius=0.24f;
        }
    }
    const float physicalScale=spec.quadrant==3 && spec.layer==5?0.46f:
        (spec.layer==35 && spec.quadrant==1)?0.46f:
        (spec.layer==35 && spec.quadrant==2)?0.34f:
        (spec.layer==35 && spec.quadrant==3)?0.30f:
        (spec.layer==5 && spec.quadrant==0)?0.30f:0.52f;
    spec.width*=physicalScale*WorldContent::kStreetPropDisplayScale;
    spec.height*=physicalScale*WorldContent::kStreetPropDisplayScale;
    spec.lengthRadius*=physicalScale; spec.widthRadius*=physicalScale;
    // Tall lights belong to wider streets. Inner paved lots primarily use
    // low planters with occasional service cabinets.
    spec.futureKind=avenue?(avenue>=2 && choice<.25f?0:choice<.53f?1:choice<.82f?2:3):
        (choice<.69f?2:3);
    if(spec.futureKind==2) {
        const int district=MonitoringDistrictAt(float(x),float(y));
        if(district>=0 && WorldContent::UrbanFootprintClearance(MonitoringCityForDistrict(district),float(x),float(y),m_Layout)>=12.f)
            spec.futureKind=avenue && choice<.65f?1:3;
    }
    const float lengths[]={.12f,.1f,.5f,.22f},breadths[]={.12f,.1f,.23f,.2f};
    const float heightsMetres[]={6.f,1.f,.65f,1.6f};
    spec.lengthRadius=lengths[spec.futureKind];spec.widthRadius=breadths[spec.futureKind];
    const float length=WorldContent::TilesToMetres(spec.lengthRadius*2.f);
    const float width=WorldContent::TilesToMetres(spec.widthRadius*2.f);
    spec.width=WorldContent::ProjectedWidth(length,width);
    spec.height=WorldContent::ProjectedBuildingHeight(length,width,heightsMetres[spec.futureKind]);
    if(result) *result=spec;
    return true;
}

int PrototypeWorld::FuturePropStateAt(int x,int y) const
{
    auto stage=WorldContent::DevelopmentStage::Ruined;
    for(const auto& site:m_Facilities)
        if(abs(x-site.x)<=WorldContent::FacilityParcelRadius(site.type)+4 &&
           abs(y-site.y)<=WorldContent::FacilityParcelRadius(site.type)+4 && int(site.developmentStage)>int(stage)) stage=site.developmentStage;
    for(const auto& parcel:m_Buildings)
        if(abs(x-parcel.x)<=4 && abs(y-parcel.y)<=4 && int(parcel.developmentStage)>int(stage)) stage=parcel.developmentStage;
    return stage==WorldContent::DevelopmentStage::Ruined?0:stage==WorldContent::DevelopmentStage::Stabilized?1:2;
}

void PrototypeWorld::DrawStreetProp(int x, int y, float sx, float sy, float elapsedSeconds)
{
	const float n=Noise(x,y,101);
    if(m_Renderer->HasPhotoAssets())
    {
        if(abs(x)>kWorldExtent || abs(y)>kWorldExtent ||
           !HasPlacedStreetProp((y+kWorldExtent)*kWorldSide+x+kWorldExtent)) return;
        StreetPropSpec prop;
        if(!StreetPropAt(x,y,&prop)) return;
        if(m_Renderer->HasFutureProps() && prop.futureKind>=0) {
            const int state=m_BackgroundReferenceLook && IsBackgroundPilot(x,y)?2:FuturePropStateAt(x,y);
            float px,py;ActorWorldToScreen(m_PlayerX,m_PlayerY,&px,&py,true);
            const float ground=sy-6.f;
            const float alpha=m_PlayerX+m_PlayerY>x+y+.05f &&
                m_Renderer->SpriteCoversPlayer(8192+prop.futureKind*3+state,0,sx,ground,
                    prop.width*prop.size,prop.height*prop.size,prop.mirror,px,py)? .5f:1.f;
            m_Renderer->DrawGroundShadow(sx,ground,prop.width*prop.size*.65f,10.f,.65f);
            m_Renderer->DrawFutureProp(prop.futureKind,state,sx,ground,prop.width*prop.size,prop.height*prop.size,prop.mirror,alpha);
            return;
        }
        DrawPhotoProp(m_Renderer,sx+(Noise(x,y,104)-0.5f)*8.f,
            sy,prop.quadrant,prop.width*prop.size,
            prop.height*prop.size,1.f,prop.layer,prop.mirror,
            0.82f+0.12f*Noise(x,y,106));
        return;
    }
	const bool settlement=x>m_StartX-9 && x<m_StartX+8 && y>m_StartY-8 && y<m_StartY+9;
	if(settlement && n>0.52f && ((x>=m_StartX-5 && x<=m_StartX-1 && y>=m_StartY+3 && y<=m_StartY+6) ||
            (x>=m_StartX+1 && x<=m_StartX+5 && y>=m_StartY-6 && y<=m_StartY-3)))
	{
		// Small garden plots next to salvaged water jars and a handmade trellis.
		LandscapePatch(m_Renderer,sx,sy,26,12,n,0.25f,0.20f,0.13f);
		for(int row=0;row<3;++row)
		{
			m_Renderer->DrawLine(sx-19+row*10,sy+5-row*4,sx-6+row*10,sy+11-row*4,2,0.38f,0.30f,0.18f);
			LandscapePatch(m_Renderer,sx-12+row*11,sy+9-row*4,6,4,n+row,0.33f,0.43f,0.20f);
		}
		m_Renderer->DrawLine(sx-22,sy,sx-22,sy+21,2,0.47f,0.35f,0.20f);
		m_Renderer->DrawLine(sx-22,sy+20,sx+12,sy+8,1,0.48f,0.42f,0.25f);
		return;
	}
	if(n<0.64f)
	{
		if(n>0.20f) DrawUrbanDebris(x,y,sx,sy,n>0.40f && Noise(x,y,339)>0.48f);
			else
				LandscapePatch(m_Renderer,sx+3,sy+2,17,7,n,0.27f,0.28f,0.28f,0.65f);
		return;
	}
	if(n<0.80f)
	{
		LandscapePatch(m_Renderer,sx-6,sy+2,17,7,n,0.29f,0.32f,0.33f);
		LandscapePatch(m_Renderer,sx+7,sy+4,11,6,n,0.35f,0.34f,0.30f);
		return;
	}
	if(n>0.91f)
	{
		// A derelict transit capsule: rounded hull, dark glass and weeds.
		LandscapePatch(m_Renderer,sx,sy+9,27,13,n,0.29f,0.35f,0.33f);
		LandscapePatch(m_Renderer,sx-3,sy+15,20,7,n,0.07f,0.17f,0.20f);
		m_Renderer->DrawLine(sx-23,sy+3,sx+18,sy-3,3,0.41f,0.30f,0.18f);
		m_Renderer->DrawLine(sx-10,sy+12,sx-5,sy+19,1,0.43f,0.48f,0.43f);
		LandscapePatch(m_Renderer,sx+17,sy+5,10,7,n,0.35f,0.25f,0.19f);
	}
	else
	{
		// Abandoned utility machinery with only an occasional surviving indicator.
		LandscapePatch(m_Renderer,sx,sy+8,17,12,n,0.24f,0.30f,0.28f);
		m_Renderer->DrawLine(sx-14,sy+9,sx-20,sy+24,4,0.32f,0.35f,0.29f);
		m_Renderer->DrawLine(sx-20,sy+24,sx-8,sy+29,3,0.33f,0.36f,0.30f);
		m_Renderer->DrawCircle(sx+6,sy+13,3,8,0.24f,0.56f,0.54f,0.45f+0.15f*sinf(elapsedSeconds));
		LandscapePatch(m_Renderer,sx-9,sy,14,6,n,0.20f,0.25f,0.25f);
	}
}
void PrototypeWorld::DrawCharacter(float screenX, float screenY, bool legacy, bool moving, bool player,float gaitPhase)
{
    const float height=WorldContent::kPlayerScreenHeight;
    if(player) {
        // A ground ring identifies the controlled character against both bright paving and dark roads.
        m_Renderer->BeginActorDepth(screenY,PlayerRenderElevation(),height);
        for(int i=0;i<20;++i) {
            const float a=i*6.2831853f/20.f,b=(i+1)*6.2831853f/20.f;
            const float x0=screenX+cosf(a)*height*.26f,y0=screenY+sinf(a)*height*.088f;
            const float x1=screenX+cosf(b)*height*.26f,y1=screenY+sinf(b)*height*.088f;
            m_Renderer->DrawLine(x0,y0,x1,y1,2.f,.04f,.13f,.14f);
            m_Renderer->DrawLine(x0,y0,x1,y1,1.f,.36f,1.f,.87f);
        }
        m_Renderer->EndActorDepth();
    }
    if(player) {
        if(m_Renderer->DrawPlayerModel(screenX,screenY,PlayerRenderElevation(),m_PlayerMotion,
            m_PlayerFacing,m_PlayerGaitPhase,m_Interior.model<0,
            m_PreviousPlayerMotion,m_PreviousPlayerPhase,m_PlayerTransition)) return;
    }
    const float bob=moving?sinf((player?m_PlayerGaitPhase:gaitPhase)*6.283185f)*WorldContent::ProjectedHeight(.035f):0.f;
    if(m_Renderer->HasPhotoAssets())
    {
        if(player && m_Renderer->HasPlayerAnimation())
            m_Renderer->DrawPlayerShadow(screenX,screenY,height,m_Interior.model<0);
        else m_Renderer->DrawGroundShadow(screenX,screenY,6.8f,3.9f,0.65f);
        if(player && m_Renderer->HasPlayerAnimation()) {
            m_Renderer->DrawPlayerSprite(screenX,screenY,height,PlayerRenderElevation());
            return;
        }
        m_Renderer->DrawSprite(7,player?0:1,
            screenX,screenY+bob,
            height*1.5f,height,
            legacy?0.93f:1.f);
        return;
    }
    m_Renderer->SetObjectScale(screenX,screenY,height/69.f);
    screenY+=29.f;
    const float coatR=legacy?0.50f:0.19f;
    const float coatG=legacy?0.28f:0.43f;
    const float coatB=legacy?0.49f:0.45f;
    LandscapePatch(m_Renderer,screenX+3,screenY-29,17,6,1.f,
        0.025f,0.045f,0.05f,0.56f);
    // Boots and legs sit behind the coat.
    m_Renderer->DrawLine(screenX-6,screenY-13+bob,screenX-8,screenY-29+bob,
        5,0.09f,0.12f,0.14f);
    m_Renderer->DrawLine(screenX+6,screenY-13+bob,screenX+9,screenY-29+bob,
        5,0.08f,0.11f,0.12f);
    m_Renderer->DrawLine(screenX-9,screenY-29+bob,screenX-14,screenY-31+bob,
        5,0.10f,0.10f,0.10f);
    m_Renderer->DrawLine(screenX+9,screenY-29+bob,screenX+14,screenY-31+bob,
        5,0.10f,0.10f,0.10f);
    m_Renderer->DrawRect(screenX+12,screenY+1+bob,13,26,
        0.16f,0.23f,0.24f);
    const float coat[]={screenX-12,screenY+17+bob,screenX+13,screenY+15+bob,
        screenX+14,screenY-17+bob,screenX-13,screenY-16+bob};
    m_Renderer->DrawPolygon(coat,4,coatR,coatG,coatB);
    const float side[]={screenX+4,screenY+15+bob,screenX+13,screenY+15+bob,
        screenX+14,screenY-17+bob,screenX+4,screenY-15+bob};
    m_Renderer->DrawPolygon(side,4,coatR*0.58f,coatG*0.65f,coatB*0.70f);
    m_Renderer->DrawLine(screenX-12,screenY+8+bob,screenX-17,screenY-7+bob,
        6,coatR*0.7f,coatG*0.7f,coatB*0.7f);
    m_Renderer->DrawLine(screenX+10,screenY+7+bob,screenX+16,screenY-8+bob,
        6,coatR*0.55f,coatG*0.58f,coatB*0.60f);
    m_Renderer->DrawLine(screenX-5,screenY+16+bob,screenX+4,screenY-13+bob,
        2,0.60f,0.54f,0.37f);
    m_Renderer->DrawCircle(screenX,screenY+27+bob,10.f,16,
        0.67f,0.57f,0.46f);
    const float hood[]={screenX-11,screenY+26+bob,screenX-7,screenY+40+bob,
        screenX+7,screenY+40+bob,screenX+11,screenY+25+bob};
    m_Renderer->DrawPolygon(hood,4,coatR*0.65f,coatG*0.65f,coatB*0.67f);
    m_Renderer->DrawLine(screenX-5,screenY+26+bob,screenX+4,screenY+24+bob,
        1.2f,0.20f,0.18f,0.17f);
    m_Renderer->DrawRect(screenX+13,screenY-1+bob,4,6,
        legacy?0.87f:0.20f,legacy?0.40f:0.70f,0.70f);
    m_Renderer->DrawCircle(screenX,screenY+40+bob,15,18,
        legacy?0.60f:0.18f,legacy?0.25f:0.52f,0.61f,0.09f);
}
std::array<int,6> PrototypeWorld::GetHudValues() const
{
	return {{static_cast<int>(m_Health),static_cast<int>(m_Stamina),static_cast<int>(m_Thirst),static_cast<int>(m_Contamination),int(m_Satiety),int(m_Fatigue)}};
}

const std::wstring& PrototypeWorld::GetEquipmentText() const
{
    bool warning=false,strike=false;
    for(const auto& guard:m_Guards) if(guard.target==PlayerTarget) {
        warning=warning || guard.state!=GuardState::Idle;
        strike=strike || guard.state==GuardState::Windup;
    }
    const auto prompt=GetInteractionPrompt();
    const std::array<int,8> state={{m_HasGun,m_HasKnife,m_Ammo,m_AmmoReserve,m_Reloading,
        strike?2:warning?1:0,m_Interior.model>=0,m_PlayerFloor}};
    if(!m_EquipmentLabel.empty() && state==m_EquipmentState && prompt==m_EquipmentPrompt)
        return m_EquipmentLabel;
    m_EquipmentState=state;
    m_EquipmentPrompt=prompt;
	std::wstring text=m_HasGun?L"권총  "+std::to_wstring(m_Ammo)+L" / "+std::to_wstring(m_AmmoReserve):(m_HasKnife?L"전투 칼":L"맨손");
	if(m_Reloading) text+=L" · 장전 중";
    if(strike) text+=L"\n공격 임박 · 왼쪽 Ctrl 방어 또는 이탈";
    else if(warning) text+=L"\n경비 구역 · 거리를 벌리세요";
	if(m_Interior.model>=0) {
		text+=L"\n건물 "+std::to_wstring(m_PlayerFloor+1)+L"층 · WASD 이동";
		if(!prompt.empty()) text+=L"\n"+prompt;
		return m_EquipmentLabel=text+L"\nF 물품 얻기  B 배낭·사용  Shift+R 수면";
	}
	if(!prompt.empty()) text+=L"\n"+prompt;
	return m_EquipmentLabel=text+L"\nF1 조작  F5 저장  F9 이어하기\nF 물품 얻기  B 배낭·사용  V 보관\nQ 조사  E 행동  K 학습  I 주민\nY 인계  P 연구  U 전수  H 위치";
}

void PrototypeWorld::DismissDialogue()
{
    m_BagOpen=false;m_FeedbackItem=-1;
	m_InspectionPanel=false;
	m_DialogueRemaining=0.f;
	m_DialogueText.clear();
	m_DialoguePages.clear();
	m_DialoguePage=0;
}
