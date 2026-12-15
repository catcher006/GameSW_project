#include "stdafx.h"
#include "WorldArchive.h"

namespace WorldSaveDetail {
uint32_t Checksum(const std::string& payload) {
    uint32_t result=2166136261u;
    for(unsigned char c:payload) result=(result^c)*16777619u;
    return result;
}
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

using namespace WorldSaveDetail;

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
    if(!m_ArrivalSources.empty()) {
        payload<<"ARRIVALS "<<m_ArrivalSources.size()<<' ';
        for(int source:m_ArrivalSources) archive(source);
    }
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
        for(int i=0;i<int(m_Residents.size());++i) {
            auto& w=m_Residents[i].weapons;
            if(!w.hasGun && !w.reserve) continue;
            payload<<"\nGEAR ";
            archive(i,w.hasGun,w.ammo,w.reserve,w.reloading,w.reloadRemaining);
        }
        for(int i=0;i<int(m_Guards.size());++i) {
            auto& g=m_Guards[i];
            if(g.disabled && g.respawnAt>=0.f) {
                payload<<"\nRESPAWN ";
                archive(i,g.respawnAt);
            }
            if(!g.locked || g.disabled || (g.state!=GuardState::Windup && g.flash<=0)) continue;
            payload<<"\nAREA ";
            size_t count=g.struck.size();
            archive(i,g.markX,g.markY,g.flash,count);
            for(int id:g.struck) archive(id);
        }
        return archive.good() && WriteSaveFile(path,payload.str());
    };
    const bool ok=write();
    if(automatic && ok) return true;
    SetDialogue(ok?"저장했습니다.":"[저장 실패] 저장 경로와 여유 공간을 확인하세요.");
    return ok;
}
