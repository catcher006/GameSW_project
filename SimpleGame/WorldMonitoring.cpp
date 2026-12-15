#include "stdafx.h"
#include "PrototypeWorld.h"
#include "FacilityArtRules.h"
#include "BuildingModel.h"
#include "BuildingMapMetadata.h"
#include "FacilityBalance.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <numeric>
#include <sstream>
#include <thread>

namespace {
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
    if(district<0) district=MonitoringDistrictAt(m_PlayerX,m_PlayerY,city);
    if(type=="pump_restored") MarkProgress(city,Milestone::Water);
    if(type=="workshop_powered") MarkProgress(city,Milestone::Power);
    if(type=="knowledge_shared") MarkProgress(city,Milestone::Knowledge);
    if(type=="player_succeeded") MarkProgress(city,Milestone::Succession);
    m_Monitor.Record(city,district,m_WorldSeconds,type,message);
}

void PrototypeWorld::MarkProgress(int city,Milestone kind)
{
    if(city<0 || city>=int(m_CityWorkshops.size())) return;
    for(const auto& e:m_Landmarks)
        if(e.kind==kind && (kind==Milestone::Succession?e.person==m_ControlledResident:e.city==city)) return;
    m_Landmarks.push_back({m_WorldSeconds,city,m_ControlledResident,kind});
}

std::string PrototypeWorld::Monitor::RecentChanges(int city,int limit) const
{
    if(city<0 || city>=int(history.size())) return {};
    const auto& local=history[city];
    std::string summary;
    for(auto it=local.rbegin();it!=local.rend() && limit>0;++it,--limit)
        summary+="\n"+std::to_string(1+int(DayLighting::WorldDay(it->time)))+"일차 "+
            std::to_string(int(DayLighting::WorldHour(it->time)))+"시 · "+it->message;
    return summary;
}

void PrototypeWorld::Monitor::Record(int city,int district,float time,const std::string& type,const std::string& message) {
    // Player-visible history outlives the monitoring stream, including after a load.
    if(city>=0 && city<int(history.size()) && !message.empty() && message.size()<=2048 &&
       (type=="resident_died" || type=="resident_buried" || type=="resident_aid" ||
        type=="workshop_inherited" || type=="resident_exchange" || type=="resident_work_trade" ||
        type=="resident_meal_trade" || type=="missing_property" || type=="crate_produced" ||
        type=="found_supplies" || type=="resident_reserve_trade" || type=="neighbor_reunion" ||
        type=="player_succeeded" || type=="promise_broken" || type=="knowledge_shared" ||
        type=="pump_restored" || type=="neighbor_aid" || type=="unpaid_crop" ||
        type=="workshop_powered" || type=="shaft_assembled" || type=="drill_built")) {
        auto& local=history[city];
        if(local.size()>=HistoryLimit) local.erase(local.begin());
        local.push_back({time,message});
    }
    // Keep a bounded recent history for each city, including quiet cities.
    int count=0;
    for(const auto& e:events) if(e.city==city) ++count;
    if(count>=100) {
        auto it=std::find_if(events.begin(),events.end(),[city](const MonitorEvent& e){return e.city==city;});
        events.erase(it);
    }
    events.push_back({++eventId,city,time,type,message,district});
}

struct PrototypeWorld::Monitor::Map {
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

struct PrototypeWorld::Monitor::Snapshot {
    std::shared_ptr<Map> map;
    std::array<City,10> m_Cities;
    std::vector<Village> m_Villages;
    struct Resident {
        int village,role,relationship,meals,materials,crops,home,personalKnowledge,workDone,workDestination,floor;
        float worldX,worldY,machineRecovery;
        bool walking,hasRoute;
        InteriorTarget interior;
        std::vector<std::string> knownNews;
        int id;
    };
    std::vector<Resident> m_Residents;
    std::vector<MonitorEvent> m_MonitorEvents;
    std::vector<Map::FeatureState> features;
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
    void WriteFeatures(std::ostream& out,const std::vector<Map::FeatureState>& values,bool changes) const;
    std::string StaticJson() const;
    void PrepareMetadata() const;
};

PrototypeWorld::Monitor::Snapshot PrototypeWorld::Monitor::Capture(const PrototypeWorld& world) const {
    std::vector<Map::FeatureState> features;
    features.reserve(world.m_Facilities.size()+world.m_Buildings.size());
    for(const auto& f:world.m_Facilities) {
        const int flags=int(f.exteriorObserved||f.signRead||f.inspected) | (int(f.inspected)<<1) | (int(f.studied)<<2);
        features.push_back({f.stock.resourceTaken,flags,f.developmentStage});
    }
    for(const auto& b:world.m_Buildings) features.push_back({b.damage,0,b.developmentStage});
    if(!this->map) {
        auto initial=std::make_shared<Map>();
        FILETIME created,exited,kernel,user;
        GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user);
        static std::atomic<unsigned long long> generation{0};
        initial->revision=std::to_string(GetCurrentProcessId())+"-"+std::to_string(created.dwHighDateTime)+"-"+
            std::to_string(created.dwLowDateTime)+"-"+std::to_string(++generation);
        initial->facilities=world.m_Facilities;
        initial->buildings=world.m_Buildings;
        initial->initial=features;
        initial->catalog=MonitoringBuildingCatalog(world.m_Layout);
        initial->terrain=world.m_Terrain;
        initial->roads=world.m_RoadClasses;
        for(size_t at=0;at<initial->terrain.size();++at) {
            auto& terrain=initial->terrain[at];
            if((terrain==Terrain::Road || terrain==Terrain::Bridge) &&
               (!initial->roads[at] || world.m_BridgeApproachPaving[at])) terrain=Terrain::Rubble;
        }
        this->map=std::move(initial);
    }
    const auto timestamp=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::array<int,29> machines{};
    for(const auto& guard:world.m_Guards)
        if(guard.district>=0 && size_t(guard.district)<machines.size()) ++machines[guard.district];
    std::vector<Snapshot::Resident> residents;
    residents.reserve(world.m_Residents.size());
    for(int i=0;i<int(world.m_Residents.size());++i) {
        const auto& n=world.m_Residents[i];
        if(!n.IsAutonomous()) continue;
        residents.push_back({n.village,n.role,n.relationship,n.meals,n.belongings[0],n.belongings[5]+n.pantry,
            n.home,n.personalKnowledge,n.workDone,n.workDestination,n.floor,n.worldX,n.worldY,n.machineRecovery,
            n.walking,!n.workRoute.empty(),n.interior,n.knownNews,i});
    }
    return {this->map,world.m_Cities,world.m_Villages,std::move(residents),events,std::move(features),
        world.m_WorldSeed,world.m_Layout,world.PlayableExtentX(),world.PlayableExtentY(),
        world.m_WorldSeconds,world.m_PlayerX,world.m_PlayerY,world.m_Guards,
        machines,world.m_Interior,
        world.m_PlayerFloor,world.m_PlayerElevation,timestamp};
}

std::string PrototypeWorld::GetMonitoringJson() const {
    return m_Monitor.Capture(*this).ToJson();
}

std::string PrototypeWorld::Monitor::Snapshot::ToJson(bool split) const {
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
    static const char* roles[]={"보급 담당","식량 담당","기술 연구자"};
    for(size_t i=0;i<m_Residents.size();++i) {
        if(i) out << ','; const auto& n=m_Residents[i];
        const int facilityCount=int(map->facilities.size());
        std::string destinationId;
        if(n.walking && n.hasRoute && n.workDestination>=0) {
            const bool facility=n.workDestination<facilityCount;
            destinationId=(facility?"facility-":"building-")+std::to_string(facility?n.workDestination:n.workDestination-facilityCount);
        }
        out << "{\"id\":" << MonitorQuote("npc-"+std::to_string(n.id)) << ",\"name\":" << MonitorQuote(PrototypeWorld::ResidentGivenName(n.id))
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
        else if(targeting && g.target>=0 && std::any_of(m_Residents.begin(),m_Residents.end(),[&](const auto& n) {
            return n.id==g.target;
        })) targetId="npc-"+std::to_string(g.target);
        if(i) out << ',';
        out << "{\"id\":" << MonitorQuote("machine-"+std::to_string(i))
            << ",\"role\":" << MonitorQuote(g.patrol?"순찰 경비":"시설 경비")
            << ",\"state\":" << MonitorQuote(g.disabled?(g.salvaged?"회수 완료":"가동 정지"):g.patrol && g.state==GuardState::Idle?"순찰":states[int(g.state)])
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

void PrototypeWorld::Monitor::Snapshot::WriteFeatures(std::ostream& out,
    const std::vector<Map::FeatureState>& values,bool changes) const {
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

std::string PrototypeWorld::Monitor::Snapshot::StaticJson() const {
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

void PrototypeWorld::Monitor::Snapshot::PrepareMetadata() const {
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

struct PrototypeWorld::Monitor::Publisher {
    std::mutex mutex;
    std::condition_variable ready;
    std::unique_ptr<Snapshot> pending;
    bool stopping=false;
    std::thread worker;

    Publisher() : worker([this] { WriteSnapshots(); }) {}

    ~Publisher() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping=true;
        }
        ready.notify_one();
        worker.join();
    }

    void Submit(Snapshot snapshot) {
        auto latest=std::make_unique<Snapshot>(std::move(snapshot));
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
            std::unique_ptr<Snapshot> snapshot;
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

PrototypeWorld::Monitor::Monitor() = default;
PrototypeWorld::Monitor::~Monitor() = default;

void PrototypeWorld::PublishMonitoringSnapshot() {
    m_Monitor.Publish(*this);
}

void PrototypeWorld::Monitor::Publish(const PrototypeWorld& world) {
    if(!publisher) publisher=std::make_unique<Publisher>();
    publisher->Submit(Capture(world));
}
