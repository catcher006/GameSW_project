#include "stdafx.h"
#include "PrototypeWorld.h"
#include <Windows.h>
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
}

template<class Archive> bool PrototypeWorld::ArchiveProgress(Archive& a)
{
    a(m_PlayerX,m_PlayerY,m_PlayerFloor,m_PlayerElevation,m_PlayerUsesBuildingSurface,m_PlayerFacing,
      m_Health,m_Stamina,m_Thirst,m_Contamination,m_ExerciseDistance,m_CombatExperience,m_SurvivalExperience,
      m_CombatLevel,m_SurvivalLevel,m_Ammo,m_AmmoReserve,m_WeaponUpgradeLevel,m_HasKnife,m_HasGun,
      m_Reloading,m_ReloadRemaining,m_BossHealth,m_BossAttackCooldown,m_BossDefeated,m_NpcConversationCount,
      m_WorldSeconds,m_GatherReadyAt,m_HasGatheringTool,m_CrateWorkshop,m_PublicKnowledge,m_PlayerDiscovery,
      m_KnowsMorse,m_KnowsEnglish,m_RadioCount,m_MorseCount,m_JournalIndex);
    auto target=[&](InteriorTarget& t) {
        a(t.model,t.x,t.y,t.facingX,t.facingY,t.facility,t.index);
        return a.good() && (t.model==-1 || (t.model>=0 && t.model<ModularBuildings::Count && t.index>=0 &&
            size_t(t.index)<(t.facility?m_Facilities.size():m_Buildings.size())));
    };
    if(!target(m_Interior) || m_CrateWorkshop< -1 || m_CrateWorkshop>=int(m_Facilities.size()+m_Buildings.size())) return false;
    for(auto& value:m_Resources) a(value);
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
        if(a.reading()) {
            unsigned key=unsigned(motion.target.index)*2u+unsigned(motion.target.facility);
            if(!m_InteriorDoors.emplace(key,motion).second) return false;
        }
    }
    return a.good();
}

bool PrototypeWorld::SaveGame(const std::wstring& path)
{
    std::ostringstream payload;
    payload<<std::setprecision(std::numeric_limits<float>::max_digits10)<<m_WorldSeed<<' ';
    ProgressArchive archive(payload);
    bool ok=false;
    if(!path.empty() && ArchiveProgress(archive)) {
        int pumpState=static_cast<int>(m_PumpState);
        archive(m_WaterInspected,m_WaterServings,pumpState,m_PumpReserve);
        int guard=static_cast<int>(m_GuardState);
        archive(guard,m_GuardTimer,m_GuardOffset);
        archive(m_GuardTarget);
        for(auto& npc:m_Residents) archive(npc.machineRecovery);
        const auto data=payload.str();
        const auto temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
        file<<"REASCEND-5 "<<Checksum(data)<<'\n'<<data;
        file.close();
        ok=bool(file) && MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if(!ok) DeleteFileW(temporary.c_str());
    }
    SetDialogue(ok?"[저장] 현재 월드를 저장했습니다. 다음 실행에서도 F9로 이어갈 수 있습니다.":"[저장 실패] 저장 경로와 여유 공간을 확인하세요.");
    return ok;
}

std::unique_ptr<PrototypeWorld> PrototypeWorld::LoadGame(const std::wstring& path,Renderer* renderer,int width,int height)
{
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if(!file || file.tellg()>16*1024*1024) return {};
    file.seekg(0);
    std::string version;
    uint32_t hash=0,seed=0;
    if(!(file>>version>>hash) || (version!="REASCEND-1" && version!="REASCEND-2" && version!="REASCEND-3" && version!="REASCEND-4" && version!="REASCEND-5") || file.get()!='\n') return {};
    std::string data((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    if(Checksum(data)!=hash) return {};
    std::istringstream input(data);
    if(!(input>>seed)) return {};
    auto world=std::make_unique<PrototypeWorld>(renderer,width,height,seed);
    ProgressArchive archive(input);
    if(!world->ArchiveProgress(archive)) return {};
    if(version!="REASCEND-1") {
        archive(world->m_WaterInspected,world->m_WaterServings);
        if(!archive.good() || world->m_WaterServings<0 || world->m_WaterServings>8) return {};
    }
    if(version=="REASCEND-3" || version=="REASCEND-4" || version=="REASCEND-5") {
        int state=0;
        archive(state,world->m_PumpReserve);
        if(!archive.good() || state<0 || state>static_cast<int>(PumpState::Operational) ||
           world->m_PumpReserve<0 || world->m_PumpReserve>8) return {};
        world->m_PumpState=static_cast<PumpState>(state);
    }
    if(version=="REASCEND-4" || version=="REASCEND-5") {
        int guard=0;
        archive(guard,world->m_GuardTimer,world->m_GuardOffset);
        if(!archive.good() || guard<0 || guard>static_cast<int>(GuardState::Recovering) ||
           !(world->m_GuardTimer>=0.f && world->m_GuardTimer<=5.f) ||
           !(world->m_GuardOffset>=0.f && world->m_GuardOffset<=1.f)) return {};
        world->m_GuardState=static_cast<GuardState>(guard);
        world->m_GuardTarget=guard==0?NoTarget:PlayerTarget;
    }
    if(version=="REASCEND-5") {
        archive(world->m_GuardTarget);
        if(!archive.good() || world->m_GuardTarget<NoTarget ||
           world->m_GuardTarget>=int(world->m_Residents.size()) ||
           (world->m_GuardState!=GuardState::Idle && world->m_GuardTarget==NoTarget)) return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.machineRecovery);
            if(!archive.good() || !(npc.machineRecovery>=0.f && npc.machineRecovery<=8.f)) return {};
        }
    }
    if(!(input>>std::ws).eof()) return {};
    world->m_CameraX=world->m_PlayerX;
    world->m_CameraY=world->m_PlayerY;
    world->RebuildSceneGraph();
    for(size_t i=0;i<world->m_Loot.size();++i)
        world->m_SceneGraph.FindActor(world->m_LootActors[i])->SetEnabled(!world->m_Loot[i].collected);
    world->m_SceneGraph.FindActor(world->m_BossActor)->SetEnabled(!world->m_BossDefeated);
    world->RefreshLocation();
    world->SetDialogue("[이어하기] 저장한 월드를 불러왔습니다.");
    return world;
}

void PrototypeWorld::ReportLoadFailure()
{
    SetDialogue("[이어하기] 저장 파일이 없거나 읽을 수 없습니다. 현재 월드에서 계속합니다.");
}
