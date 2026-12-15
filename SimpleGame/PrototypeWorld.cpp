#include "stdafx.h"
#include <numeric>
#include "PrototypeWorld.h"
#include "Backpack.h"
#include "FacilityArtRules.h"
#include "WorldBackground.h"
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
#include <tuple>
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

constexpr int exchangeGoods[]={ItemArt::Water,ItemArt::Crop,ItemArt::Ration,ItemArt::MedicalSupplies,
    ItemArt::Wood,ItemArt::Scrap,ItemArt::MachinePart,ItemArt::Fiber};
constexpr int kBarterItems[]={ItemArt::Crop,ItemArt::Wood,ItemArt::MachinePart,ItemArt::Scrap,ItemArt::Water};

float UpdateHumanFatigue(float fatigue,float dt,bool moving,bool sleeping) {
    return sleeping?fmaxf(0.f,fatigue-dt*2.f):fminf(100.f,fatigue+dt*(moving?.1f:.04f));
}

unsigned DoorKey(bool facility,int index) {
    return unsigned(index)*2u+unsigned(facility);
}

}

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

struct PrototypeWorld::PreviousScene {
    BackgroundRequest key{};
    PreparedBackground data;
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
    m_RenderIndex.Build(m_Buildings,m_RoadPaintSegments);
    m_BackgroundPreparer=std::make_unique<BackgroundPreparer>();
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
        m_RenderIndex.SelectBuildings(m_Buildings,centerX,centerY,radius,m_RenderIndex.buildingCandidates);
        for(int index:m_RenderIndex.buildingCandidates) {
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
	const float kPlayerSpeed = PlayerMotion::WalkSpeed;
	const int kChunkTileSize = 16;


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
    AssignStarterHome();
    if(expandPopulation) ClearHomePatrols();
    PlaceWaterStation();
    PlaceOutletFixtures();
    InitializeTransit();
    InitializeStreetscape();
	RebuildSceneGraph();
	RecordMonitorEvent(m_StartCity,"world_started","월드 생성 및 정착 시작");
}

// Rebuild the old eight serialized slots in a deterministic home-local layout.
// Only the collected flags survive migration from street pickups.
void PrototypeWorld::PlaceStarterObjects()
{
    m_StarterPlaced=false;
    if(m_StarterHome<0) return;
    const auto home=HomeEntrance(m_StarterHome);
    if(home.model<0) return;
    const auto* layout=BuildingInterior::Get(home.model);
    const auto* model=ModularBuildings::Get(home.model);
    if(!layout || !model) return;
    std::array<CameraProjection::Point,5> positions{};
    size_t n=0;
    const auto lo=model->bounds.minimum,hi=model->bounds.maximum;
    // Prefer two walls over the doorway or central circulation area.
    for(float inset:{1.15f,1.85f,2.65f}) {
        for(int axis:{0,1}) for(int side:{-1,1}) {
            for(float u=(axis?lo.y:lo.x)+1.2f;u<(axis?hi.y:hi.x)-1.f && n<positions.size();u+=.47f) {
                const float x=axis?(side<0?lo.x+inset:hi.x-inset):u;
                const float y=axis?u:(side<0?lo.y+inset:hi.y-inset);
                if(std::hypot(x-layout->entry.x,y-layout->entry.y)<2.f) continue;
                int floor;float z;
                if(!layout->TryMove(x,y,layout->entry.z,z,0.f,&floor) || floor!=0 ||
                   !layout->IsFlatInteriorSpot({x,y,z},0) || (n && std::abs(z-positions[0].z)>.025f)) continue;
                bool free=true;
                for(size_t j=0;j<n;++j)
                    if(std::hypot(x-positions[j].x,y-positions[j].y)<2.18f) free=false;
                for(float xoff:{-.82f,.82f}) for(float yoff:{-.39f,.39f}) {
                    const auto p=ModularBuildings::InverseRotate({xoff,yoff,0},home.facingX,home.facingY);
                    if(!layout->IsFlatInteriorSpot({x+p.x,y+p.y,z},0)) free=false;
                }
                if(free) positions[n++]={x,y,z};
            }
        }
    }
    if(n<positions.size()) return;
    m_StarterElevation=positions[0].z;
    for(size_t i=0;i<n;++i) {
        const auto r=ModularBuildings::Rotate(positions[i],home.facingX,home.facingY);
        const float x=home.x+WorldContent::MetresToTiles(r.x),y=home.y+WorldContent::MetresToTiles(r.y);
        if(!i) m_CachePosition={x,y,m_StarterElevation};
        else for(int side=0;side<2;++side) {
            auto& item=m_Loot[2*(i-1)+side];
            item.worldX=x+WorldContent::MetresToTiles(side?.395f:-.395f);
            item.worldY=y;
        }
    }
    m_StarterPlaced=true;
}

bool PrototypeWorld::StarterItemsVisible() const
{
    return m_StarterPlaced && m_PlayerFloor==0 && m_Interior.model>=0 &&
        HomeAddress(m_Interior)==m_StarterHome && IsPlayersHome(m_StarterHome);
}

bool PrototypeWorld::StarterObjectsClear(float x,float y,float halfWidth,float halfDepth) const
{
    if(!StarterItemsVisible()) return true;
    auto overlaps=[&](float wx,float wy) {
        const auto p=InteriorLocalPosition(m_Interior,wx,wy,m_StarterElevation);
        return std::abs(p.x-x)<halfWidth+.6f && std::abs(p.y-y)<halfDepth+.6f;
    };
    if(overlaps(m_CachePosition.x,m_CachePosition.y)) return false;
    for(const auto& item:m_Loot) if(overlaps(item.worldX,item.worldY)) return false;
    return true;
}

bool PrototypeWorld::InStarterReach(float x,float y) const
{
    if(!StarterItemsVisible() || std::abs(m_PlayerElevation-m_StarterElevation)>.3f ||
       WorldContent::TilesToMetres(std::hypot(x-m_PlayerX,y-m_PlayerY))>1.3f) return false;
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    const float door=DoorProgress(m_Interior.facility,m_Interior.index);
    for(int j=0;j<=12;++j) {
        const float t=j/12.f;
        if(layout->BlocksConversation(InteriorLocalPosition(m_Interior,m_PlayerX+(x-m_PlayerX)*t,
            m_PlayerY+(y-m_PlayerY)*t,m_StarterElevation),door)) return false;
    }
    return true;
}

void PrototypeWorld::StartAtHome()
{
    if(m_StarterHome<0 || m_ControlledResident>=0) return;
    const auto home=HomeEntrance(m_StarterHome);
    if(home.model<0) return;
    const auto* layout=BuildingInterior::Get(home.model);
    if(!layout) return;
    const auto e=layout->entry;
    CameraProjection::Point start{};
    bool found=false;
    for(float depth:{2.4f,1.8f,3.f,1.2f}) {
        const float x=e.x,y=e.y+depth;
        int floor;float z;
        if(layout->TryMove(x,y,e.z,z,0.f,&floor) && floor==0 && layout->IsFlatInteriorSpot({x,y,z},0)) {
            start={x,y,z};found=true;break;
        }
    }
    if(!found) return;
    m_Interior=home;m_PlayerFloor=0;
    CameraProjection::Point bedside;
    if(FindBedApproach(bedside)) start=bedside;
    const auto offset=ModularBuildings::Rotate(start,home.facingX,home.facingY);
    m_PlayerX=m_CameraX=home.x+WorldContent::MetresToTiles(offset.x);
    m_PlayerY=m_CameraY=home.y+WorldContent::MetresToTiles(offset.y);
    m_PlayerElevation=start.z;m_PlayerUsesBuildingSurface=true;
    SyncSceneActors();
    m_SceneGraph.Cull(m_CameraX,m_CameraY,kChunkTileSize,ActiveChunkRadius());
    SetDialogue("내 거처  ·  "+WorkSiteAddress(m_StarterHome)+"\nWASD 이동   ·   E 행동   ·   Tab 메뉴");
}

void PrototypeWorld::RebuildSceneGraph()
{
    PlaceStarterObjects();
	m_SceneGraph.Clear();
	m_FacilityActors.clear();
	m_ResidentActors.clear();

	m_PlayerActor = m_SceneGraph.AddActor(ActorType::Player, m_PlayerX, m_PlayerY);
	m_EquipmentCacheActor = m_SceneGraph.AddActor(ActorType::EquipmentCache, m_CachePosition.x,m_CachePosition.y);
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
        const auto actor=m_SceneGraph.AddActor(ActorType::Resident,resident.worldX,resident.worldY);
        m_ResidentActors.push_back(actor);
        if(!resident.IsAutonomous()) m_SceneGraph.FindActor(actor)->SetEnabled(false);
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
    return (std::max)(30,int(ceilf(m_WindowWidth/((4.f*WorldContent::kTileHalfWidthPixels))+m_WindowHeight/((4.f*WorldContent::kTileHalfHeightPixels))))+12);
}
int PrototypeWorld::ActiveChunkRadius() const
{
    return (VisibleTileRadius()+kChunkTileSize-1)/kChunkTileSize;
}
void PrototypeWorld::Resize(int width,int height)
{
    if(width<=0 || height<=0) return;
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

float PrototypeWorld::PhysicalEffort(float base) const
{
    return base*(m_Thirst<kLowNeed?1.5f:1.f)*(m_InjurySite==1 && m_WoundRestRemaining>0.f?1.25f:1.f);
}

void PrototypeWorld::ApplyPlayerDamage(float amount)
{
    if(IsIncapacitated()) return;
    if(amount>0) {
        m_Sounds.emit(GameSound::Cue::Hurt);
        m_Stress=fminf(100.f,m_Stress+amount*.6f);
        if(amount>=1.f) CancelCrafting();
    }
    m_Health=fmaxf(0.f,m_Health-amount);
    if(!IsIncapacitated()) return;

    m_Sleeping=false;m_WakeAt=0.f;
    m_PlayerVelocity={};
}

int PrototypeWorld::FindSuccessor() const
{
    const int district=MonitoringDistrictAt(m_PlayerX,m_PlayerY);
    const int city=MonitoringCityForDistrict(district);
    int selected=-1;
    std::tuple<bool,int,float,int> best;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& npc=m_Residents[i];
        if(!npc.IsAutonomous()) continue;
        const int location=MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village);
        const int tier=location==district?0:MonitoringCityForDistrict(location)==city?1:2;
        const bool threatened=npc.threatWait>0.f || npc.machineRecovery>0.f ||
            (i<int(m_ResidentThreats.size()) && m_ResidentThreats[i]>=0);
        const auto score=std::make_tuple(threatened,tier,std::hypot(npc.worldX-m_PlayerX,npc.worldY-m_PlayerY),i);
        if(selected<0 || score<best) {selected=i;best=score;}
    }
    return selected;
}

void PrototypeWorld::MoveResidentPossessions(ResidentNpc& npc,PlayerInventory& items,PersonalLockers& lockers)
{
    std::copy(npc.belongings.begin(),npc.belongings.end(),items.begin());
    items[ItemArt::Water]=npc.drinkingWater;
    items[ItemArt::Ration]=npc.meals;
    items[ItemArt::Seed]=npc.hasCropSeed?1:0;
    npc.belongings.fill(0);
    npc.drinkingWater=npc.meals=0;
    npc.hasCropSeed=false;

    if(npc.home>=0 && (npc.homeWater || npc.pantry ||
       std::any_of(npc.homeSupplies.begin(),npc.homeSupplies.end(),[](int count){return count>0;}))) {
        auto& home=lockers[npc.home];
        std::copy(npc.homeSupplies.begin(),npc.homeSupplies.end(),home.begin());
        home[ItemArt::Crop]+=npc.pantry;
        home[ItemArt::Water]=npc.homeWater;
    }
    npc.homeSupplies.fill(0);
    npc.pantry=npc.homeWater=0;
    npc.crateOrderPending=false;
    npc.crateWorkshop=-1;
    npc.jobSite=-1; npc.jobTask=LeavingShop; npc.jobProgress=0.f;
    npc.workRoute.clear();
    npc.workDestination=-1;
    npc.rest=ResidentRest::Awake;
    npc.walking=npc.running=false;
}

void PrototypeWorld::ApplyResidentHit(int resident)
{
    auto& npc=m_Residents[resident];
    if(!npc.IsAutonomous()) return;
    npc.health=fmaxf(0.f,npc.health-8.f);
    if(npc.health>0.f) {
        npc.machineRecovery=8.f;
        if(npc.health<=76.f && npc.woundAge==0.f) npc.woundAge=.01f;
        RecordMonitorEvent(npc.village,"machine_attack","경비 로봇에 맞은 주민이 잠시 쉬고 있습니다.",
            MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
        return;
    }
    FinishResidentDeath(resident,GuardInjury);
}

bool PrototypeWorld::SeekResidentAid(int resident)
{
    auto& patient=m_Residents[resident];
    if(patient.nextAidCheck>m_WorldSeconds) return false;
    patient.nextAidCheck=m_WorldSeconds+5.f;
    auto treat=[&](int& stock) {
        --stock;
        patient.woundAge=0.f;
        patient.health=fminf(100.f,patient.health+8.f);
        patient.machineRecovery=fminf(2.f,patient.machineRecovery);
    };
    if(patient.belongings[ItemArt::MedicalSupplies]>0) {
        treat(patient.belongings[ItemArt::MedicalSupplies]);
        return true;
    }
    if(patient.home>=0 && patient.homeSupplies[ItemArt::MedicalSupplies]>0 &&
       HomeAddress(patient.interior)==patient.home && patient.floor==0) {
        treat(patient.homeSupplies[ItemArt::MedicalSupplies]);
        return true;
    }
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& medic=m_Residents[i];
        if(i==resident || medic.village!=patient.village || !medic.IsAutonomous() ||
           medic.rest!=ResidentRest::Awake || medic.woundAge>0 || medic.machineRecovery>0 ||
           medic.threatWait>0 || medic.belongings[ItemArt::MedicalSupplies]<=0 ||
           (size_t(i)<m_ResidentThreats.size() && m_ResidentThreats[i]>=0)) continue;
        const float gap=std::hypot(medic.worldX-patient.worldX,medic.worldY-patient.worldY);
        if(gap>WorldContent::MetresToTiles(2.f) || ResidentAffinity(i,resident)+medic.generosity<30 ||
           !CanReachResident({medic.worldX,medic.worldY,medic.elevation,medic.floor,
                              medic.usesBuildingSurface,medic.interior},patient,gap)) continue;
        treat(medic.belongings[ItemArt::MedicalSupplies]);
        ShareAidMemory(resident,i,ItemArt::MedicalSupplies);
        RecordMonitorEvent(patient.village,"resident_aid","이웃이 의료 소모품을 사용해 다친 주민을 돌봤습니다.");
        return true;
    }
    return false;
}

void PrototypeWorld::UpdateResidentHealth(int resident,float dt)
{
    auto& npc=m_Residents[resident];
    if(!npc.IsAutonomous() || dt<=0.f) return;
    constexpr float hour=DayLighting::SecondsPerHour;
    // Integrate only the fraction of this step beyond each grace period.
    const auto excess=[dt](float elapsed,float grace) {
        return (std::min)(dt,(std::max)(0.f,elapsed-grace));
    };
    npc.dryTime=npc.hydration<=0.f && !npc.drinkingWater?npc.dryTime+dt:0.f;
    npc.hungryTime=npc.hunger>=ResidentNpc::MealHunger && !npc.meals && !npc.belongings[ItemArt::Crop]?
        npc.hungryTime+dt:0.f;
    if(npc.woundAge>0.f && !SeekResidentAid(resident)) npc.woundAge+=dt;
    const float thirst=excess(npc.dryTime,6.f*hour)*4.f/hour;
    const float hunger=excess(npc.hungryTime,24.f*hour)*1.f/hour;
    const float wound=excess(npc.woundAge,12.f*hour)*1.5f/hour;
    npc.health=fmaxf(0.f,npc.health-thirst-hunger-wound);
    if(npc.health<=0.f) {
        FinishResidentDeath(resident,thirst>=hunger && thirst>=wound?Dehydration:wound>hunger?Infection:Starvation);
        return;
    }
    if(npc.rest==ResidentRest::Sleeping && !npc.dryTime && !npc.hungryTime && !npc.woundAge)
        npc.health=fminf(100.f,npc.health+dt*kSleepHealingPerSecond);
}

void PrototypeWorld::FinishResidentDeath(int resident,DeathReason reason)
{
    auto& npc=m_Residents[resident];
    if(npc.diedAt>=0.f || npc.wasPlayer || npc.health>0.f) return;
    if(npc.car>=0) ReleaseCar(npc.car,false);
    npc.deathCause=reason;
    m_MapDirty=true;
    npc.cropDue=-1.f;npc.debtOverdue=false;
    npc.social.cropDebt=0;npc.social.requestedItem=-1;npc.social.promisedUntil=-1.f;
    npc.diedAt=m_WorldSeconds;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& friendNpc=m_Residents[i];
        if(!friendNpc.IsAutonomous()) continue;
        auto found=m_PeerMemories.find({i,resident});
        if(found!=m_PeerMemories.end()) found->second.social.cropDebt=0;
        auto reverse=m_PeerMemories.find({resident,i});
        if(reverse!=m_PeerMemories.end()) reverse->second.social.cropDebt=0;
        if(found==m_PeerMemories.end() || !HasPersonalBond(found->second)) continue;
        friendNpc.lostFriend=resident;
        friendNpc.mournUntil=m_WorldSeconds+DayLighting::SecondsPerDay;
    }
    if(m_ConversingResident==resident || m_PendingBarter.resident==resident) DismissDialogue();
    if(npc.retreatGuard>=0) npc.retreatGuard=-1;
    if(m_HomeVisitor.resident==resident) FinishHomeVisit();
    if(m_GuestHome>=0 && m_GuestHome==npc.home) ClearGuestAccess();
    auto& shop=m_CityWorkshops[npc.village];
    if(shop.worker==resident && shop.oreOrder==OreOrder::Pending)
        SettleOreOrder(shop,m_PlayerLockers[shop.site]);
    Remains body;
    body.resident=resident;
    body.body=body.bag={npc.worldX,npc.worldY,npc.elevation,npc.floor,npc.usesBuildingSurface,npc.interior};
    body.hadBackpack=true;
    body.discovery=npc.personalKnowledge;
    if(npc.cropPlot.stage!=CropStage::Empty) body.plots.emplace_back(npc.field,npc.cropPlot);
    npc.cropPlot={};
    MoveResidentPossessions(npc,body.items,body.lockers);
    m_Remains.push_back(std::move(body));
    if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[resident])) actor->SetEnabled(false);
    if(shop.worker==resident && shop.site>=0) {
        for(int i=0;i<int(m_Residents.size());++i) {
            const auto& candidate=m_Residents[i];
            if(!candidate.IsAutonomous() || candidate.village!=npc.village || candidate.personalKnowledge<=0 ||
               candidate.jobSite>=0 || candidate.crateOrderPending || candidate.home<0 ||
               VillagePath(WorkAccess(candidate.home),WorkAccess(shop.site),100).empty()) continue;
            shop.worker=i;
            ReconsiderResidentWork(i);
            RecordMonitorEvent(npc.village,"workshop_inherited","기술을 배운 이웃이 공방 담당을 이어받았습니다.");
            break;
        }
    }
    static const char* causes[]={"원인 미상","경비 로봇에 의한 부상","탈수","굶주림","상처 감염"};
    RecordMonitorEvent(npc.village,"resident_died",std::string(ResidentGivenName(resident))+" 사망 · "+causes[reason],
        MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
}

void PrototypeWorld::ResolvePlayerDeath()
{
    if(!IsIncapacitated() || m_WorldEnded) return;
    if(Riding()) ReleaseCar(m_Riding,false);
    const int successor=FindSuccessor();
    if(successor>=0 && m_Residents[successor].car>=0) ReleaseCar(m_Residents[successor].car,false);
    Remains body;
    body.resident=m_ControlledResident;
    body.body={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    body.bag=BackpackOnGround()?m_BackpackGround:body.body;
    body.hadBackpack=true;
    body.items=m_Resources;
    body.age=m_Age;body.storedAge=std::move(m_StoredAge);
    m_Age={};m_StoredAge.clear();
    body.lamps=RemoveLamps(m_Resources[ItemArt::Flashlight]);
    body.lockerLamps=std::move(m_LockerLamps);
    m_LockerLamps.clear();
    body.toolUses=m_ToolUses;body.drillUses=m_DrillUses;
    m_ToolUses=kPickLife;m_DrillUses=kDrillLife;
    m_Outfit=-1;m_Boots=false;m_HandTool=-1;m_GestureEnd=0.f;m_FlashlightOn=false;m_FlashlightCharge=0.f;
    m_Recipe=m_InterruptedRecipe=-1;m_CookUntil=m_InterruptedSeconds=0.f;
    for(auto& shop:m_CityWorkshops) SettleOreOrder(shop,body.items);
    body.lockers=std::move(m_PlayerLockers);
    // The former home becomes an estate. Public shelves remain in the world.
    const int home=PlayerHome();
    for(auto it=m_Containers.begin();it!=m_Containers.end();) {
        if(it->first.first/17!=home) {++it;continue;}
        auto& box=it->second;
        for(int i=0;i<ItemArt::Count;++i) if(const int count=box.items[i]) {
            auto& amount=body.lockers[home][i];
            auto& age=body.storedAge[home];
            if(ShelfDays(i)) {
                age.Sync(i,amount);
                box.age.Move(i,count,count,&age);
            } else age[i]=fmaxf(age[i],box.age[i]);
            amount+=count;
        }
        if(!box.lamps.empty()) {
            auto& lamps=body.lockerLamps[home];
            lamps.insert(lamps.end(),box.lamps.begin(),box.lamps.end());
        }
        it=m_Containers.erase(it);
    }
    m_PlayerLockers.clear();
    body.weapons=m_Weapons;
    body.weapons.reloading=false;
    body.weapons.reloadRemaining=0.f;
    body.gatheringTool=m_HasGatheringTool;
    body.drill=m_HasDrill;
    body.knowledge=m_Knowledge;
    body.discovery=m_PlayerDiscovery;
    body.morse=m_KnowsMorse;
    body.english=m_KnowsEnglish;
    for(int i=0;i<int(m_Facilities.size());++i) {
        auto& site=m_Facilities[i];
        if(site.studied) {body.studiedSites.push_back(i);site.studied=false;}
        if(site.storedCrops>0) {
            body.storedAge[i].Sync(ItemArt::Crop,body.lockers[i][ItemArt::Crop]);
            m_CrateAge[i].Move(ItemArt::Crop,site.storedCrops,site.storedCrops,&body.storedAge[i]);
            m_CrateAge.erase(i);
            body.lockers[i][ItemArt::Crop]+=site.storedCrops;
            site.storedCrops=0;
        }
        if(site.playerCropPlot.stage!=CropStage::Empty) {
            body.plots.emplace_back(i,site.playerCropPlot);
            site.playerCropPlot={};
        }
    }
    for(int i=0;i<int(m_Buildings.size());++i) {
        auto& site=m_Buildings[i];
        const int address=int(m_Facilities.size())+i;
        if(site.studied) {body.studiedSites.push_back(address);site.studied=false;}
        if(site.storedCrops>0) {
            body.storedAge[address].Sync(ItemArt::Crop,body.lockers[address][ItemArt::Crop]);
            m_CrateAge[address].Move(ItemArt::Crop,site.storedCrops,site.storedCrops,&body.storedAge[address]);
            m_CrateAge.erase(address);
            body.lockers[address][ItemArt::Crop]+=site.storedCrops;
            site.storedCrops=0;
        }
    }
    m_Remains.push_back(std::move(body));
    if(m_ControlledResident>=0) m_Residents[m_ControlledResident].health=0.f;
    // A successor is not liable for the previous person's unpaid restitution.
    for(auto& owner:m_Residents) {
        owner.missingItem=-1;owner.thefts=0;
        owner.cropDue=-1.f;owner.debtOverdue=false;
        owner.theftWitnessed=owner.noticedLoss=false;
    }

    m_Destination={};
    m_VitalLog.clear();
    m_FirstSteps=0;
    m_Notices.clear();
    m_MapDirty=true;
    m_Resources.fill(0);
    m_Weapons={};
    m_HasGatheringTool=m_HasDrill=false;
    m_Knowledge.fill(0);
    m_PlayerDiscovery=0;
    m_KnowsMorse=m_KnowsEnglish=false;
    m_CrateWorkshop=-1;
    m_Sleeping=m_Bleeding=m_Wrapped=false;m_InjurySite=0;m_WakeAt=0;
    m_WoundRestRemaining=0.f;
    m_PlayerVelocity={};
    m_PlayerMoving=false;
    m_PlayerMotion=PlayerMotion::Idle;
    m_PlayerPoseSpeed=m_PlayerGaitPhase=m_PlayerIdlePhase=m_PlayerEntryDistance=0.f;
    m_MoveLeft=m_MoveRight=m_MoveUp=m_MoveDown=m_RunHeld=false;
    m_BackpackState=BackpackState::Worn;
    m_BackpackAction=m_BackpackSettle=0.f;
    ClearGuestAccess();
    m_HomeSpots={};
    m_HomeLayoutOpen=false;
    m_HomePolicy=HomePolicy::ByPermission;
    if(m_HomeVisitor.resident==successor) m_HomeVisitor={};
    else FinishHomeVisit();
    m_NextHomeVisit=m_WorldSeconds+90.f;
    for(auto& guard:m_Guards) {
        if(guard.target==PlayerTarget) {
            guard.target=NoTarget;
            if(guard.state!=GuardState::Recovering) {
                guard.state=GuardState::Idle;
                guard.timer=0.f;
            }
        } else if(successor>=0 && guard.target==successor) guard.target=PlayerTarget;
    }
    if(successor<0) {
        m_WorldEnded=true;
        SetDialogue("[생존 종료] 살아 있는 주민이 없습니다. F9 저장 불러오기 · N 새 게임");
        return;
    }
    auto& npc=m_Residents[successor];
    ChangeSocialIdentity(successor);
    m_ControlledResident=successor;
    npc.wasPlayer=true;
    if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[successor])) actor->SetEnabled(false);
    m_PlayerX=npc.worldX;
    m_PlayerY=npc.worldY;
    m_PlayerElevation=npc.elevation;
    m_PlayerFloor=npc.floor;
    m_PlayerUsesBuildingSurface=npc.usesBuildingSurface;
    m_Interior=npc.interior;
    m_PlayerFacing=npc.facing;
    m_PlayerYaw=PlayerMotion::FacingAngle(npc.facing);
    const float offset=WorldContent::ProjectedHeight(m_PlayerElevation)/(2.f*WorldContent::kTileHalfHeightPixels);
    m_CameraX=m_PlayerX+offset;
    m_CameraY=m_PlayerY+offset;
    m_Health=npc.health;
    m_Thirst=npc.hydration;
    m_Fatigue=npc.fatigue;
    m_Satiety=100.f*(1.f-npc.hunger/ResidentNpc::MealHunger);
    m_Stamina=100.f;
    m_Contamination=0.f;
    m_Stress=m_RecreationReady=m_Wetness=m_Chill=0.f;
    m_GatherReadyAt=m_WorldSeconds;
    m_PlayerDiscovery=npc.personalKnowledge;
    if(npc.field>=0) m_Facilities[npc.field].playerCropPlot=npc.cropPlot;
    npc.cropPlot={};
    MoveResidentPossessions(npc,m_Resources,m_PlayerLockers);
    RecordMonitorEvent(npc.village,"player_succeeded",std::string(ResidentGivenName(successor))+"의 삶을 이어갑니다.");
    const auto& location=m_Remains.back().body;
    SetDialogue("[주민 계승] "+std::string(ResidentGivenName(successor))+"의 삶을 이어갑니다.\n"+
        (npc.home>=0?"내 거처: "+WorkSiteAddress(npc.home)+"\n":std::string{})+
        std::string(ResidentGivenName(m_Remains.back().resident))+"의 마지막 위치 "+std::to_string(int(std::lround(location.x)))+", "+
        std::to_string(int(std::lround(location.y)))+" · 현장에서 F로 소지품 회수");
}

bool PrototypeWorld::HasResidentPowerOrder(int resident) const
{
    const auto& npc=m_Residents[resident];
    const auto& shop=m_CityWorkshops[npc.village];
    return resident==shop.worker && shop.site>=0 && npc.personalKnowledge>0 &&
        (shop.stage==WorkshopStage::ShaftOrdered || shop.stage==WorkshopStage::Powered);
}

void PrototypeWorld::RememberExchange(int first,int second,int firstReceived,int secondReceived)
{
    for(int actor:{first,second}) {
        m_Residents[actor].activity=15;m_Residents[actor].activityStart=m_WorldSeconds;
        const int peer=actor==first?second:first;
        const int prior=ResidentAffinity(actor,peer);
        auto& entry=m_PeerMemories[{actor,peer}];
        auto& memory=entry.social;
        const bool reward=memory.lastTrade<0.f ||
            m_WorldSeconds-memory.lastTrade>=DayLighting::SecondsPerDay;
        entry.liking=SocialBound(prior+int(reward));
        if(reward) {
            memory.trust=SocialBound(memory.trust+1);
            memory.lastTrade=m_WorldSeconds;
        }
        Remember(memory,SocialEvent::Trade,actor==first?firstReceived:secondReceived,
                 m_WorldSeconds,entry.liking-prior);
    }
}

bool PrototypeWorld::TryShareWorkMaterial(int requester,int item)
{
    auto& worker=m_Residents[requester];
    if(item==ItemArt::Wood) {
        if(!worker.crateOrderPending || worker.belongings[item]>=kCrateWood) return false;
    } else if((item!=ItemArt::MachinePart && item!=ItemArt::Scrap) ||
              !HasResidentPowerOrder(requester) || worker.belongings[item]>=kWorkshopMaterialCost) return false;
    if(worker.jobSite>=0 || worker.rest!=ResidentRest::Awake ||
       m_CityWorkshops[worker.village].stage<WorkshopStage::Powered ||
       worker.nextMaterialRequestAt>m_WorldSeconds || worker.homeSupplies[item]>0) return false;
    worker.nextMaterialRequestAt=m_WorldSeconds+4.f;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& donor=m_Residents[i];
        if(i==requester || !donor.IsAutonomous() || donor.village!=worker.village ||
           donor.belongings[item]<=1 || donor.rest!=ResidentRest::Awake ||
           donor.machineRecovery>0.f || donor.threatWait>0.f || donor.jobSite>=0 ||
           (size_t(i)<m_ResidentThreats.size() && m_ResidentThreats[i]>=0)) continue;
        if(item==ItemArt::Wood && donor.crateOrderPending && donor.belongings[item]<=kCrateWood) continue;
        const auto distance=std::hypot(worker.worldX-donor.worldX,worker.worldY-donor.worldY);
        if(distance>WorldContent::MetresToTiles(3.f)) continue;
        const int affinity=ResidentAffinity(i,requester);
        if(affinity<0) continue;
        if(!CanReachResident({worker.worldX,worker.worldY,worker.elevation,worker.floor,
               worker.usesBuildingSurface,worker.interior},donor,distance)) continue;
        const bool thirsty=donor.hydration<35.f;
        const bool hungry=donor.hunger>=ResidentNpc::MealHunger;
        if(thirsty || hungry) {
            // Keep the worker's last ration and let the donor consume personal supplies first.
            if(worker.hydration<35.f || worker.hunger>=ResidentNpc::MealHunger ||
               (thirsty && (donor.drinkingWater || worker.drinkingWater<2)) ||
               (!thirsty && (donor.meals || donor.belongings[ItemArt::Crop] ||
                             worker.belongings[ItemArt::Crop]<2))) continue;
            int& payment=thirsty?worker.drinkingWater:worker.belongings[ItemArt::Crop];
            int& received=thirsty?donor.drinkingWater:donor.belongings[ItemArt::Crop];
            --payment; ++received;
            --donor.belongings[item]; ++worker.belongings[item];
            RememberExchange(i,requester,thirsty?ItemArt::Water:ItemArt::Crop,item);
            RecordMonitorEvent(worker.village,"resident_work_trade",
                std::string(thirsty?"식수":"작물")+" 1개와 "+SocialItemName(item)+" 1개를 교환했습니다.");
            return true;
        }
        // Gifts depend on generosity. A fair exchange already meets a need.
        if(donor.generosity+affinity<70) continue;
        --donor.belongings[item];
        ++worker.belongings[item];
        ShareAidMemory(requester,i,item);
        RecordMonitorEvent(worker.village,"resident_work_shared","주민이 이웃에게 작업에 필요한 "+
            std::string(SocialItemName(item))+" 1개를 건넸습니다.");
        return true;
    }
    return false;
}

void PrototypeWorld::ConsiderStorageProject(int index)
{
    auto& npc=m_Residents[index];
    const auto& shop=m_CityWorkshops[npc.village];
    if(shop.stage<WorkshopStage::Powered || shop.site<0 || npc.home<0 || npc.crateOrderPending ||
       npc.jobSite>=0 || npc.rest!=ResidentRest::Awake || npc.hydration<35.f ||
       npc.fatigue>=npc.restThreshold || npc.nextMaterialRequestAt>m_WorldSeconds ||
       npc.pantry<npc.personalCrates*12 || npc.personalCrates>=2 || npc.belongings[ItemArt::Crop]<=2 ||
       HasResidentPowerOrder(index) || shop.oreOrder==OreOrder::Pending) return;
    npc.nextMaterialRequestAt=m_WorldSeconds+8.f;
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    if(hour<7.f || hour>=19.f) return;
    int workshop=npc.crateWorkshop;
    if(workshop<0) {
        // A nearby trained neighbor can demonstrate a known crate plan, not invent it.
        for(int i=0;i<int(m_Residents.size());++i) {
            const auto& tutor=m_Residents[i];
            if(i==index || !tutor.IsAutonomous() || tutor.village!=npc.village || tutor.crateWorkshop<0 ||
               tutor.personalCrates<1 || tutor.machineRecovery>0.f || tutor.threatWait>0.f ||
               tutor.rest!=ResidentRest::Awake || tutor.jobSite>=0) continue;
            const auto distance=std::hypot(npc.worldX-tutor.worldX,npc.worldY-tutor.worldY);
            if(distance>WorldContent::MetresToTiles(3.f) || ResidentAffinity(i,index)<15 ||
               !CanReachResident({npc.worldX,npc.worldY,npc.elevation,npc.floor,
                   npc.usesBuildingSurface,npc.interior},tutor,distance)) continue;
            workshop=tutor.crateWorkshop;
            break;
        }
    }
    if(workshop<0 || !WorkshopSafe(workshop)) return;
    const auto door=WorkAccess(workshop);
    if(std::hypot(npc.worldX-door[0],npc.worldY-door[1])>=35.f ||
       ResidentWorkPath(npc,ResidentRouteStart(npc),door).empty()) return;
    npc.crateOrderPending=true;
    npc.crateWorkshop=workshop;
    npc.nextMaterialRequestAt=m_WorldSeconds; // Ask while the tutor is still in reach.
    RecordMonitorEvent(npc.village,"storage_needed","남는 작물을 보관하기 위해 주민이 스스로 상자 제작을 시작했습니다.");
}

void PrototypeWorld::UpdateResidentRoutine(size_t i,float dt)
{
    auto& npc=m_Residents[i];
    npc.goingToMarket=false;
    if(npc.rest!=ResidentRest::Sleeping) {
        if(npc.hydration<35.f && npc.drinkingWater>0) {
            --npc.drinkingWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
            npc.meals==0 && npc.belongings[5]==0;
        if(hungry && npc.pantry==0) TryShareResidentMeal(int(i));
        else if(npc.drinkingWater>=2) TryBarterReserve(int(i));
        EatResidentMeal(npc);
        if(m_WorldSeconds>=npc.nextEncounter && m_WorldSeconds>10.f) TryLocalExchange(int(i));
    }
    auto& shop=m_CityWorkshops[npc.village];
    ConsiderStorageProject(int(i));
    const bool crateOrder=npc.crateOrderPending && npc.crateWorkshop>=0 &&
        size_t(npc.crateWorkshop)<m_Facilities.size()+m_Buildings.size();
    const bool crateReady=crateOrder && npc.belongings[ItemArt::Wood]>=kCrateWood;
    const bool poweredOrder=HasResidentPowerOrder(int(i));
    const bool poweredWork=poweredOrder && npc.belongings[ItemArt::Scrap]>=kWorkshopMaterialCost &&
        npc.belongings[ItemArt::MachinePart]>=kWorkshopMaterialCost;
    const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
        npc.meals==0 && npc.belongings[5]==0;
    const bool refiningOre=shop.worker==int(i) && shop.oreOrder==OreOrder::Pending && npc.personalKnowledge>0;
    if(npc.jobSite>=0) {
        const int task=refiningOre?RefineOre:crateReady?MakeCrate:
            poweredWork?(shop.stage==WorkshopStage::Powered?MakeDrill:MakeShaft):LeavingShop;
        if((task==LeavingShop || task!=npc.jobTask || npc.jobSite!=(task==MakeCrate?npc.crateWorkshop:shop.site) ||
           hungry || npc.woundAge>0.f || npc.fatigue>=npc.restThreshold || (npc.hydration<35.f && npc.drinkingWater==0) ||
           !WorkshopSafe(npc.jobSite)) && LeaveWorkshop(npc)) return;
    }
    // Complete a nearby water stop before starting another trip home to rest.
    const float drinkRange=kWaterRecovery*kResidentWalkSpeed/kHydrationLoss;
    const bool finishingWater=npc.rest==ResidentRest::Awake && npc.supplyItem==ItemArt::RawWater &&
        npc.workDestination==npc.supplySite && !npc.workRoute.empty() && npc.workRoute.size()<=drinkRange;
    const bool takingCareOfNeeds=(!finishingWater && UpdateResidentRest(npc)) ||
        (npc.hydration<15.f && UpdateResidentWater(npc)) ||
        (hungry && UpdateFoodWork(npc)) || (npc.hydration>=15.f && UpdateResidentWater(npc)) ||
        (finishingWater && UpdateResidentRest(npc));
    if(!takingCareOfNeeds && !hungry && npc.woundAge>0.f && npc.hydration>=35.f && npc.home>=0 &&
       !npc.belongings[ItemArt::MedicalSupplies]) {
        if(ObtainResidentMaterial(npc,ItemArt::MedicalSupplies,1)) return;
    }
    const bool available=!takingCareOfNeeds && !hungry && npc.hydration>=35.f &&
        npc.woundAge<=0.f && m_WorldSeconds>=npc.nextShift;
    if(available && refiningOre) {
        UpdateOreOrder(npc,shop,dt);
    } else if(available && crateReady) {
        if(AtProductionBench(npc,npc.crateWorkshop,MakeCrate,dt)) {
            npc.belongings[ItemArt::Wood]-=kCrateWood;
            ++npc.personalCrates;
            npc.crateOrderPending=false;
            RecordMonitorEvent(npc.village,"crate_produced","주민이 개인 보관 상자를 만들었습니다.",GetWorkSite(npc.crateWorkshop).district);
            FinishResidentWork(npc);
        }
    } else if(available && poweredWork) {
        // Check supplies before leaving home. An empty bottle halfway through
        // a long commute can send the worker all the way back across town.
        if(npc.jobSite<0 && npc.home>=0 && !npc.drinkingWater && npc.interior.model<0 &&
           !npc.usesBuildingSurface && npc.hydration<35.f+kWaterRecovery) {
            const auto door=WorkAccess(shop.site);
            const float travel=(fabsf(npc.worldX-door[0])+fabsf(npc.worldY-door[1]))/kResidentWalkSpeed;
            const auto home=WorkAccess(npc.home);
            const bool atHome=std::hypot(npc.worldX-home[0],npc.worldY-home[1])<2.f;
            const bool fetching=npc.supplyItem==ItemArt::RawWater && npc.supplySite>=0 &&
                npc.workDestination==npc.supplySite && !npc.workRoute.empty();
            if(fetching || (atHome && npc.hydration-travel*kHydrationLoss<35.f)) {
                if(atHome && npc.homeWater>0) {
                    --npc.homeWater;
                    ++npc.drinkingWater;
                } else if(GatherResidentSupply(npc,ItemArt::RawWater)) return;
            }
        }
        UpdatePoweredWork(npc,shop,dt);
    } else if(!takingCareOfNeeds && npc.home>=0) {
        const bool gathering=(crateOrder && ObtainResidentMaterial(npc,ItemArt::Wood,kCrateWood)) ||
            (poweredOrder && (ObtainResidentMaterial(npc,ItemArt::Scrap,kWorkshopMaterialCost) ||
                ObtainResidentMaterial(npc,ItemArt::MachinePart,kWorkshopMaterialCost)));
        const bool provision=i>=m_OriginalResidents || m_WorldSeconds>=30.f;
        if(!gathering && (!provision || !UpdateFoodWork(npc)) && !UpdateResidentFarm(npc) &&
           !VisitMarket(int(i)) && !StoreResidentSurplus(npc,poweredOrder)) {
            const int destination=npc.home;
            if(AtWorkStation(npc,destination)) {
                npc.goalX=npc.worldX;
                npc.goalY=npc.worldY;
                if(ResidentHomeEntrance(npc).model>=0 && npc.hydration>=35.f &&
                   npc.hunger<ResidentNpc::MealHunger && !npc.woundAge && !crateOrder && !poweredOrder &&
                   !refiningOre && !RoutesForHome(npc.home).sofa.steps.empty()) {
                    npc.rest=ResidentRest::ToSofa;
                    UpdateResidentRest(npc);
                }
            }
        }
    }
}

float PrototypeWorld::StaminaLimit() const
{
    const auto deficit=[](float value){return 1.f-DayLighting::Smooth(0.f,35.f,value);};
    const float reserve=100.f-25.f*deficit(m_Thirst)-15.f*deficit(m_Satiety)-.25f*(100.f-m_Health);
    return m_Fatigue>kHighFatigue?fminf(reserve,kFatiguedStaminaCap):reserve;
}

void PrototypeWorld::RecordVitals()
{
    const int hour=HourStamp();
    if(!m_VitalLog.empty() && m_VitalLog.back().hour==hour) return;
    if(!m_VitalLog.empty() && m_VitalLog.back().hour>hour) m_VitalLog.clear();
    while(!m_VitalLog.empty() && m_VitalLog.front().hour<=hour-24) m_VitalLog.erase(m_VitalLog.begin());
    m_VitalLog.push_back({hour,GetHudValues()});
}

void PrototypeWorld::OpenVitals()
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_Recipe>=0) return;
    if(m_VitalsOpen) {DismissDialogue();return;}
    RecordVitals();
    SetDialogue(L"생존 기록");
    m_VitalsOpen=true;
    ++m_BagRevision;
}

void PrototypeWorld::Update(float deltaTime)
{
    if(m_WorldEnded) return;
    const float motionDt=(std::max)(0.f,(std::min)(deltaTime,.25f));
    AdvanceDoors(motionDt);
    UpdateTransit(motionDt);
    if(m_Bleeding) ApplyPlayerDamage(kBleedingPerSecond*motionDt);
    const bool incapacitated=IsIncapacitated();
    const bool handlingBackpack=BackpackBusy();
    const auto previousMotion=m_PlayerMotion;
    const float previousPoseSpeed=m_PlayerPoseSpeed;
    const float oldX=m_PlayerX,oldY=m_PlayerY;
    const int oldSite=HomeAddress(m_Interior),oldFloor=m_PlayerFloor;
    float actualDistance=incapacitated?0.f:UpdateBackpack(motionDt);
    float targetYaw=m_PlayerYaw;
    const float previousDay=DayLighting::WorldDay(m_WorldSeconds);
    RecordVitals();
	AdvanceClock(motionDt);
    StepHousehold(motionDt);
    if(m_Resources[ItemArt::Water] || m_WaterInspected) m_FirstSteps|=1;
    if(m_Resources[ItemArt::Crop] || m_Resources[ItemArt::Bread] || m_Resources[ItemArt::Ration] ||
       m_Resources[ItemArt::Soup] || m_Resources[ItemArt::Fish]) m_FirstSteps|=2;
    if(m_Sleeping) m_FirstSteps|=4;
    if(m_ConversingResident>=0) m_FirstSteps|=8;
	float screenMoveX = 0.f;
	float screenMoveY = 0.f;

	if (m_MoveLeft) screenMoveX -= 1.f;

	if (m_MoveRight) screenMoveX += 1.f;

	if (m_MoveUp) screenMoveY += 1.f;

	if (m_MoveDown) screenMoveY -= 1.f;
    const float inputLength=std::hypot(screenMoveX,screenMoveY);
    const bool hasMovementInput=!incapacitated && !handlingBackpack && !Riding() && !TransitOpen() && inputLength>0.f;
    if(incapacitated || handlingBackpack || Riding() || TransitOpen()) {
        m_PlayerVelocity={};
    } else if(hasMovementInput || m_PlayerVelocity.Speed()>0.f) {
        PlayerMotion::GroundVelocity target;
        if(hasMovementInput) {
            // Convert screen-relative input to a direction on the ground plane.
            const bool sprint=m_RunHeld && m_Stamina>18.f && m_Satiety>=kLowNeed &&
                m_Thirst>=kLowNeed && m_Fatigue<=kHighFatigue;
            const float mobility=m_InjurySite==2 && m_WoundRestRemaining>0.f?.78f:1.f;
            const float load=BackpackEquipped()?LoadFactor():0.f;
            const float burden=1.f-fminf(.35f,fmaxf(0.f,load-1.f)*.25f);
            const float scale=mobility*burden*(sprint?PlayerMotion::RunSpeed:kPlayerSpeed)*.70710678f/inputLength;
            target={(screenMoveX+screenMoveY)*scale,(screenMoveY-screenMoveX)*scale};
        }
        const auto step=PlayerMotion::ApproachVelocity(m_PlayerVelocity,target,motionDt,
            hasMovementInput?PlayerMotion::AccelerationResponse:PlayerMotion::BrakingResponse);
        m_PlayerVelocity=step.velocity;
        const float distance=step.displacement.Speed();
        if(distance>0.f) {
            const auto nearby=m_Interior.model<0?FindInteriorEntrance(true):m_Interior;
            const int steps=int(std::ceil(distance/(nearby.model<0?.1f:.04f)));
            const float dx=step.displacement.x/steps,dy=step.displacement.y/steps;
            // Keep the same swept movement on stairs and at narrow doors.
            for(int i=0;i<steps;++i) {
                if(dx!=0.f && !TryMovePlayer(m_PlayerX+dx,m_PlayerY,nearby)) m_PlayerVelocity.x=0.f;
                if(dy!=0.f && !TryMovePlayer(m_PlayerX,m_PlayerY+dy,nearby)) m_PlayerVelocity.y=0.f;
            }
        }
        if(!hasMovementInput && m_PlayerVelocity.Speed()<PlayerMotion::StopSpeed) m_PlayerVelocity={};
        actualDistance=std::hypot(m_PlayerX-oldX,m_PlayerY-oldY);
    }
    m_PlayerMoving=actualDistance>.0001f;
    if(oldSite!=HomeAddress(m_Interior) || oldFloor!=m_PlayerFloor) BeginCameraBlend();
    if(hasMovementInput || m_PlayerMoving) {m_Sleeping=false;m_WakeAt=0.f;}
    if(!incapacitated) {
        const auto calendar=DayLighting::CalendarAt(m_WorldSeconds);
        const bool running=m_PlayerMoving && m_PlayerVelocity.Speed()>PlayerMotion::WalkSpeed+.1f;
        const float heat=m_Interior.model<0?calendar.summer:0.f;
        const float food=m_Sleeping?.032f:running?.115f:m_PlayerMoving?.09f:.05f;
        const float water=m_Sleeping?.55f:running?1.45f:m_PlayerMoving?1.12f:1.f;
        m_Satiety=fmaxf(0.f,m_Satiety-motionDt*food*(m_Chill>=45.f?1.22f:1.f));
        m_Thirst=fmaxf(0.f,m_Thirst-motionDt*kHydrationLoss*water*(1.f+.18f*heat));
        const float depletion=(m_Thirst<=0.f?.065f:0.f)+(m_Satiety<=0.f?.035f:0.f);
        if(depletion>0.f && m_Health>5.f) m_Health=fmaxf(5.f,m_Health-motionDt*depletion);
        m_Fatigue=UpdateHumanFatigue(m_Fatigue,m_Sleeping?motionDt*SleepEfficiency():motionDt,m_PlayerMoving,m_Sleeping);
        if(m_Sleeping && !m_Bleeding) {
            m_WoundRestRemaining=fmaxf(0.f,m_WoundRestRemaining-motionDt);
            if(m_WoundRestRemaining<=0.f) {m_Wrapped=false;m_InjurySite=0;}
            m_Health=fminf(100.f,m_Health+motionDt*kSleepHealingPerSecond*
                DayLighting::Smooth(0.f,kLowNeed,fminf(m_Satiety,m_Thirst)));
            const bool hungry=m_Satiety<=1.f || m_Thirst<=1.f;
            const bool danger=std::any_of(m_Guards.begin(),m_Guards.end(),[](const DistrictGuard& guard) {
                return !guard.disabled && guard.target==PlayerTarget &&
                    (guard.state==GuardState::Pursuit || guard.state==GuardState::Windup);
            });
            if(danger || hungry || (m_WakeAt>0.f?m_WorldSeconds>=m_WakeAt:m_Fatigue<=0.f && m_WoundRestRemaining<=0.f)) {
                m_Sleeping=false;m_WakeAt=0.f;
                const int minutes=int((m_WorldSeconds-m_SleepStart)*60.f/DayLighting::SecondsPerHour+.5f);
                SetDialogue(std::string(danger?"[기상] 가까이서 경보음이 들립니다. ":hungry?"[기상] 음식이나 물이 필요합니다. ":"[기상] ")+
                    std::to_string(minutes/60)+"시간 "+std::to_string(minutes%60)+"분 휴식 · 피로 "+
                    std::to_string(int(m_SleepStartFatigue))+" → "+std::to_string(int(m_Fatigue)));
            }
        }
    }

    if(m_PlayerMoving) {
        const float dx=m_PlayerX-oldX,dy=m_PlayerY-oldY;
        m_PlayerFacing=PlayerMotion::Direction(dx-dy,dx+dy);
        targetYaw=PlayerMotion::Heading(dx-dy,dx+dy);
        if(!handlingBackpack) {
            const float wet=m_Interior.model<0?DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds).wetness:0.f;
            const float effort=PhysicalEffort(m_PlayerVelocity.Speed()>kPlayerSpeed+PlayerMotion::StopSpeed?.66f:.22f)
                *(1.f+(m_Boots?.025f:.22f)*wet);
            m_Stamina=fmaxf(fminf(m_Stamina,18.f),m_Stamina-actualDistance*effort);
        }
    } else if(hasMovementInput) {
        m_PlayerFacing=PlayerMotion::Direction(screenMoveX,screenMoveY);
        targetYaw=PlayerMotion::Heading(screenMoveX,screenMoveY);
    } else if(!incapacitated && !handlingBackpack) {
        const bool fatigued=m_Fatigue>kHighFatigue;
        const float cap=StaminaLimit();
        if(m_Stamina<cap) {
            const float recovery=7.f*(m_Satiety<kLowNeed?.45f:1.f)*(m_Thirst<kLowNeed?.5f:1.f)*
                (fatigued?.5f:1.f)*(m_WoundRestRemaining>0.f?.5f:1.f)*(m_Stress>=60.f?.80f:1.f)*(m_Chill>=45.f?.75f:1.f);
            m_Stamina=fminf(cap,m_Stamina+motionDt*recovery);
        }
    }
    IndexGuardCandidates();
    m_ResidentThreats.assign(m_Residents.size(),-1);
    for(size_t index=0;index<m_Guards.size();++index) {
        auto& guard=m_Guards[index];
        const float offset=guard.offset;
        UpdateSupplyGuard(guard,motionDt);
        SelectResidentThreat(index);
        const float segment=std::hypot(float(guard.approach[0]-guard.home[0]),float(guard.approach[1]-guard.home[1]));
        if(guard.offset!=offset) {
            const int dx=guard.approach[0]-guard.home[0],dy=guard.approach[1]-guard.home[1];
            guard.facingRight=(guard.offset-offset)*(dx-dy)>0.f;
        }
        guard.treadPhase=std::fmod(guard.treadPhase+(guard.offset-offset)*segment*5.f+10.f,1.f);
    }
    const bool handlingPose=m_BackpackState==BackpackState::PuttingDown || m_BackpackState==BackpackState::PickingUp;
    if(handlingPose) {
        const float turnBlend=PlayerMotion::Ease(m_BackpackSettle/PlayerMotion::TransitionSeconds);
        m_PlayerFacing=m_BackpackFacing;
        m_PlayerYaw=PlayerMotion::FacingAngle(m_BackpackFacing)+m_BackpackStartTurn*turnBlend;
        m_PlayerPoseSpeed=m_BackpackStartSpeed*turnBlend;
        m_PlayerIdlePhase=PlayerMotion::WrappedPhase(std::remainder(m_BackpackStartIdlePhase,1.f)*turnBlend);
    } else {
        m_PlayerYaw=PlayerMotion::TurnToward(m_PlayerYaw,targetYaw,motionDt);
        const float speed=handlingBackpack && motionDt>0.f?actualDistance/motionDt:m_PlayerVelocity.Speed();
        m_PlayerPoseSpeed=speed>PlayerMotion::StopSpeed?speed:previousPoseSpeed*std::exp(-motionDt/.045f);
        if(m_PlayerPoseSpeed<PlayerMotion::StopSpeed) m_PlayerPoseSpeed=0.f;
        if(!handlingBackpack) m_PlayerIdlePhase=PlayerMotion::Advance(m_PlayerIdlePhase,0.f,PlayerMotion::Idle,motionDt);
    }
    m_PlayerMotion=m_PlayerMoving && !handlingPose?
        (m_PlayerPoseSpeed>PlayerMotion::WalkSpeed+PlayerMotion::StopSpeed?PlayerMotion::Run:PlayerMotion::Walk):PlayerMotion::Idle;
    if(previousMotion==PlayerMotion::Idle) m_PlayerEntryDistance=0.f;
    m_PlayerEntryDistance+=actualDistance;
    const bool limp=m_InjurySite==2 && m_WoundRestRemaining>0.f && !m_Wrapped;
    const float stride=(limp?1.f+.21f*sinf(m_PlayerGaitPhase*6.283185f):1.f)*actualDistance/PlayerMotion::StrideDistance((previousPoseSpeed+m_PlayerPoseSpeed)*.5f);
    // Both foot contacts use the same distance-driven phase as the animation.
    if(m_PlayerMoving && !handlingPose && int((m_PlayerGaitPhase+stride)*2)!=int(m_PlayerGaitPhase*2)) {
        const auto ground=GetTerrain(int(std::lround(m_PlayerX)),int(std::lround(m_PlayerY)));
        const bool soft=ground==Terrain::Forest || ground==Terrain::Field || ground==Terrain::Mountain;
        m_Sounds.emit(m_Interior.model>=0?GameSound::Cue::Indoor:soft?GameSound::Cue::Soil:GameSound::Cue::Paved);
    }
    m_PlayerGaitPhase=PlayerMotion::WrappedPhase(m_PlayerGaitPhase+stride);
	ResolvePlayerDeath();
	// Equal offsets on both ground axes raise the fixed camera without
	// changing the shared projection used by terrain and building meshes.
	const float elevationOffset=WorldContent::ProjectedHeight(m_PlayerElevation)/(2.f*WorldContent::kTileHalfHeightPixels);
    if(m_Interior.model<0 || !m_Renderer) {
        m_CameraX += (m_PlayerX + elevationOffset - m_CameraX) * fminf(1.f, deltaTime * 5.f);
        m_CameraY += (m_PlayerY + elevationOffset - m_CameraY) * fminf(1.f, deltaTime * 5.f);
    }
	SyncSceneActors();
    const bool newDay=DayLighting::WorldDay(m_WorldSeconds)!=previousDay;
    if(m_ConversingResident>=0 &&
       (IsIncapacitated() || m_Sleeping || m_DialogueRemaining<=0.f ||
        !CanTalkToResident(m_ConversingResident) || !PlayerCanReach(m_Residents[m_ConversingResident])))
        DismissDialogue();
    CheckHomeTrespass();
    if(m_HomeVisitor.resident>=0 && !m_Residents[m_HomeVisitor.resident].IsAutonomous()) FinishHomeVisit();
    FindHomeVisitor();
	for(size_t i=0;i<m_Residents.size();++i) {
		ResidentNpc& npc=m_Residents[i];
        if(!npc.IsAutonomous()) continue;
		const float previousX=npc.worldX,previousY=npc.worldY;
        if(newDay) npc.mealsToday=0;
        if(npc.missingItem>=0 && !npc.noticedLoss && npc.home>=0 && HomeAddress(npc.interior)==npc.home &&
           npc.rest==ResidentRest::Awake) {
            npc.noticedLoss=true;
            npc.social.mood=SocialBound(npc.social.mood-4);
            RecordMonitorEvent(npc.village,"missing_property",std::string(ResidentGivenName(int(i)))+"이 보관품 분실을 확인했습니다.");
        }
        if(npc.social.promisedUntil>=0.f || (npc.social.cropDebt && !npc.debtOverdue &&
           m_WorldSeconds>=npc.cropDue) || m_WorldSeconds-npc.social.agedAt>=DayLighting::SecondsPerHour)
            UpdateSocial(int(i));
        npc.hydration=fmaxf(0.f,npc.hydration-motionDt*kHydrationLoss);
        const float energyUsed=motionDt*(npc.walking && npc.machineRecovery<=0.f?(npc.running?1.5f:1.25f):1.f);
        npc.hunger=fminf(ResidentNpc::MealHunger,npc.hunger+energyUsed);
        const bool seated=npc.rest==ResidentRest::Sitting;
        const bool resting=seated || npc.rest==ResidentRest::Sleeping;
        const float restRate=(seated?.65f:1.f)*(resting && DoorProgress(npc.interior.facility,npc.interior.index)>.5f?.90f:1.f);
        npc.fatigue=UpdateHumanFatigue(npc.fatigue,resting?motionDt*restRate:motionDt,npc.walking,resting);
        UpdateResidentHealth(int(i),motionDt);
        if(!npc.IsAutonomous() || npc.car>=0) continue;
        // After the first retreat a resident knows which part of the route is exposed.
        // If basic needs leave no time for another detour, run to water or shelter.
        // This does not grant immunity. Injury still interrupts the trip.
        bool urgentRun=false;
        if(npc.retreatGuard>=0 && npc.threatWait<=0.f && npc.machineRecovery<=0.f &&
           npc.rest!=ResidentRest::Sleeping && npc.interior.model<0 &&
           ((npc.hydration<15.f && npc.supplyItem==ItemArt::RawWater) ||
            (npc.fatigue>=npc.restThreshold && npc.rest!=ResidentRest::Awake))) {
            const auto& guard=m_Guards[npc.retreatGuard];
            const auto p=guard.Position();
            urgentRun=!guard.disabled && std::hypot(npc.worldX-p[0],npc.worldY-p[1])<4.5f;
        }
        const bool suspended=UpdateResidentThreat(npc,urgentRun && m_ResidentThreats[i]==npc.retreatGuard?
            -1:m_ResidentThreats[i],motionDt);
        if(npc.machineRecovery>0.f) {
            npc.walking=npc.running=false; npc.stepDistance=0.f;
            npc.machineRecovery=fmaxf(0.f,npc.machineRecovery-motionDt);
            continue;
        }
        if(suspended && int(i)==m_HomeVisitor.resident) FinishHomeVisit();
        if(suspended && npc.usesBuildingSurface && npc.interior.model<0 && npc.jobSite<0) {
            // On a doorstep a sideways retreat can run into the door frame.
            const auto home=ResidentHomeEntrance(npc);
            if(home.model>=0) WalkResidentThroughDoor(npc,home,false);
        }
        if(int(i)==m_ConversingResident) {
            FaceResidentTowardPlayer(npc);
            npc.gaitPhase=PlayerMotion::Advance(npc.gaitPhase,0.f,PlayerMotion::Idle,motionDt);
            if(int(i)==m_HomeVisitor.resident) m_HomeVisitor.until+=motionDt;
            continue;
        }
        if(!suspended && motionDt>0.f && m_PumpState==PumpState::Operational &&
           npc.hydration<35.f) TryResidentPumpDrink(int(i));
        if(!suspended && (int(i)!=m_HomeVisitor.resident || !UpdateHomeVisitor(npc))) UpdateResidentRoutine(i,motionDt);

        if(!suspended && motionDt>0.f) TryResidentRide(int(i));
        if(npc.car>=0) continue;
        if(!suspended && int(i)!=m_HomeVisitor.resident) ClearResidentLane(npc);
        // A long shift can span several districts. A worker who would miss the
        // next meal, water or rest stop walks back and forth without ever arriving.
        // Jog long stretches, then slow for the doorway. All needs still advance.
        const auto& workplace=m_CityWorkshops[npc.village];
        const bool commute=npc.jobSite<0 && npc.workDestination>=0 &&
            ((npc.crateOrderPending && npc.workDestination==npc.crateWorkshop) ||
             (workplace.worker==int(i) && npc.workDestination==workplace.site &&
              (HasResidentPowerOrder(int(i)) || workplace.oreOrder==OreOrder::Pending)));
        // A detour to a second outlet may exceed the time left to drink.
        // Only accelerate the journey, never the refill or the safety checks.
        const bool waterTrip=npc.supplyItem==ItemArt::RawWater && npc.supplySite>=0 &&
            npc.workDestination==npc.supplySite && npc.hydration<35.f && npc.interior.model<0 &&
            !npc.drinkingWater && (npc.hydration<15.f ||
                float(npc.workRoute.size())*kHydrationLoss/kResidentWalkSpeed>npc.hydration-10.f);
        const bool mealTrip=workplace.worker==int(i) && HasResidentPowerOrder(int(i)) &&
            npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
            !npc.meals && !npc.belongings[ItemArt::Crop] && npc.workDestination>=0 &&
            (npc.workDestination==npc.field || npc.workDestination==npc.foodSupply);
        const bool run=suspended || urgentRun || ((commute || waterTrip || mealTrip) &&
            npc.workRoute.size()>(npc.running?6u:24u));
		const float dx=npc.goalX-npc.worldX,dy=npc.goalY-npc.worldY;
		const float distance=sqrtf(dx*dx+dy*dy);
		if(distance>.003f) {
            const float mobility=npc.health<35.f?.62f:npc.woundAge>0.f?.83f:1.f;
            const float speed=(run?PlayerMotion::RunSpeed:kResidentWalkSpeed)*mobility;
            const float step=(std::min)(distance,motionDt*speed);
            InteriorTarget nearby;
            if(int(i)==m_HomeVisitor.resident && m_HomeVisitor.stage>=HomeVisit::Invited)
                nearby=HomeEntrance(m_HomeVisitor.home);
            else if(npc.jobSite>=0) nearby=HomeEntrance(npc.jobSite);
            else if(npc.rest==ResidentRest::Entering || npc.rest==ResidentRest::ToSofa || npc.usesBuildingSurface || npc.interior.model>=0)
                nearby=ResidentHomeEntrance(npc);
            const int substeps=(std::max)(1,int(std::ceil(step/.04f)));
            const float stepX=dx/distance*step/substeps,stepY=dy/distance*step/substeps;
            for(int move=0;move<substeps;++move) {
                if(stepX!=0.f) TryMoveResident(npc,npc.worldX+stepX,npc.worldY,nearby);
                if(stepY!=0.f) TryMoveResident(npc,npc.worldX,npc.worldY+stepY,nearby);
            }
            if(npc.interior.model<0 && (npc.rest==ResidentRest::LeavingSofa || npc.rest==ResidentRest::LeavingBed)) {
                npc.rest=ResidentRest::Awake;
                npc.rethinkAt=0.f;
                npc.workRoute.clear();
            }
			Actor* actor=m_SceneGraph.FindActor(m_ResidentActors[i]);
			if(actor) actor->SetPosition(npc.worldX,npc.worldY);
		}
        const float movedX=npc.worldX-previousX,movedY=npc.worldY-previousY;
        const float moved=std::hypot(movedX,movedY);
        const bool walking=moved>.00001f;
        if(walking!=npc.walking) { npc.gaitPhase=0.f; npc.stepDistance=0.f; }
        npc.walking=walking;
        npc.running=walking && run;
        if(walking) {
            npc.stepDistance+=moved;
            npc.facing=PlayerMotion::Direction(movedX-movedY,movedX+movedY);
        } else if(npc.jobProgress>0.f && npc.interior.model>=0 && !suspended) {
            const auto& target=npc.interior;
            const auto desk=WorkshopBench(target.model);
            const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
            const auto look=ModularBuildings::Rotate({desk.x-local.x,desk.y-local.y,0.f},target.facingX,target.facingY);
            npc.facing=PlayerMotion::Direction(look.x-look.y,look.x+look.y);
        }
        const auto motion=npc.running?PlayerMotion::Run:walking?PlayerMotion::Walk:PlayerMotion::Idle;
        npc.gaitPhase=PlayerMotion::Advance(npc.gaitPhase,moved,motion,motionDt);
    }
	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, ActiveChunkRadius());
	if(!m_MapOpen && !m_VitalsOpen && !m_BagOpen && !m_CraftingOpen) {
        if(m_PlayerMoving && !m_ResidentPanel && !m_HomeLayoutOpen && m_ConversingResident<0)
            m_DialogueRemaining=fminf(m_DialogueRemaining,1.5f);
        m_DialogueRemaining=fmaxf(0.f,m_DialogueRemaining-deltaTime);
    }
    if((m_DialogueRemaining<=0.f && !m_DialogueText.empty()) ||
       (m_HomeLayoutOpen && (m_DialogueRemaining<=0.f || !IsPlayersHome(HomeAddress(m_Interior)))))
        DismissDialogue();
	m_BagSiteCheckTimer -= deltaTime;
	if(m_BagSiteCheckTimer <= 0.f) {
        m_BagSiteCheckTimer=.3f;
        if(m_PlayerMoving && m_Interior.model<0) {
            const auto door=FindInteriorEntrance();
            if(door.model>=0) LearnAddress(HomeResident(HomeAddress(door)));
        }
        if(StorageOpen() && !StorageAccessible()) DismissDialogue();
        else if(StorageOpen() && m_OpenBox.first>=0 && SupplyKey()>=0 &&
                m_VisibleFinds!=ContainerFinds(m_OpenBox.second)) RefreshStorage();
        else if(m_BagOpen && !StorageOpen() && (!CanUseBackpack() || InventoryLockerSite()!=m_BagSite)) ShowResources();
    }

    m_Weapons.FinishReload(deltaTime);

}

bool PrototypeWorld::CanHost(const ResidentNpc& resident) const
{
    return resident.IsAutonomous() && resident.rest==ResidentRest::Awake &&
        resident.threatWait<=0.f && resident.machineRecovery<=0.f;
}

bool PrototypeWorld::PlayerCanReach(const ResidentNpc& resident) const
{
    const float distance=std::hypot(resident.worldX-m_PlayerX,resident.worldY-m_PlayerY);
    return distance<2.6f && CanReachResident({m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,
        m_PlayerUsesBuildingSurface,m_Interior},resident,distance);
}

int PrototypeWorld::SocialBound(int value,int low)
{
    return (std::max)(low,(std::min)(100,value));
}

void PrototypeWorld::Remember(SocialMemory& s,SocialEvent event,int item,float time,int change)
{
    if(event==s.history[0].event && item==s.history[0].item && time-s.history[0].at<5.f && !change) return;
    std::move_backward(s.history.begin(),s.history.end()-1,s.history.end());
    s.history[0]={event,item,change,time};
}

const char* PrototypeWorld::SocialItemName(int item)
{
    switch(item) {
    case ItemArt::Crop: return "작물";
    case ItemArt::Water: return "식수";
    case ItemArt::Wood: return "목재";
    case ItemArt::Scrap: return "고철";
    case ItemArt::MachinePart: return "기계부품";
    case ItemArt::Ration: return "보존 식량";
    case ItemArt::MedicalSupplies: return "의료 소모품";
    case ItemArt::Fiber: return "식물 섬유";
    default: return "";
    }
}

const char* PrototypeWorld::SocialEventText(SocialEvent event)
{
    switch(event) {
    case SocialEvent::Greeting: return "처음 인사를 나눴습니다.";
    case SocialEvent::Reunion: return "오랜만에 다시 안부를 나눴습니다.";
    case SocialEvent::SmallTalk: return "안부를 나눴습니다.";
    case SocialEvent::Interrupted: return "자꾸 말을 걸어 불편해합니다.";
    case SocialEvent::Refused: return "거듭된 권유를 사양했습니다.";
    case SocialEvent::Surplus: return "여분으로 받아 두었습니다.";
    case SocialEvent::Food: return "부족한 끼니를 챙겨 주었습니다.";
    case SocialEvent::Water: return "마실 물을 구해 주었습니다.";
    case SocialEvent::Material: return "작업에 모자란 자재를 건넸습니다.";
    case SocialEvent::Trade: return "약속한 물품을 서로 교환했습니다.";
    case SocialEvent::Teaching: return "새로운 기술을 알려 주었습니다.";
    case SocialEvent::Trespass: return "경고를 무시하고 다시 집에 들어갔습니다.";
    case SocialEvent::Repaid: return "먼저 받은 몫을 돌려주었습니다.";
    case SocialEvent::Apology: return "사과를 전했습니다.";
    case SocialEvent::SharedMeal: return "이웃과 음식을 나눴습니다.";
    case SocialEvent::Rumor: return "가까운 이웃에게 당신 이야기를 들었습니다.";
    case SocialEvent::Witness: return "근처에서 있었던 일을 직접 봤습니다.";
    case SocialEvent::Request: return "이제 스스로 구할 수 있어 부탁을 거뒀습니다.";
    case SocialEvent::Promise: return "필요한 물품을 구해 주기로 했습니다.";
    case SocialEvent::Fulfilled: return "약속한 물품을 제때 구해 주었습니다.";
    case SocialEvent::Broken: return "기다리던 물품을 받지 못했습니다.";
    case SocialEvent::Cooperative: return "함께 작업을 마쳤습니다.";
    case SocialEvent::Treated: return "부상당했을 때 치료해 주었습니다.";
    case SocialEvent::Theft: return "집에서 허락 없이 물건을 가져갔습니다.";
    case SocialEvent::Restitution: return "가져간 물건을 돌려주었습니다.";
    default: return "아직 나눈 이야기가 없습니다.";
    }
}

bool PrototypeWorld::TrustedForPrivacy(const ResidentNpc& npc)
{
    return !(npc.theftWitnessed && npc.missingItem>=0) && npc.social.trust>=0 && npc.social.caution<30 && npc.social.grievance<18;
}

// The score measures a shortage before a transfer, never the price of an item.
// Active work and an actual lack of reserves matter more than a generic preference.
int PrototypeWorld::ResidentNeed(int resident,int item) const
{
    const auto& npc=m_Residents[resident];
    if(item==ItemArt::Water) {
        const bool dry=npc.role==0 && npc.field>=0 && !npc.waterToCarry &&
            NextCropAction(npc.cropPlot)==CropAction::Water &&
            npc.drinkingWater+(std::max)(0,npc.homeWater-1)<2;
        if(dry && (npc.drinkingWater || npc.homeWater || npc.hydration>=35.f)) return 4;
        if(npc.drinkingWater || npc.waterToCarry || npc.hydration>=60.f) return 0;
        if(npc.homeWater) return npc.hydration<35.f?2:0;
        return npc.hydration<15.f?10:npc.hydration<35.f?7:3;
    }
    if(item==ItemArt::Crop) {
        if(npc.meals || npc.belongings[item] || npc.mealsToday>=2) return 0;
        if(npc.pantry) return npc.hunger>=ResidentNpc::MealHunger?2:0;
        if(npc.hunger>=ResidentNpc::MealHunger) return npc.field<0?10:8;
        return npc.hunger>ResidentNpc::MealHunger*.75f?5:2;
    }
    if(item==ItemArt::Wood) {
        const int missing=kCrateWood-npc.belongings[item]-npc.homeSupplies[item];
        if(missing<=0) return 0;
        if(npc.crateOrderPending) return missing==1?7:4;
        return npc.personalCrates==0?1:0;
    }
    if(item==ItemArt::Scrap || item==ItemArt::MachinePart) {
        if(npc.belongings[item]+npc.homeSupplies[item]>=kWorkshopMaterialCost) return 0;
        if(HasResidentPowerOrder(resident)) return 7;
        return m_CityWorkshops[npc.village].worker==resident?2:0;
    }
    return 0;
}

int PrototypeWorld::CurrentRequest(int resident) const
{
    int result=-1,best=2;
    for(int item:{ItemArt::Water,ItemArt::Crop,ItemArt::Wood,ItemArt::MachinePart,ItemArt::Scrap}) {
        const int need=ResidentNeed(resident,item);
        if(m_Residents[resident].relationship<=-25 && need<8) continue;
        if(need>best) {result=item;best=need;}
    }
    return result;
}

void PrototypeWorld::RememberPlayer(int resident,SocialEvent event,int item,int change)
{
    auto& npc=m_Residents[resident];
    const int old=npc.relationship;
    npc.relationship=SocialBound(old+change);
    Remember(npc.social,event,item,m_WorldSeconds,npc.relationship-old);
}

void PrototypeWorld::ObserveSocialAction(int resident,int impact)
{
    const auto& actor=m_Residents[resident];
    if(!impact || !PlayerCanReach(actor)) return;
    for(int i=0;i<int(m_Residents.size());++i) {
        if(i==resident) continue;
        auto& witness=m_Residents[i];
        if(!CanHost(witness) || !PlayerCanReach(witness)) continue;
        const float d=std::hypot(actor.worldX-witness.worldX,actor.worldY-witness.worldY);
        if(d>WorldContent::MetresToTiles(3.f) ||
           !CanReachResident({actor.worldX,actor.worldY,actor.elevation,actor.floor,
               actor.usesBuildingSurface,actor.interior},witness,d)) continue;
        witness.social.reputation=SocialBound(witness.social.reputation+impact);
        Remember(witness.social,SocialEvent::Witness,-1,m_WorldSeconds,impact>0?1:-1);
    }
}

void PrototypeWorld::UpdateSocial(int resident)
{
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    // Mood settles within hours. Personal knowledge, respect and trust survive sleep.
    const int hours=int(std::floor(m_WorldSeconds/DayLighting::SecondsPerHour)-
                        std::floor(s.agedAt/DayLighting::SecondsPerHour));
    if(hours>0) {
        const int days=int(DayLighting::WorldDay(m_WorldSeconds)-DayLighting::WorldDay(s.agedAt));
        s.agedAt=m_WorldSeconds;
        s.mood+=s.mood<0?(std::min)(hours,-s.mood):-(std::min)(hours,s.mood);
        if(days>0) {
            s.gratitude=SocialBound(s.gratitude-days,0);
            s.dependence=SocialBound(s.dependence-days,0);
            s.caution=SocialBound(s.caution-days,0);
            if(s.grievance<18) s.grievance=SocialBound(s.grievance-days,0);
            if(s.lastTalk>=0.f && m_WorldSeconds-s.lastTalk>3.f*DayLighting::SecondsPerDay)
                s.closeness=SocialBound(s.closeness-days,0);
        }
    }
    if(s.cropDebt>0 && npc.cropDue<0.f) npc.cropDue=m_WorldSeconds+2.f*DayLighting::SecondsPerDay;
    if(s.cropDebt>0 && !npc.debtOverdue && m_WorldSeconds>=npc.cropDue) {
        npc.debtOverdue=true;
        s.trust=SocialBound(s.trust-6);s.grievance=SocialBound(s.grievance+6,0);
        RememberPlayer(resident,SocialEvent::Broken,ItemArt::Crop,-3);
        RecordMonitorEvent(npc.village,"promise_broken","빌린 작물을 돌려줄 기한이 지났습니다.");
    }
    if(s.promisedUntil<0.f) return;
    const int item=s.requestedItem;
    if(m_WorldSeconds>=s.promisedUntil) {
        const int penalty=6+(npc.generosity<40?3:1);
        s.trust=SocialBound(s.trust-penalty);
        s.grievance=SocialBound(s.grievance+penalty,0);
        s.mood=SocialBound(s.mood-4);
        RememberPlayer(resident,SocialEvent::Broken,item,-3);
        RecordMonitorEvent(npc.village,"promise_broken","주민이 기다리던 물품 전달 기한이 지났습니다.");
    } else if(ResidentNeed(resident,item)>0) return;
    else RememberPlayer(resident,SocialEvent::Request,item,0);
    s.promisedUntil=-1.f;
    s.requestedItem=-1;
}

void PrototypeWorld::RecordConversation(int resident)
{
    UpdateSocial(resident);
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    const float since=m_WorldSeconds-s.lastTalk;
    const bool first=s.lastTalk<0.f;
    // Ignore a second click, including a double tap while navigating dialogue.
    if(!first && since<2.f) return;
    s.lastTalk=m_WorldSeconds;
    const bool busy=npc.jobSite>=0 || npc.walking || npc.crateOrderPending || HasResidentPowerOrder(resident);
    const bool tired=npc.fatigue>=npc.restThreshold || npc.hydration<35.f ||
        npc.hunger>=ResidentNpc::MealHunger || npc.rest!=ResidentRest::Awake;
    const bool unwelcome=npc.relationship<0 || s.grievance>3 || s.trust<0 || s.mood< -3;
    const bool unresolved=s.grievance>=6 || s.trust<=-6 || npc.relationship<=-12;
    if(!first && (unresolved || (since<DayLighting::SecondsPerHour && (busy || tired || unwelcome)))) {
        const int penalty=1+int(tired)+int(npc.generosity<35 && unwelcome);
        s.grievance=SocialBound(s.grievance+penalty,0);
        s.mood=SocialBound(s.mood-penalty);
        s.caution=SocialBound(s.caution+int(unwelcome),0);
        RememberPlayer(resident,SocialEvent::Interrupted,-1,-penalty);
        return;
    }
    if(!unwelcome && !busy && !tired) LearnAddress(resident);
    if(first) {RememberPlayer(resident,SocialEvent::Greeting,-1,0);return;}
    if(since<DayLighting::SecondsPerHour) return;
    const bool reunion=since>=2.f*DayLighting::SecondsPerDay;
    const bool friendly=npc.relationship>=18 && s.trust>=3 && !tired && !busy && !unwelcome;
    // Chat can maintain a friendship but cannot manufacture trust or start one.
    if(friendly) {
        s.mood=SocialBound(s.mood+(reunion?3:1));
        if(s.closeness<20) ++s.closeness;
    }
    RememberPlayer(resident,reunion?SocialEvent::Reunion:SocialEvent::SmallTalk,-1,
        friendly && reunion && npc.relationship<35?1:0);
}

// Return the actual number delivered. A refusal never removes an item or
// advances a promise. The same transfer is used by shortcuts and bag actions.
int PrototypeWorld::TransferToResident(int resident,int item)
{
    if(!RequireBackpack()) return 0;
    if(resident<0 || resident>=int(m_Residents.size()) || IsIncapacitated() || m_Sleeping ||
       BackpackBusy() || !PlayerCanReach(m_Residents[resident])) return 0;
    if(item!=ItemArt::Water && item!=ItemArt::Crop && item!=ItemArt::Wood &&
       item!=ItemArt::Scrap && item!=ItemArt::MachinePart) return 0;
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    int& destination=item==ItemArt::Water?npc.drinkingWater:npc.belongings[item];
    if(m_Resources[item]<=0 || destination>=kResidentStorageLimit) return 0;
    UpdateSocial(resident);
    const int need=ResidentNeed(resident,item);
    const bool returning=item==ItemArt::Crop && s.cropDebt>0;
    const bool promised=s.requestedItem==item && s.promisedUntil>=0.f;
    if(!CanTalkToResident(resident)) {
        // Refusing conversation need not prevent a debt being repaid or urgent aid.
        if(!CanHost(npc) || (size_t(resident)<m_ResidentThreats.size() && m_ResidentThreats[resident]>=0) ||
           (!returning && !promised && need<8)) return 0;
    }
    const bool repeat=s.lastItem==item && s.lastGift>=0.f && m_WorldSeconds-s.lastGift<DayLighting::SecondsPerDay;
    // A craftsperson can take a spare pair of parts for the two existing jobs.
    // Only the actual unmet portion is socially valuable.
    const int stockLimit=(item==ItemArt::MachinePart || item==ItemArt::Scrap)?2:
        item==ItemArt::Wood?kCrateWood:1;
    if(!returning && !need && (destination>=stockLimit || (repeat && s.lastGiftCount>=stockLimit))) {
        if(s.lastRefusal<0.f || m_WorldSeconds-s.lastRefusal>=3.f) {
            const bool pressure=s.lastRefusal>=0.f && m_WorldSeconds-s.lastRefusal<DayLighting::SecondsPerHour;
            s.lastRefusal=m_WorldSeconds;
            if(pressure) {s.grievance=SocialBound(s.grievance+2,0);s.mood=SocialBound(s.mood-1);}
            RememberPlayer(resident,SocialEvent::Refused,item,pressure?-1:0);
        }
        return 0;
    }
    m_Age.Move(item,m_Resources[item],1);
    --m_Resources[item];
    ++destination;
    s.lastGiftCount=repeat?(std::min)(100,s.lastGiftCount+1):1;
    s.lastItem=item;s.lastGift=m_WorldSeconds;
    if(returning) {
        --s.cropDebt;
        if(!s.cropDebt) {npc.cropDue=-1.f;npc.debtOverdue=false;}
        // Returning borrowed food is not a new gift. Repeated withdrawals and
        // returns during the same day cannot be used to build trust.
        if(s.lastReward<0.f || m_WorldSeconds-s.lastReward>=DayLighting::SecondsPerDay) {
            s.trust=SocialBound(s.trust+1);
            s.lastReward=m_WorldSeconds;
        }
        RememberPlayer(resident,SocialEvent::Repaid,item,0);
    } else if(!need) {
        RememberPlayer(resident,SocialEvent::Surplus,item,0);
    } else {
        const bool recent=s.lastReward>=0.f && m_WorldSeconds-s.lastReward<DayLighting::SecondsPerHour;
        const bool fits=(npc.role==1 && item==ItemArt::Crop) ||
            (npc.role==2 && item==ItemArt::MachinePart) || (npc.role==0 && item==ItemArt::Wood);
        const int value=need+int(fits)+int(npc.generosity>=70)+int(s.dependence>=6);
        const int gain=(recent?0:value/(repeat?3:1));
        const bool serious=s.trust<=-6 || s.grievance>=12;
        const int warmth=serious?gain/3:npc.relationship>=60?gain/2:gain;
        s.gratitude=SocialBound(s.gratitude+gain,0);
        s.dependence=SocialBound(s.dependence+gain/3,0);
        s.mood=SocialBound(s.mood+gain/2);
        s.closeness=SocialBound(s.closeness+gain/3,0);
        if(gain>0) {
            s.lastReward=m_WorldSeconds;
            s.caution=SocialBound(s.caution-gain/3,0);
            if(!serious && need>=3) s.trust=SocialBound(s.trust+gain/3);
        }
        if(promised) {
            s.trust=SocialBound(s.trust+(recent?1:4));
            s.grievance=SocialBound(s.grievance-2,0);
        }
        const auto event=promised?SocialEvent::Fulfilled:item==ItemArt::Water?SocialEvent::Water:
            item==ItemArt::Crop?SocialEvent::Food:SocialEvent::Material;
        RememberPlayer(resident,event,item,warmth);
        if(gain>=6) ObserveSocialAction(resident,1);
    }
    if(promised) {s.requestedItem=-1;s.promisedUntil=-1.f;}
    RecordMonitorEvent(npc.village,"supplies","플레이어가 주민에게 "+std::string(SocialItemName(item))+" 1개를 전달했습니다.");
    return 1;
}

void PrototypeWorld::DealWithResident(bool apologize,bool offerWater)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_BagOpen) return;
    const int i=FindResidentForAction();
    if(i<0 || !CanHost(m_Residents[i]) || !PlayerCanReach(m_Residents[i])) {
        SetDialogue("[교류] 깨어 있는 주민에게 가까이 가세요.");return;
    }
    auto& npc=m_Residents[i];
    auto& s=npc.social;
    UpdateSocial(i);
    if(apologize) {
        if(!s.grievance || (s.lastApology>=0.f && m_WorldSeconds-s.lastApology<DayLighting::SecondsPerDay)) {
            SetDialogue("[사과] 지금은 더 할 말이 없습니다.");return;
        }
        s.lastApology=m_WorldSeconds;
        s.grievance=SocialBound(s.grievance-(npc.generosity>=50?4:2),0);
        s.mood=SocialBound(s.mood+1);
        RememberPlayer(i,SocialEvent::Apology,-1,npc.relationship<0?1:0);
        SetDialogue("[사과] "+std::string(s.grievance>0 || s.trust<0?
            "사과는 들었어. 이제 행동으로 보여 줘.":"알겠어. 다음엔 조심해 줘."));return;
    }
    if(!CanTalkToResident(i) && ((size_t(i)<m_ResidentThreats.size() && m_ResidentThreats[i]>=0) ||
       (!offerWater && s.promisedUntil<0.f && CurrentRequest(i)<0))) {
        SetDialogue("[교류] 지금은 이야기하고 싶지 않아.");return;
    }
    if(offerWater || s.promisedUntil>=0.f) {
        if(!RequireBackpack()) return;
        const int item=offerWater?ItemArt::Water:s.requestedItem;
        if(!m_Resources[item]) {SetDialogue("[인계] 배낭에 "+std::string(SocialItemName(item))+" 1개가 필요합니다.");return;}
        if(!TransferToResident(i,item)) {SetDialogue("[인계] 지금은 더 받을 수 없어.");return;}
        SetDialogue("[인계] "+std::string(SocialItemName(item))+" 1개 전달\n"+SocialSummary(i,false));
        return;
    }
    const int item=CurrentRequest(i);
    if(item<0) {SetDialogue("[부탁] 지금은 필요한 물건이 없어. 고마워.");return;}
    if(item==ItemArt::Crop && s.cropDebt>0) {
        SetDialogue("[부탁] 먼저 빌려 간 작물을 돌려줘.  Ctrl+Y");return;
    }
    s.requestedItem=item;
    s.promisedUntil=m_WorldSeconds+DayLighting::SecondsPerDay;
    RememberPlayer(i,SocialEvent::Promise,item,0);
    SetDialogue("[약속] 하루 안에 "+std::string(SocialItemName(item))+" 1개 전달 · Shift+I\n"+
        "상대가 먼저 구하면 약속이 해제됩니다. · Alt+J 주민 수첩",i);
}

void PrototypeWorld::RecordTrade(int resident,int item)
{
    UpdateSocial(resident);
    auto& s=m_Residents[resident].social;
    if(s.lastTrade<0.f || m_WorldSeconds-s.lastTrade>=DayLighting::SecondsPerDay) {
        // Simple, fair trades build limited familiarity, not intimate trust.
        if(s.trust<6) s.trust=SocialBound(s.trust+1);
        if(s.closeness<8) ++s.closeness;
        s.lastTrade=m_WorldSeconds;
        RememberPlayer(resident,SocialEvent::Trade,item,0);
    }
}

void PrototypeWorld::RecordTeaching(int resident,bool job)
{
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    const int value=job?9:4;
    s.respect=SocialBound(s.respect+value+(npc.role==2?3:0),0);
    s.trust=SocialBound(s.trust+value/2);
    s.closeness=SocialBound(s.closeness+2,0);
    RememberPlayer(resident,SocialEvent::Teaching,-1,s.grievance>=12?0:value);
}

void PrototypeWorld::ChangeSocialIdentity(int successor)
{
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& npc=m_Residents[i];
        if(i!=m_ControlledResident && npc.social.history[0].event!=SocialEvent::None)
            m_PeerMemories[{i,m_ControlledResident}]={npc.relationship,npc.social};
        auto found=m_PeerMemories.find({i,successor});
        if(found!=m_PeerMemories.end()) {
            npc.relationship=found->second.liking;
            npc.social=found->second.social;
            m_PeerMemories.erase(found);
        } else {
            npc.relationship=0;
            npc.social={};
            npc.social.agedAt=m_WorldSeconds;
        }
    }
}

void PrototypeWorld::ShareAidMemory(int requester,int donor,int item)
{
    // Debt belongs to the lender's memory of the borrower. A return is a
    // transfer of existing surplus, not another gift or a source of new food.
    if(item==ItemArt::Crop) {
        auto owed=m_PeerMemories.find({requester,donor});
        if(owed!=m_PeerMemories.end() && owed->second.social.cropDebt>0) {
            auto& lender=owed->second;
            --lender.social.cropDebt;
            lender.social.grievance=SocialBound(lender.social.grievance-2,0);
            if(!lender.social.cropDebt) lender.social.lastGift=-1.f;
            const int prior=lender.liking;
            lender.liking=SocialBound(prior+2);
            lender.social.trust=SocialBound(lender.social.trust+2);
            Remember(lender.social,SocialEvent::Repaid,item,m_WorldSeconds,lender.liking-prior);
            return;
        }
        const int opinion=ResidentAffinity(donor,requester);
        auto& creditor=m_PeerMemories[{donor,requester}];
        if(!creditor.social.cropDebt) creditor.social.lastGift=m_WorldSeconds;
        creditor.liking=opinion;
        creditor.social.cropDebt=(std::min)(3,creditor.social.cropDebt+1);
    }
    const int before=ResidentAffinity(requester,donor);
    auto& pair=m_PeerMemories[{requester,donor}];
    auto& s=pair.social;
    if(s.lastReward>=0.f && m_WorldSeconds-s.lastReward<DayLighting::SecondsPerDay) return;
    const bool meal=item==ItemArt::Crop;
    const bool emergency=item==ItemArt::Water && m_Residents[requester].hydration<25.f;
    const int gratitude=meal?(m_Residents[requester].hunger>=ResidentNpc::MealHunger?4:1):emergency?6:2;
    pair.liking=SocialBound(before+gratitude);
    s.trust=SocialBound(s.trust+gratitude/2);
    s.gratitude=SocialBound(s.gratitude+gratitude,0);
    s.closeness=SocialBound(s.closeness+1,0);
    s.lastReward=m_WorldSeconds;s.agedAt=m_WorldSeconds;
    Remember(s,meal?SocialEvent::SharedMeal:item==ItemArt::Water?SocialEvent::Water:SocialEvent::Cooperative,item,m_WorldSeconds,pair.liking-before);
}

std::string PrototypeWorld::ResidentTaskNote(int index) const
{
    const auto& npc=m_Residents[index];
    const auto& shop=m_CityWorkshops[npc.village];
    if(npc.goingToMarket && npc.workDestination==npc.market && npc.threatWait<=0.f && npc.rest==ResidentRest::Awake)
        return npc.walking?"장터로 이동 중":"장터에서 이웃을 기다리는 중";
    if(npc.theftWitnessed && npc.missingItem>=0) return "분실품 반환 요청 · "+std::string(SocialItemName(npc.missingItem));
    if(npc.woundAge>=12.f*DayLighting::SecondsPerHour) return "감염 악화 · 응급 처치 필요";
    if(npc.woundAge>0.f) return "상처 치료 요청 · 붕대 필요";
    if(npc.dryTime>0.f) return "탈수 · 식수 필요";
    if(npc.hungryTime>0.f) return "끼니를 거름 · 식량 필요";
    if(npc.machineRecovery>0.f) return "부상 회복 중";
    if(npc.threatWait>0.f) return "위험을 피해 대기 중";
    if(npc.car>=0) return "공공 자율주행차로 이동 중";
    if(npc.rest==ResidentRest::Sleeping) return "자택 침대에서 수면 중";
    if(npc.rest==ResidentRest::Sitting) return "자택 소파에서 휴식 중";
    if(npc.rest==ResidentRest::LeavingBed || npc.rest==ResidentRest::LeavingSofa) return "외출 준비 중";
    if(npc.lostFriend>=0 && npc.mournUntil>m_WorldSeconds)
        return std::string(ResidentGivenName(npc.lostFriend))+"을 추모 중";
    if(npc.rest!=ResidentRest::Awake) return "쉬기 위해 귀가 중";
    if(npc.jobSite>=0) {
        if(npc.jobTask==LeavingShop) return "공방에서 퇴근 중";
        if(npc.jobProgress<=0.f) return "실내 작업대로 이동 중";
        const char* task=npc.jobTask==MakeCrate?"보관 상자 제작":npc.jobTask==RefineOre?"광석 가공":
            npc.jobTask==MakeShaft?"구동축 조립":"착암기 제작";
        return std::string(task)+" 중 · "+std::to_string(int(100.f*npc.jobProgress/kBenchDuration))+"%";
    }
    if(npc.hydration<35.f) return "마실 물 확보 중";
    if(npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2) return "먹을 것 확보 중";
    if(npc.role==0 && npc.field>=0 && NextCropAction(npc.cropPlot)==CropAction::Water)
        return ResidentNeed(index,ItemArt::Water)>0?"재배지에 줄 물이 필요함":"재배지 물 주기 준비";
    if(npc.nextShift>m_WorldSeconds) return "공방 입구가 위험해 출근 보류";
    if(shop.worker==index && shop.oreOrder==OreOrder::Pending) return "광석 의뢰를 위해 출근 중";
    if(npc.crateOrderPending) return npc.belongings[ItemArt::Wood]<kCrateWood?"상자용 목재 준비 중":"상자 제작을 위해 출근 중";
    if(HasResidentPowerOrder(index)) {
        if(npc.belongings[ItemArt::Scrap]<kWorkshopMaterialCost) return "공방에 쓸 고철 확보 중";
        if(npc.belongings[ItemArt::MachinePart]<kWorkshopMaterialCost) return "기계부품 확보 중";
        return "공방으로 출근 중";
    }
    if(npc.walking && npc.workDestination==npc.home) return "집으로 이동 중";
    if(npc.walking && npc.field>=0 && npc.workDestination==npc.field) return "밭으로 이동 중";
    return npc.walking?"생활 물자 확보 중":"개인 정비 중";
}

std::string PrototypeWorld::SocialSummary(int resident,bool details) const
{
    const auto& npc=m_Residents[resident];
    const auto& s=npc.social;
    std::string text="[사이] ";
    if(s.grievance>=12 || s.trust< -5) text+="아직 풀리지 않은 앙금이 있습니다.";
    else if(s.caution>=10 || npc.relationship<0) text+="거리를 두고 있습니다.";
    else if(s.closeness>=8 && s.trust>=6) text+="마음을 터놓는 사이입니다.";
    else if(s.respect>=8) text+="당신의 솜씨를 인정합니다.";
    else if(s.gratitude>=4) text+="지난 도움을 고맙게 생각합니다.";
    else if(s.reputation>=2) text+="이웃을 돕는 모습을 기억합니다.";
    else if(s.history[0].event==SocialEvent::None) text+="아직 낯선 사이입니다.";
    else text+="안부를 주고받는 사이입니다.";
    if(s.promisedUntil>=0.f) {
        text+="\n[약속] "+std::string(SocialItemName(s.requestedItem))+" 1개 · Shift+I 전달 · "+
              std::to_string(int(std::ceil((std::max)(0.f,s.promisedUntil-m_WorldSeconds)/
                  DayLighting::SecondsPerHour)))+"시간 이내";
    } else if(s.cropDebt) text+="\n[반환] 빌린 작물 "+std::to_string(s.cropDebt)+"개 · Ctrl+Y";
    else {
        const int item=CurrentRequest(resident);
        if(item>=0) text+="\n[부탁] "+std::string(SocialItemName(item))+" 1개가 부족해. · Shift+I 약속";
    }
    if(s.cropDebt && npc.cropDue>=0.f) text+=npc.debtOverdue?" · 연체됨":" · 남은 시간 "+
        std::to_string(int(ceilf(fmaxf(0.f,npc.cropDue-m_WorldSeconds)/DayLighting::SecondsPerHour)))+"시간";
    if(s.grievance>0) text+="\nAlt+I  사과하기";
    if(details) {
        if(npc.home>=0 && (npc.addressKnown || SiteInspected(npc.home))) text+="\n[거처] "+WorkSiteAddress(npc.home)+" · Ctrl+M";
        text+="\n[현재 활동] "+ResidentTaskNote(resident);
        if(s.closeness>=3 || s.trust>=3) text+=npc.generosity>=70?"\n나눔을 중시함":npc.generosity<35?"\n신중한 성격":"\n실용적인 성격";
        if(s.mood<0) text+=" · 예민함";
        else if(s.mood>0) text+=" · 기분이 좋음";
        // Personal ties are directional. Show only people this resident actually trusts.
        int close=0;
        for(auto it=m_PeerMemories.lower_bound({resident,0});
            it!=m_PeerMemories.end() && it->first.first==resident;++it) {
            const int other=it->first.second;
            if(!m_Residents[other].IsAutonomous() || !HasPersonalBond(it->second)) continue;
            if(close<3) text+=(close?" · ":std::string("\n[가까운 이웃] "))+ResidentGivenName(other);
            ++close;
        }
        if(close>3) text+=" 외 "+std::to_string(close-3)+"명";
        for(const auto& entry:s.history) {
            if(entry.event==SocialEvent::None) break;
            text+="\n";
            if(entry.item>=0) text+=std::string(SocialItemName(entry.item))+" · ";
            text+=SocialEventText(entry.event);
            if(entry.change!=0) text+=entry.change>0?" (+)":" (-)";
        }
    } else if(s.history[0].event!=SocialEvent::None) {
        text+="\n";
        text+=SocialEventText(s.history[0].event);
        if(s.history[0].event==SocialEvent::Greeting || s.history[0].event==SocialEvent::SmallTalk) {
            for(const auto& e:s.history) {
                if(e.event==SocialEvent::Fulfilled || e.event==SocialEvent::Water || e.event==SocialEvent::Food) {
                    text+="\n지난번에 "+std::string(SocialItemName(e.item))+" 챙겨 줘서 고마워.";break;
                }
            }
        }
    }
    return text;
}

bool PrototypeWorld::CanTalkToResident(int resident) const
{
    const auto& npc=m_Residents[resident];
    return npc.car<0 && npc.IsAutonomous() && npc.relationship>-25 && npc.rest!=ResidentRest::Sleeping &&
        npc.machineRecovery<=0.f && npc.threatWait<=0.f &&
        (size_t(resident)>=m_ResidentThreats.size() || m_ResidentThreats[resident]<0);
}

int PrototypeWorld::FindResidentForAction() const
{
    if(m_ConversingResident<0) return FindNearbyResident();
    return CanTalkToResident(m_ConversingResident) && PlayerCanReach(m_Residents[m_ConversingResident])?
        m_ConversingResident:-1;
}

void PrototypeWorld::FaceResidentTowardPlayer(ResidentNpc& resident)
{
    if(resident.walking) resident.gaitPhase=0.f;
    resident.running=resident.walking=false;
    resident.stepDistance=0.f;
    const float dx=m_PlayerX-resident.worldX,dy=m_PlayerY-resident.worldY;
    if(std::hypot(dx,dy)>.001f) resident.facing=PlayerMotion::Direction(dx-dy,dx+dy);
}

void PrototypeWorld::ReconsiderResidentWork(int resident)
{
    m_Residents[resident].rethinkAt=m_WorldSeconds;
    if(m_HomeVisitor.resident==resident) FinishHomeVisit();
}

void PrototypeWorld::ClearGuestAccess()
{
    m_GuestHome=-1;
    m_GuestEntered=m_GuestBed=m_TrespassReported=false;
}

bool PrototypeWorld::RequestHomeEntry(int address,int owner)
{
    LearnAddress(owner);
    auto& resident=m_Residents[owner];
    const bool atHome=HomeAddress(resident.interior)==address;
    if(!CanHost(resident) || (!atHome && !PlayerCanReach(resident))) {
        SetDialogue("[방문] 지금은 거주자가 응답할 수 없습니다.");return false;
    }
    if(resident.relationship<0 || !TrustedForPrivacy(resident)) {
        SetDialogue("[방문] 거주자가 문 앞에서 이야기하자고 합니다.");return false;
    }
    ClearGuestAccess();
    m_GuestHome=address;
    SetDialogue("[방문] 거주자가 이번 방문을 허락했습니다.");
    return true;
}

void PrototypeWorld::RequestGuestStorage(int owner)
{
    if(!RequireBackpack()) return;
    auto& resident=m_Residents[owner];
    if(m_GuestHome!=resident.home || !CanHost(resident) || !PlayerCanReach(resident) ||
       resident.relationship<50 || !TrustedForPrivacy(resident) || resident.pantry<2) {
        SetDialogue("[보관함] 거주자가 개인 물품 사용을 허락하지 않았습니다.");return;
    }
    if(ResourceLoad()>=120) {
        SetDialogue("[보관함] 배낭이 가득 찼습니다.");return;
    }
    --resident.pantry;
    ++m_Resources[ItemArt::Crop];
    SetDialogue("[보관함] 거주자가 여분 작물 1개의 사용을 허락해 꺼냈습니다.");
}

void PrototypeWorld::CheckHomeTrespass()
{
    const int address=HomeAddress(m_Interior);
    if(address==m_GuestHome || IsPlayersHome(address) || m_TrespassReported) return;
    const int owner=HomeResident(address);
    if(owner<0) return;
    auto& resident=m_Residents[owner];
    if(!CanHost(resident) || !PlayerCanReach(resident)) return;
    if(resident.warnedIntruder) {
        auto& s=resident.social;
        s.caution=SocialBound(s.caution+15,0);
        s.trust=SocialBound(s.trust-16);
        s.grievance=SocialBound(s.grievance+18,0);
        s.mood=SocialBound(s.mood-8);
        RememberPlayer(owner,SocialEvent::Trespass,-1,-12);
        ObserveSocialAction(owner,-3);
    }
    resident.warnedIntruder=true;
    m_TrespassReported=true;
    SetDialogue("[무단 출입] 거주자가 집 밖으로 나가 달라고 합니다.");
}

void PrototypeWorld::CycleHomePolicy()
{
    switch(m_HomePolicy) {
    case HomePolicy::ByPermission:
        m_HomePolicy=HomePolicy::Open;
        if(m_HomeVisitor.stage==HomeVisit::Waiting) {
            m_HomeVisitor.stage=HomeVisit::Invited;
            m_HomeVisitor.until=m_WorldSeconds+40.f;
        }
        SetDialogue("[내 거처] 방문 허용");break;
    case HomePolicy::Open:
        m_HomePolicy=HomePolicy::Restricted;
        FinishHomeVisit();
        SetDialogue("[내 거처] 방문 제한");break;
    case HomePolicy::Restricted:
        m_HomePolicy=HomePolicy::ByPermission;
        SetDialogue("[내 거처] 허락 후 입장");break;
    }
}

void PrototypeWorld::FindHomeVisitor()
{
    if(m_HomeVisitor.resident>=0 || m_ConversingResident>=0 || m_WorldSeconds<m_NextHomeVisit ||
       m_HomePolicy==HomePolicy::Restricted || IsIncapacitated() || m_Sleeping || !CanUseBackpack() ||
       std::none_of(std::begin(kBarterItems),std::end(kBarterItems),[&](int item){return m_Resources[item]>0;})) return;
    const int address=PlayerHome();
    if(address<0) return;
    const auto access=WorkAccess(address);
    if(!IsPlayersHome(HomeAddress(m_Interior)) &&
       std::hypot(m_PlayerX-access[0],m_PlayerY-access[1])>2.6f) return;
    m_NextHomeVisit=m_WorldSeconds+20.f;
    const auto home=GetWorkSite(address);
    std::vector<std::pair<float,int>> candidates;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& resident=m_Residents[i];
        if(resident.home<0 || resident.jobSite>=0 || resident.fatigue>=resident.restThreshold ||
           resident.hydration<=35.f || resident.hunger>=ResidentNpc::MealHunger ||
           resident.interior.model>=0 || resident.usesBuildingSurface ||
           GetWorkSite(resident.home).district!=home.district) continue;
        const float distance=std::hypot(resident.worldX-access[0],resident.worldY-access[1]);
        if(distance<=18.f) candidates.emplace_back(distance,i);
    }
    std::sort(candidates.begin(),candidates.end());
    for(const auto& candidate:candidates) {
        const int wanted=ChooseBarterItem(candidate.second,-1,true);
        if(wanted<0) continue;
        auto& resident=m_Residents[candidate.second];
        auto route=VillagePath(ResidentRouteStart(resident),access,10,nullptr,true);
        if(route.empty() || route.size()>24) continue;
        // The normal work path no longer starts where this resident will finish the visit.
        resident.workRoute.clear();
        resident.workDestination=-1;
        std::reverse(route.begin(),route.end());
        m_HomeVisitor={candidate.second,address,HomeVisit::Approaching,m_WorldSeconds+100.f,std::move(route),wanted};
        return;
    }
}

void PrototypeWorld::FinishHomeVisit()
{
    if(m_HomeVisitor.resident<0) return;
    const auto& resident=m_Residents[m_HomeVisitor.resident];
    if(resident.IsAutonomous() && (HomeAddress(resident.interior)==m_HomeVisitor.home ||
       (resident.usesBuildingSurface && m_HomeVisitor.stage>=HomeVisit::Invited))) {
        m_HomeVisitor.stage=HomeVisit::Leaving;
        return;
    }
    m_HomeVisitor={};
    m_NextHomeVisit=m_WorldSeconds+90.f;
}

bool PrototypeWorld::UpdateHomeVisitor(ResidentNpc& visitor)
{
    auto& visit=m_HomeVisitor;
    if(visit.stage!=HomeVisit::Leaving &&
       (m_WorldSeconds>=visit.until || visitor.hydration<=35.f || visitor.fatigue>=visitor.restThreshold ||
        BarterRefusal(visit.resident,visit.wantedItem)))
        FinishHomeVisit();
    if(visit.resident<0) return false;

    const auto target=HomeEntrance(visit.home);
    if(visit.stage==HomeVisit::Leaving) {
        if(visitor.interior.model<0 && !visitor.usesBuildingSurface) {
            FinishHomeVisit();
            return false;
        }
        WalkResidentThroughDoor(visitor,target,false);
        return true;
    }
    if(visit.stage==HomeVisit::Approaching) {
        while(!visit.route.empty()) {
            const auto& waypoint=visit.route.back();
            visitor.goalX=float(waypoint[0]);
            visitor.goalY=float(waypoint[1]);
            if(std::hypot(visitor.worldX-visitor.goalX,visitor.worldY-visitor.goalY)>.003f) return true;
            visit.route.pop_back();
        }
        visit.stage=m_HomePolicy==HomePolicy::Open?HomeVisit::Invited:HomeVisit::Waiting;
        visit.until=m_WorldSeconds+40.f;
        if(!m_BagOpen && m_ConversingResident<0 &&
           (IsPlayersHome(HomeAddress(m_Interior)) || PlayerCanReach(visitor)))
            SetDialogue(std::string("[방문] ")+ResidentGivenName(visit.resident)+" 님이 거래를 제안했습니다. 필요한 물건 "+SocialItemName(visit.wantedItem)+"\n"+
                (visit.stage==HomeVisit::Waiting?"E 초대 · Enter 교환":"가까이에서 Enter 교환"));
    }
    if(visit.stage==HomeVisit::Invited) {
        if(HomeAddress(visitor.interior)==visit.home) {
            visit.stage=HomeVisit::Inside;
            visit.until=m_WorldSeconds+45.f;
        } else {
            WalkResidentThroughDoor(visitor,target,true);
            return true;
        }
    }
    visitor.goalX=visitor.worldX;
    visitor.goalY=visitor.worldY;
    return true;
}

bool PrototypeWorld::HandleHomeVisitor(bool trade,bool chooseBarterItem)
{
    auto& visit=m_HomeVisitor;
    if(visit.resident<0 || visit.stage==HomeVisit::Approaching || visit.stage==HomeVisit::Leaving) return false;
    auto& visitor=m_Residents[visit.resident];
    if(!CanHost(visitor)) return false;
    if(!trade && visit.stage==HomeVisit::Waiting &&
       (PlayerCanReach(visitor) || IsPlayersHome(HomeAddress(FindInteriorEntrance())))) {
        visit.stage=HomeVisit::Invited;
        visit.until=m_WorldSeconds+40.f;
        SetDialogue("[방문] 이웃을 집 안으로 초대했습니다. 가까이에서 Enter로 교환합니다.");
        return true;
    }
    if(!trade || !PlayerCanReach(visitor)) return false;
    if(BarterWithResident(visit.resident,chooseBarterItem,visit.wantedItem)) FinishHomeVisit();
    return true;
}

void PrototypeWorld::ContextAction()
{
    if(Riding()) {StopTransit();return;}
    if(TransitOpen()) {DismissDialogue();return;}
    if(IsIncapacitated() || BackpackBusy()) return;
    if(m_Sleeping) {ToggleSleep();return;}
    if(m_ResidentPanel) {
        if(!ExchangeOpen()) ResidentAction(0);
        return;
    }
    DismissDialogue();
    // Recheck range at activation. A hovered pickup never falls through to a different object.
    if(m_Renderer && m_Renderer->FocusedLoot(this,HomeAddress(m_Interior),m_PlayerFloor).kind!=Renderer::PickKind::Empty) {
        CollectFocusedLoot();return;
    }
    const int vehicle=NearbyCar();
    if(vehicle>=0) {BoardCar(vehicle);return;}
    if(BackpackWithinReach() || FindNearbyRemains().index>=0) { QuickCollect();return; }
    if(CollectDrop()) return;
    if(m_Interior.model<0) for(int i=0;i<int(m_Guards.size());++i)
        if(CanSalvage(i)) {SalvageGuard(i);return;}
    const int supply=NearbySupply();
    if(supply>=0) {CollectSupply(supply);return;}
    if(NearWaterPoint()) {
        if((m_PumpState==PumpState::Repaired && m_WaterServings<8) ||
           (m_PumpState==PumpState::Diagnosed && m_Resources[ItemArt::Wood]>=2) ||
           (m_PumpState==PumpState::Operational && m_WaterServings<8 && m_PumpReserve &&
            (!m_WaterServings || m_Thirst>=99.f))) ServiceWaterPump();
        else Interact();
        return;
    }
    const auto door=FindInteriorEntrance();
    const auto* model=BuildingDoors::Get(door.model);
    if(model && !model->leaves.empty()) {Interact();return;}
    const int rest=NearbyRestFurniture();
    if(rest>=0) {ToggleSleep(rest);return;}
    const int cabinet=NearbyContainer();
    if(cabinet>=0) {OpenContainer(cabinet);return;}
    if(NearStorage()) {OpenStorage();return;}
    const int resident=FindNearbyResident();
    if(resident>=0) {OpenResidentMenu(resident);return;}
    if(ReachableOutlet()>=0 && TryFillWaterFromOutlet()) return;
    if(StarterItemsVisible() && (IsNearEquipmentCache() || FindNearbyItem()>=0)) {QuickCollect();return;}
    if(CurrentWorkSite()>=0) {UseSite();return;}
    Interact();
}

void PrototypeWorld::Interact(bool conversationOnly,bool includeNearbyLoot)
{
    if(IsIncapacitated()) return;
    if(!conversationOnly && NearWaterPoint()) {QuickCollect();return;}
    const auto target=FindInteriorEntrance();
    const int address=HomeAddress(target);
    if(conversationOnly && IsPlayersHome(address)) {CycleHomePolicy();return;}
    if(!conversationOnly && HandleHomeVisitor(false)) return;
    const auto* door=BuildingDoors::Get(target.model);
    if(!conversationOnly && door && !door->leaves.empty()) {
        UseDoor(target);
        return;
    }
    const int npc=FindResidentForAction();
    if(npc<0) {
        if(conversationOnly || m_ConversingResident>=0) SetDialogue("[대화] 같은 공간의 주민에게 가까이 가세요.");
        else QuickCollect(includeNearbyLoot);
        return;
    }
    TalkToResident(npc);
}

void PrototypeWorld::UseDoor(const InteriorTarget& target)
{
    const int address=HomeAddress(target);
    bool granted=false;
    const int owner=HomeResident(address);
    if(!IsInteriorDoorOpen(target.facility,target.index) && m_Interior.model<0 &&
       !IsPlayersHome(address) && owner>=0 && m_GuestHome!=address) {
        if(!RequestHomeEntry(address,owner)) return;
        granted=true;
        if(IsInteriorDoorOpen(target.facility,target.index)) return;
    }
    const unsigned key=DoorKey(target.facility,target.index);
    const bool opening=!IsInteriorDoorOpen(target.facility,target.index);
    const float progress=DoorProgress(target.facility,target.index);
    if(DoorSweepBlocked(target,progress,opening?1.f:0.f)) {
        const auto feet=InteriorLocalPosition(target,m_PlayerX,m_PlayerY,m_PlayerElevation);
        SetDialogue(BuildingDoors::Sweeps(target.model,feet,progress,opening?1.f:0.f)?
            "[문] 문이 이쪽으로 움직입니다. 한 걸음 뒤로 물러나 E를 누르세요.":
            "[문] 주민이 문을 지나고 있습니다. 잠시 후 다시 시도하세요.");
        return;
    }
    m_InteriorDoors[key]={target,progress,opening};
    m_Sounds.emit(GameSound::Cue::Door);
    if(!granted) DismissDialogue();
}

void PrototypeWorld::TalkToResident(int npc)
{
    if(m_Residents[npc].machineRecovery>0.f) {
        SetDialogue("["+std::string(ResidentGivenName(npc))+"] 부상 회복 중 · Alt+클릭으로 응급 처치");
        return;
    }
    if(!CanTalkToResident(npc)) {
        SetDialogue(m_Residents[npc].relationship<=-25?"[대화] 주민이 대화를 거절했습니다.":
            "[대화] 주민이 지금은 대화할 수 없습니다.");
        return;
    }
    auto& resident=m_Residents[npc];
    const bool rapid=resident.social.lastTalk>=0.f && m_WorldSeconds-resident.social.lastTalk<2.f;
    RecordConversation(npc);
    const bool declined=resident.social.history[0].event==SocialEvent::Interrupted;
    if(!declined) FaceResidentTowardPlayer(resident);
    if(rapid || declined) {
        SetDialogue("["+std::string(ResidentGivenName(npc))+"] "+
            (declined?"지금은 혼자 있고 싶어. 잠깐만 시간을 줘.":"방금 하던 얘기에 더할 말은 없어.")+
            "\n"+SocialSummary(npc,false),declined?-1:npc);
        return;
    }
    m_Sounds.emit(GameSound::Cue::Talk);
    PrintGeneratedNpcDialogue(npc);
}

void PrototypeWorld::HelpResident(bool parts)
{
    if(!RequireBackpack()) return;
    const int index=FindResidentForAction();
    if(index<0) {SetDialogue("[인계] 물건을 건넬 주민에게 가까이 가세요.");return;}
    int given=0;
    std::string names;
    for(int item:{ItemArt::Wood,ItemArt::Crop,ItemArt::Scrap,ItemArt::MachinePart}) {
        if(parts!=(item==ItemArt::Scrap || item==ItemArt::MachinePart) || m_Resources[item]<=0) continue;
        if(!TransferToResident(index,item)) continue;
        if(given++) names+=" · ";
        names+=SocialItemName(item);
        if(!parts) break;
    }
    if(!given) {
        SetDialogue("[인계] 물품이 없거나 지금은 받지 않습니다. I로 필요한 물품을 확인하세요.");
        return;
    }
    SetDialogue("[인계] "+names+" 전달\n"+SocialSummary(index,false));
}

void PrototypeWorld::ExchangeCrop(bool request)
{
    if(!RequireBackpack()) return;
    const int i=FindResidentForAction();
    if(i<0) {SetDialogue("[작물 인계] 주민 가까이에서 사용하세요."); return;}
    auto& npc=m_Residents[i];
    if(request) {
        if(npc.debtOverdue || npc.social.cropDebt>=3) {SetDialogue("[작물 요청] 빌린 작물부터 돌려주세요. Ctrl+Y 반환");return;}
        if(!CanTalkToResident(i) || npc.relationship<0 || !TrustedForPrivacy(npc) || npc.belongings[5]<2 || ResourceLoad()>=120) {
            SetDialogue("[작물 요청] 주민에게 여분이 있고 관계와 배낭 공간이 충분해야 합니다."); return;
        }
        --npc.belongings[5]; ++m_Resources[5];
        if(!npc.social.cropDebt) npc.cropDue=m_WorldSeconds+2.f*DayLighting::SecondsPerDay;
        ++npc.social.cropDebt;
    } else {
        if(!m_Resources[5]) {SetDialogue("[작물 인계] 배낭에 작물이 없습니다."); return;}
        if(!TransferToResident(i,ItemArt::Crop)) {SetDialogue("[작물 인계] 지금은 더 받을 수 없습니다.");return;}
    }
    ShowVillage();
}

void PrototypeWorld::OpenResidentMenu(int resident,bool exchange)
{
    if(resident<0 || resident>=int(m_Residents.size()) || !PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[주민] 같은 층에서 가까이 다가가세요.");return;
    }
    const auto& n=m_Residents[resident];
    if(!CanTalkToResident(resident)) {TalkToResident(resident);return;}
    if(exchange && !RequireBackpack()) return;
    if(exchange && n.debtOverdue) {SetDialogue("[거래 거절] 연체된 작물부터 돌려주세요. Ctrl+Y 반환");return;}
    if(exchange && n.theftWitnessed && n.missingItem>=0) {
        SetDialogue("[거래 거절] 가져간 물건을 먼저 돌려주세요. 집 수납장 앞에서 Alt+V");return;
    }
    if(exchange && n.relationship<0) {
        SetDialogue("[거래 거절] 아직 당신을 믿기 어려워요. 먼저 지난 일을 해결해 주세요.");return;
    }
    if(exchange && !CanHost(n)) {
        SetDialogue("[거래 거절] 지금은 거래하기 어렵습니다. 주민의 상태와 관계를 확인하세요.");return;
    }
    const int wanted=CurrentRequest(resident);
    SetDialogue(std::string(ResidentGivenName(resident))+"   ·   "+ResidentTaskNote(resident)+
        (wanted<0?std::string{}:"   ·   필요  "+std::string(SocialItemName(wanted)))+
        (n.social.trust<0?"   ·   경계함":n.social.trust>=6?"   ·   신뢰함":""),resident);
    // The panel draws its own controls instead of the generic page footer.
    m_ResidentPanel=exchange?2:1;
    m_TeachOffer=false;
    m_TradeBalance.fill(0);
    m_DialogueRemaining=exchange?90.f:12.f;
    ++m_BagRevision;
}

void PrototypeWorld::ResidentAction(int choice)
{
    const int i=m_ConversingResident;
    if(!ResidentMenuOpen() || i<0 || !PlayerCanReach(m_Residents[i])) {DismissDialogue();return;}
    switch(choice) {
    case 0: TalkToResident(i);break;
    case 1: OpenResidentMenu(i,true);break;
    case 2: ShowVillage();break;
    case 3: OfferFirstAid(i);break;
    case 4: {
        if(!RequireBackpack()) return;
        const int request=CurrentRequest(i);
        if(request<0) {SetDialogue("[지원] 지금은 요청한 물품이 없습니다.");break;}
        if(!m_Resources[request]) {SetDialogue("[지원] "+std::string(SocialItemName(request))+" 1개가 필요합니다.");break;}
        if(TransferToResident(i,request))
            SetDialogue("[지원] "+std::string(SocialItemName(request))+" 1개를 전달했습니다.\n"+SocialSummary(i,false));
        else SetDialogue("[지원] 지금은 해당 물품을 받기 어렵습니다.");
        break;
    }
    default: DismissDialogue();
    }
}

// Goods in a house are accessible only to its occupant trading there.
int* PrototypeWorld::TradeStorage(ResidentNpc& n,int item)
{
    if(n.home<0 || HomeAddress(n.interior)!=n.home || n.floor!=0 || item==ItemArt::Ration) return nullptr;
    if(item==ItemArt::Water) return &n.homeWater;
    if(item==ItemArt::Crop) return &n.pantry;
    return &n.homeSupplies[item];
}

int PrototypeWorld::TradeAvailable(int resident,int item) const
{
    const auto& n=m_Residents[resident];
    const bool home=n.home>=0 && HomeAddress(n.interior)==n.home && n.floor==0;
    if(item==ItemArt::Water) return (std::max)(0,n.drinkingWater-(std::max)(1,n.waterToCarry))+
        (home?(std::max)(0,n.homeWater-1):0);
    if(item==ItemArt::Ration) return (std::max)(0,n.meals-1);
    int keep=0;
    if(item==ItemArt::Crop || item==ItemArt::MedicalSupplies) keep=1;
    if(item==ItemArt::Wood && n.crateOrderPending) keep=kCrateWood;
    if((item==ItemArt::MachinePart || item==ItemArt::Scrap) && HasResidentPowerOrder(resident))
        keep=kWorkshopMaterialCost;
    const int stored=home?(item==ItemArt::Crop?n.pantry:n.homeSupplies[item]):0;
    return (std::max)(0,n.belongings[item]-keep)+(std::max)(0,stored-keep);
}

int PrototypeWorld::TradePrice(int resident,int item) const
{
    const auto& n=m_Residents[resident];
    int consumers=0,suppliers=0;
    for(const auto& p:m_Residents) {
        if(!p.IsAutonomous() || p.village!=n.village) continue;
        ++consumers;
        if(item==ItemArt::Water) suppliers+=p.drinkingWater>1 || p.homeWater>1;
        else if(item==ItemArt::Crop || item==ItemArt::Ration)
            suppliers+=p.meals>1 || p.belongings[ItemArt::Crop]>1 || p.pantry>1;
        else suppliers+=p.belongings[item]>1 || p.homeSupplies[item]>1;
    }
    const int base=item==ItemArt::MedicalSupplies || item==ItemArt::MachinePart?4:
        item==ItemArt::Ration || item==ItemArt::Crop?3:item==ItemArt::Water?2:1;
    return base+int(suppliers*3<consumers);
}

PrototypeWorld::TradeRow PrototypeWorld::TradeLine(int row,bool take) const
{
    static_assert(sizeof(exchangeGoods)/sizeof(exchangeGoods[0])==TradeRows,"trade rows");
    if(!ExchangeOpen() || row<0 || row>=TradeRows || m_ConversingResident<0) return {-1,0,0,0};
    const int item=exchangeGoods[row],i=m_ConversingResident;
    const auto& n=m_Residents[i];
    const int need=item==ItemArt::Ration?ResidentNeed(i,ItemArt::Crop):
        item==ItemArt::MedicalSupplies && n.woundAge>0.f?9:ResidentNeed(i,item);
    return {item,take?TradeAvailable(i,item):m_Resources[item],
            (std::max)(0,take?-m_TradeBalance[row]:m_TradeBalance[row]),need};
}

void PrototypeWorld::ChangeOffer(int row,bool take,int delta)
{
    if(!ExchangeOpen() || row<0 || row>=TradeRows || !delta) return;
    const auto line=TradeLine(row,take);
    const int count=line.selected+(delta<0?-1:1);
    if(count<0 || count>line.stock || count>120) return;
    m_TradeBalance[row]=take?-count:count;
    ++m_BagRevision;
}

bool PrototypeWorld::CanOfferTeaching() const
{
    if(!ExchangeOpen() || m_ConversingResident<0) return false;
    const auto& n=m_Residents[m_ConversingResident];
    return m_PlayerDiscovery>n.personalKnowledge && n.social.trust>=0 && !n.debtOverdue;
}

void PrototypeWorld::ToggleTeachingOffer()
{
    if(!ExchangeOpen() || (!m_TeachOffer && !CanOfferTeaching())) return;
    m_TeachOffer=!m_TeachOffer;
    ++m_BagRevision;
}

std::wstring PrototypeWorld::ReviewOffer(bool& accepted) const
{
    accepted=false;
    const int i=m_ConversingResident;
    if(!ExchangeOpen() || i<0 || !CanTalkToResident(i) || !PlayerCanReach(m_Residents[i]))
        return L"같은 층에서 주민에게 가까이 다가가세요.";
    const auto& n=m_Residents[i];
    if(!CanHost(n) || n.relationship<0 || n.debtOverdue || (n.theftWitnessed && n.missingItem>=0))
        return L"지금은 거래할 수 없는 상태입니다.";
    if(!CanUseBackpack()) return L"배낭을 가까이 가져오세요.";
    if(m_TeachOffer && !CanOfferTeaching()) return L"현재 전수할 새 기술이 없습니다.";
    int give=m_TeachOffer?(n.role==2?7:5):0,take=0,load=ResourceLoad(),bestNeed=0,wanted=-1;
    for(int row=0;row<TradeRows;++row) {
        const int balance=m_TradeBalance[row];
        const auto line=TradeLine(row,balance<0);
        if(balance>=0 && line.stock && line.need>bestNeed) {wanted=line.item;bestNeed=line.need;}
        if(!balance) continue;
        if(line.stock<line.selected) return L"재고가 바뀌었습니다. 수량을 다시 선택하세요.";
        int item=line.item;
        const int held=item==ItemArt::Water?n.drinkingWater:item==ItemArt::Ration?n.meals:n.belongings[item];
        if(balance>0 && held>kResidentStorageLimit-balance) return L"주민이 더 받을 공간이 없습니다.";
        load-=balance;
        const int value=TradePrice(i,item);
        if(balance>0) give+=balance*value+(std::min)(line.need,4);
        else take-=balance*value;
    }
    if(load>120) return L"교환 후 배낭이 가득 찹니다. 받을 물품을 줄이세요.";
    const std::wstring hint=wanted<0?L"":std::wstring(L"   ·   필요한 물품  ")+ItemArt::Name(wanted);
    if(!give || !take) return L"양쪽에서 물품과 수량을 고르세요."+hint;
    const int margin=n.social.trust>=10 && n.relationship>20?take/10:0;
    const int shortfall=take-give-margin;
    if(shortfall>0) {
        int best=-1,units=121,score=-1000;
        for(int row=0;row<TradeRows;++row) {
            if(m_TradeBalance[row]<0) continue;
            const auto line=TradeLine(row,false);
            const int item=line.item;
            const int held=item==ItemArt::Water?n.drinkingWater:item==ItemArt::Ration?n.meals:n.belongings[item];
            const int price=TradePrice(i,item);
            const int bonus=line.selected?0:(std::min)(4,line.need);
            const int extra=(std::max)(1,(shortfall-bonus+price-1)/price);
            if(line.stock-line.selected<extra || kResidentStorageLimit-held-line.selected<extra) continue;
            const int preference=(int(WorldContent::UrbanHash(m_WorldSeed^uint32_t(i))%TradeRows)==row?2:0);
            const int rating=line.need*4+preference-extra;
            if(rating>score) {best=item;units=extra;score=rating;}
        }
        if(best>=0) return std::wstring(L"역제안  ·  ")+ItemArt::Name(best)+L" "+std::to_wstring(units)+L"개를 더 주면 교환할게요.";
        return L"받을 양을 줄여 주세요."+hint;
    }
    accepted=true;
    return L"교환에 동의합니다.   ·   교환 후 배낭 "+std::to_wstring(load)+L" / 120";
}

std::wstring PrototypeWorld::TradeAdvice() const
{
    bool ok=false;
    return ReviewOffer(ok);
}

bool PrototypeWorld::ConfirmOffer()
{
    bool ok=false;
    if(ExchangeOpen() && m_ConversingResident>=0) UpdateSocial(m_ConversingResident);
    ReviewOffer(ok);
    if(!ok) {++m_BagRevision;return false;}
    const int i=m_ConversingResident;
    auto& n=m_Residents[i];
    n.activity=15;n.activityStart=m_WorldSeconds;
    int offered=-1;
    bool fulfilled=false;
    std::wstring given,received;
    if(m_TeachOffer) {
        n.personalKnowledge=m_PlayerDiscovery;
        m_PublicKnowledge=(std::max)(m_PublicKnowledge,m_PlayerDiscovery);
        const bool worker=m_CityWorkshops[n.village].worker==i;
        if(worker) ReconsiderResidentWork(i);
        RecordTeaching(i,worker);
        RecordMonitorEvent(n.village,"knowledge_shared","물물교환으로 동력 기술을 전수했습니다.");
        given=L"동력 기술 전수";
    }
    for(int row=0;row<TradeRows;++row) {
        const int amount=m_TradeBalance[row],item=exchangeGoods[row];
        if(!amount) continue;
        auto& held=item==ItemArt::Water?n.drinkingWater:item==ItemArt::Ration?n.meals:n.belongings[item];
        int carried=amount;
        if(amount<0) {
            if(auto* storage=TradeStorage(n,item)) {
                const int reserve=item==ItemArt::Water || item==ItemArt::Crop || item==ItemArt::MedicalSupplies?1:
                    item==ItemArt::Wood && n.crateOrderPending?kCrateWood:
                    (item==ItemArt::Scrap || item==ItemArt::MachinePart) && HasResidentPowerOrder(i)?kWorkshopMaterialCost:0;
                const int fromHome=(std::min)(-amount,(std::max)(0,*storage-reserve));
                *storage-=fromHome;
                carried+=fromHome;
            }
        }
        held+=carried;
        m_Age.Move(item,m_Resources[item],amount);
        m_Resources[item]-=amount;
        auto& summary=amount>0?given:received;
        if(!summary.empty()) summary+=L", ";
        summary+=std::wstring(ItemArt::Name(item))+L" ×"+std::to_wstring(std::abs(amount));
        if(amount>0) {
            if(!fulfilled) offered=item;
            if(n.social.requestedItem==item && n.social.promisedUntil>=0.f) fulfilled=true;
        }
    }
    RecordTrade(i,offered);
    if(fulfilled) {
        n.social.requestedItem=-1;n.social.promisedUntil=-1.f;
        RememberPlayer(i,SocialEvent::Fulfilled,offered,0);
    }
    if(m_HomeVisitor.resident==i) FinishHomeVisit();
    SetDialogue(L"교환 완료\n건넨 물품   "+given+L"\n받은 물품   "+received);
    return true;
}

void PrototypeWorld::UseSite(bool chooseBarterItem)
{
    if(!RequireBackpack()) return;
    if(IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    const auto pending=m_PendingBarter;
    if(!chooseBarterItem && pending.resident>=0) {
        if(m_DialogueRemaining<=0.f) {ShowBarterOffer(pending.resident,pending.item);return;}
        if(CompleteBarter(pending.resident,pending.item) && m_HomeVisitor.resident==pending.resident)
            FinishHomeVisit();
        return;
    }
    if(m_ConversingResident>=0) {
        const int resident=FindResidentForAction();
        if(resident<0) {SetDialogue("[물물교환] 대화 상대에게 가까이 가세요.");return;}
        if(m_HomeVisitor.resident==resident && HandleHomeVisitor(true,chooseBarterItem)) return;
        if(BarterWithResident(resident,chooseBarterItem) && m_HomeVisitor.resident==resident) FinishHomeVisit();
        return;
    }
    if(HandleHomeVisitor(true,chooseBarterItem)) return;
    if(!chooseBarterItem && NearWaterPoint()) {ServiceWaterPump();return;}
    if(!chooseBarterItem && (TendPlayerCrop() || UsePowerStation() || UsePlayerWorkshop())) return;
    if(chooseBarterItem || (!NearWaterPoint() &&
       InteractionSiteType()!=WorldContent::TypeId(WorldContent::FacilityType::IntegratedWaterFacility))) {
        const int resident=FindNearbyResident();
        if(resident>=0) {BarterWithResident(resident,chooseBarterItem);return;}
    }
    if(chooseBarterItem) SetDialogue("[물물교환] 거래할 주민에게 가까이 가세요.");
    else ServiceWaterPump();
}

bool PrototypeWorld::IsBarterItem(int item)
{
    return std::find(std::begin(kBarterItems),std::end(kBarterItems),item)!=std::end(kBarterItems);
}

const char* PrototypeWorld::BarterRefusal(int resident,int item) const
{
    const auto& npc=m_Residents[resident];
    if(npc.debtOverdue) return "기한이 지난 작물을 먼저 돌려주세요.";
    if(npc.theftWitnessed && npc.missingItem>=0) return "가져간 물건을 먼저 돌려주세요.";
    if(!CanHost(npc) || npc.relationship<0 ||
       (size_t(resident)<m_ResidentThreats.size() && m_ResidentThreats[resident]>=0))
        return "주민이 지금은 교환할 수 없습니다.";
    if(!CanUseBackpack()) return "거래하려면 배낭이 가까이 있어야 합니다.";
    if(!IsBarterItem(item) || m_Resources[item]<=0)
        return "교환할 품목이 배낭에 없습니다. 작물·목재·기계부품·고철·식수를 가져오세요.";
    if(npc.meals<2) return "주민에게 교환할 여분 보존식이 없습니다.";
    if(item==ItemArt::Water) {
        if(ResidentNeed(resident,item)<3) return "주민은 지금 거래할 만큼 식수가 부족하지 않습니다.";
    } else if(npc.belongings[item]>=kResidentStorageLimit) return "주민의 소지품에 더 받을 공간이 없습니다.";
    if(item==ItemArt::Wood && ((!npc.crateOrderPending && npc.personalCrates>0) ||
       npc.homeSupplies[item]>=kCrateWood-npc.belongings[item]))
        return "주민은 보관 상자에 필요한 목재를 이미 갖췄습니다.";
    if((item==ItemArt::MachinePart || item==ItemArt::Scrap) && (!HasResidentPowerOrder(resident) ||
       npc.homeSupplies[item]>=kWorkshopMaterialCost-npc.belongings[item]))
        return "주민에게 이 자재가 필요한 공방 작업이 없습니다.";
    // One unit leaves the bag before one unit enters it.
    if(ResourceLoad()>120) return "배낭에 교환품을 받을 공간이 없습니다.";
    return nullptr;
}

int PrototypeWorld::ChooseBarterItem(int resident,int after,bool preferWorkSupplies) const
{
    int first=0;
    const int count=int(sizeof(kBarterItems)/sizeof(kBarterItems[0]));
    for(int i=0;i<count;++i) if(kBarterItems[i]==after) first=i+1;
    int selected=-1,highest=-1;
    for(int i=0;i<count;++i) {
        const int item=kBarterItems[(first+i)%count];
        if(BarterRefusal(resident,item)) continue;
        if(!preferWorkSupplies) return item;
        const int demand=ResidentNeed(resident,item);
        if(demand>highest) {selected=item;highest=demand;}
    }
    return selected;
}

bool PrototypeWorld::BarterWithResident(int resident,bool chooseItem,int visitorRequest)
{
    if(!chooseItem && visitorRequest<0) {
        OpenResidentMenu(resident,true);
        return false;
    }
    int item=visitorRequest;
    if(chooseItem) {
        const int previous=chooseItem && m_PendingBarter.resident==resident?m_PendingBarter.item:visitorRequest;
        item=ChooseBarterItem(resident,previous);
    }
    if(item<0) {
        const auto held=std::find_if(std::begin(kBarterItems),std::end(kBarterItems),
            [&](int candidate){return m_Resources[candidate]>0;});
        item=held==std::end(kBarterItems)?ItemArt::Crop:*held;
    }
    if(!chooseItem && item==ItemArt::Crop) return CompleteBarter(resident,item);
    ShowBarterOffer(resident,item);
    return false;
}

void PrototypeWorld::ShowBarterOffer(int resident,int item)
{
    if(!PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[물물교환] 거래를 제안한 주민에게 가까이 가세요.");return;
    }
    if(const char* reason=BarterRefusal(resident,item)) {
        SetDialogue("[물물교환] "+std::string(reason));return;
    }
    const auto& npc=m_Residents[resident];
    const std::string reason=npc.social.requestedItem==item?"약속한 물품":
        item==ItemArt::Water?"마실 물 부족":
        (item==ItemArt::MachinePart || item==ItemArt::Scrap)?"공방 주문에 부족한 자재":
        item==ItemArt::Wood && npc.crateOrderPending?"보관 상자에 부족한 목재":"여분 식량과 교환";
    SetDialogue("[물물교환 제안] "+std::string(SocialItemName(item))+" 1개 ↔ 보존 식량 1개\n"+
        reason+" · 교환 후 주민 보존식 "+std::to_string(npc.meals-1)+"개\nEnter 수락 · Shift+Enter 품목 선택",
        m_ConversingResident==resident?resident:-1);
    m_PendingBarter={resident,item};
}

bool PrototypeWorld::CompleteBarter(int resident,int item)
{
    if(!RequireBackpack()) return false;
    if(!PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[물물교환] 거래를 제안한 주민에게 가까이 가세요.");return false;
    }
    if(const char* reason=BarterRefusal(resident,item)) {
        SetDialogue("[물물교환] "+std::string(reason));return false;
    }
    auto& npc=m_Residents[resident];
    UpdateSocial(resident);
    const bool promised=npc.social.requestedItem==item && npc.social.promisedUntil>=0.f;
    if(promised) {
        npc.social.requestedItem=-1;
        npc.social.promisedUntil=-1.f;
    }
    m_Age.Move(item,m_Resources[item],1);
    --m_Resources[item];
    ++m_Resources[ItemArt::Ration];
    --npc.meals;
    if(item==ItemArt::Water) ++npc.drinkingWater;
    else ++npc.belongings[item];
    RecordTrade(resident,item);
    if(promised) RememberPlayer(resident,SocialEvent::Fulfilled,item,0);
    SetDialogue("[물물교환] "+std::string(SocialItemName(item))+" 1개를 건네고 보존 식량 1개를 받았습니다."+
        (promised?"\n요청하던 물품이 전달되어 약속을 마쳤습니다.":""),
        m_ConversingResident==resident?resident:-1);
    m_FeedbackItem=ItemArt::Ration;
    return true;
}

void PrototypeWorld::ToggleSleep(int furnitureIndex)
{
    if(IsIncapacitated()) return;
    if(m_Sleeping) {m_Sleeping=false; m_WakeAt=0; SetDialogue("[수면] 잠에서 깼습니다.");return;}
    if(m_BagOpen || BackpackBusy()) return;
    if(m_Bleeding) {SetDialogue("[수면] 먼저 배낭의 의료 소모품으로 지혈하세요.");return;}
    if(m_Interior.model<0) {SetDialogue("[수면] 실내에 들어가서 잠을 청하세요.");return;}
    const int site=HomeAddress(m_Interior),owner=HomeResident(site);
    if(owner>=0 && !IsPlayersHome(site) && !(m_GuestBed && m_GuestHome==site)) {
        const auto& resident=m_Residents[owner];
        if(m_GuestHome!=site || resident.relationship<18 || !TrustedForPrivacy(resident) || !CanHost(resident) || !PlayerCanReach(resident)) {
            SetDialogue("[수면] 거주자가 침대 사용을 허락하지 않았습니다.");return;
        }
        m_GuestBed=true;
        SetDialogue("[수면] 숙박을 허락받았습니다. 침대나 소파 옆에서 Shift+R로 쉬세요.");return;
    }
    if(owner>=0 && !IsPlayersHome(site) && (m_Residents[owner].rest==ResidentRest::Sleeping ||
       m_Residents[owner].rest==ResidentRest::Sitting)) {
        SetDialogue("[수면] 집주인이 이미 쉬고 있습니다.");return;
    }
    const int index=furnitureIndex>=0?furnitureIndex:NearbyRestFurniture();
    const auto& decor=RoomDecorations();
    if(index<0 || index>=int(decor.size()) || !SupplyMesh::isRest(decor[index].asset) ||
       !CanReachFurniture(index,1.5f)) {
        SetDialogue("[수면] 침대나 소파 옆으로 이동하세요.");return;
    }
    m_RestIndex=index;
    m_Sleeping=true;
    m_FlashlightOn=false;
    m_GestureEnd=0.f;
    m_PlayerVelocity={};
    m_SleepOnSofa=SupplyMesh::kind(decor[index].asset)==SupplyMesh::Sofa;
    m_SleepStart=m_WorldSeconds;m_SleepStartFatigue=m_Fatigue;
    PlanSleep(0);
}

void PrototypeWorld::PlanSleep(int option)
{
    if(!m_Sleeping) return;
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    // Rest until recovered in daytime. At night the default is next morning.
    float hours=0.f;
    if(option==1) hours=1.f;
    else if(option==2) hours=4.f;
    else if(option==3) hours=hour<7.f?7.f-hour:31.f-hour;
    else if(option==0) {
        const auto today=DayLighting::CalendarAt(m_WorldSeconds);
        if(hour<today.sunrise) hours=today.sunrise-hour;
        else if(hour>=today.sunset) hours=24.f-hour+DayLighting::CalendarAt(m_WorldSeconds+DayLighting::SecondsPerDay).sunrise;
    }
    m_WakeAt=hours>0.f?m_WorldSeconds+hours*DayLighting::SecondsPerHour:0.f;
    DismissDialogue();
}

// Advance through normal simulation ticks: NPC needs, doors and work orders
// must observe the same elapsed time as the player, even while sleeping.
bool PrototypeWorld::AdvanceFrame(float seconds)
{
    if(!m_Sleeping) {Update(seconds);return false;}
    float budget=(std::min)(.1f,(std::max)(0.f,seconds))*48.f;
    while(m_Sleeping && budget>0.f && !m_WorldEnded) {
        float step=(std::min)(budget,.25f);
        if(m_WakeAt>m_WorldSeconds) step=(std::min)(step,m_WakeAt-m_WorldSeconds);
        Update(step);
        budget-=step;
    }
    return !m_Sleeping && !m_WorldEnded && !IsIncapacitated() && !m_Bleeding &&
        !m_MoveLeft && !m_MoveRight && !m_MoveUp && !m_MoveDown;
}

void PrototypeWorld::EatCrop(int food)
{
    if(!RequireBackpack()) return;
    if(IsIncapacitated()) return;
    if((food!=ItemArt::Crop && food!=ItemArt::Fish) || !m_Resources[food]) {SetDialogue("[식사] 배낭에 먹을 식량이 없습니다.");return;}
    if(m_Satiety>=99.f && m_Stamina>=100.f && m_Health>=100.f) {SetDialogue("[식사] 지금은 충분히 회복했습니다.");return;}
    m_Age.Move(food,m_Resources[food],1);
    --m_Resources[food];
    m_Satiety=fminf(100.f,m_Satiety+24.f);
    m_Stamina=fminf(100.f,m_Stamina+15.f);
    m_Health=fminf(100.f,m_Health+5.f);
    SetDialogue(food==ItemArt::Fish?"[식사] 수산물을 먹었습니다.":"[식사] 작물을 먹었습니다.");
    m_FeedbackItem=food;
    m_Sounds.emit(GameSound::Cue::Use);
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
	SetDialogue("[근본 연구] 복구 동력의 원리를 익혔습니다. 공방에서 Enter로 직접 제작하거나, 주민과 대면해 U로 가르치세요.");
}

void PrototypeWorld::ShareKnowledge()
{
	const int index=FindResidentForAction();
	if(index<0) {SetDialogue("[지식 공개] 주민에게 가까이 가서 U를 누르세요.");return;}
	ResidentNpc& npc=m_Residents[index];
    if(!CanTalkToResident(index) || npc.social.trust< -5) {
        SetDialogue("[전수] 지금은 이 주민이 전수를 받지 않습니다.");return;
    }
    if(m_PlayerDiscovery==0) {SetDialogue("[전수] 아직 주민에게 전할 동력 연구가 없습니다.");return;}
    auto& shop=m_CityWorkshops[npc.village];
    // A resident taught before this city had a workshop can also take the job.
    const bool takingOver=shop.worker>=0 && shop.worker!=index &&
        (!m_Residents[shop.worker].IsAutonomous() || !m_Residents[shop.worker].personalKnowledge) &&
        shop.site>=0 && npc.home>=0 && !VillagePath(GetWorkSite(npc.home).access,GetWorkSite(shop.site).access,100).empty();
    if(takingOver) {
        shop.worker=index;
        ReconsiderResidentWork(index);
    }
    if(m_PlayerDiscovery<=npc.personalKnowledge) {
        SetDialogue(takingOver?"[전수] 이 주민이 이미 배운 기술로 현지 공방의 작업을 맡습니다.":
            "[전수] 이 주민에게 전수할 새로운 연구가 없습니다.",m_ConversingResident==index?index:-1);
        return;
    }
    npc.personalKnowledge=m_PlayerDiscovery;
    if(shop.worker==index && !takingOver) ReconsiderResidentWork(index);
    m_PublicKnowledge=m_PlayerDiscovery;
    RecordTeaching(index,shop.worker==index);
	RecordMonitorEvent(npc.village,"knowledge_shared","플레이어가 새로운 원리를 공개했습니다.");
	SetDialogue(shop.worker==index?"[전수] 이 주민이 현지 공방의 동력 작업을 맡습니다. Shift+Y로 고철과 기계부품을 건네세요.":
        "[전수] 이 주민이 동력 원리를 배웠습니다. F1에서 현지 공방을, 주민과 떨어진 곳에서 I로 담당자의 위치를 확인하세요.",
        m_ConversingResident==index?index:-1);
}

void PrototypeWorld::ShowVillage()
{
	const int i=FindResidentForAction();
    if(i<0) {
        const int city=PlayerCity();
        if(city<0 || m_CityWorkshops[city].worker<0 || !m_Residents[m_CityWorkshops[city].worker].IsAutonomous()) {
            SetDialogue("[생활] 가까운 주민 앞에서 I로 살펴보세요. · Alt+J 주민 수첩");return;
        }
        const auto& worker=m_Residents[m_CityWorkshops[city].worker];
        SetDialogue(std::string("[공방 주민] ")+ResidentGivenName(m_CityWorkshops[city].worker)+" · "+DirectionTo(worker.worldX,worker.worldY)+" · 약 "+
            std::to_string(int(std::hypot(worker.worldX-m_PlayerX,worker.worldY-m_PlayerY)*WorldContent::TilesToMetres(1.f)))+
            "m\n주민 근처에서 I로 상태 확인");
        return;
    }
    const auto& npc=m_Residents[i];
    const bool known=npc.social.trust>=3 || npc.social.closeness>=3 || npc.social.respect>0;
    std::string text=ResidentGivenName(i);
    if(known || (npc.personalKnowledge>0 && npc.personalKnowledge<=m_PlayerDiscovery))
        text+="\n동력 지식 "+std::to_string(npc.personalKnowledge);
    if(known && npc.workDestination>=0)
        text+="\n행선지 · "+(npc.workDestination>=int(m_Buildings.size()+m_Facilities.size())?
            std::string("공동 급수대"):WorkSiteAddress(npc.workDestination));
    SetDialogue(text+"\n"+SocialSummary(i,true));
}

void PrototypeWorld::SetDialogue(const std::string& utf8Text,int speaker)
{
    const int length=MultiByteToWideChar(CP_UTF8,0,utf8Text.data(),int(utf8Text.size()),nullptr,0);
    std::wstring text(length,L'\0');
    if(length) MultiByteToWideChar(CP_UTF8,0,utf8Text.data(),int(utf8Text.size()),&text[0],length);
    SetDialogue(text,speaker);
}

void PrototypeWorld::NotifyPickup(int item)
{
    SetDialogue(std::wstring(ItemArt::Name(item))+L"  +1    ·    보유 "+std::to_wstring(m_Resources[item])+L"개");
    m_FeedbackItem=item;
    m_PickupNotice=true;
    m_DialogueRemaining=1.5f;
}

void PrototypeWorld::SetDialogue(const std::wstring& text,int speaker)
{
    m_Investigating=false;
    m_PlaceItem=m_MoveDecor=m_PlaceRoom=-1;
    m_Boarding=-1;m_MapOpen=false;m_VitalsOpen=false;
    m_ResidentPanel=0;
    m_PendingBarter={};
    m_HomeLayoutOpen=false;
    m_ConversingResident=speaker;
    m_OpenBox={-1,-1};m_StorageOpen=false;m_BagOpen=false;m_FeedbackItem=-1;m_PickupNotice=false;
    m_InspectionPanel=false;
    m_DialogueText=text;
    m_CraftingOpen=false;
    if(text.empty()) {DismissDialogue();return;}
    if(text!=L"생활권 지도" && text!=L"생존 기록" && text.find(L"[조사 수첩]")!=0) {
        const auto summary=text.substr(0,(std::min)(text.find(L'\n'),size_t(90)));
        const int minute=int((DayLighting::WorldStartHour+m_WorldSeconds/DayLighting::SecondsPerHour)*60.f);
        if(!summary.empty() && (m_Notices.empty() || m_Notices.back().text!=summary || minute-m_Notices.back().minute>5)) {
            if(m_Notices.size()>=42) m_Notices.erase(m_Notices.begin());
            m_Notices.push_back({minute,summary});
        }
    }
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
	m_DialoguePage=m_DialoguePages.size();
	m_DialogueRemaining = 1.f;
	NextDialoguePage();
}

const std::wstring& PrototypeWorld::GetDialogueText() const
{

	static const std::wstring empty;
	return m_DialogueRemaining > 0.f ? m_DialogueText : empty;
}
bool PrototypeWorld::CanClickResident(int index) const
{
    if(index<0 || index>=int(m_Residents.size())) return false;
    const auto& npc=m_Residents[index];
    return WorldContent::TilesToMetres(std::hypot(npc.worldX-m_PlayerX,npc.worldY-m_PlayerY))<=2.5f &&
        PlayerCanReach(npc);
}

bool PrototypeWorld::CanClickWater() const
{
    if(!NearWaterPoint()) return false;
    if(m_Interior.model>=0) return true;
    const float dx=m_WaterPoint[0]-m_PlayerX,dy=m_WaterPoint[1]-m_PlayerY;
    if(WorldContent::TilesToMetres(std::hypot(dx,dy))>1.5f) return false;
    for(int i=1;i<=16;++i)
        if(!CanWalk(m_PlayerX+dx*(i/16.f),m_PlayerY+dy*(i/16.f))) return false;
    return true;
}

void PrototypeWorld::OfferFirstAid(int resident)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || !RequireBackpack()) return;
    if(resident==-1) resident=m_ConversingResident>=0?m_ConversingResident:FindNearbyResident();
    if(!CanClickResident(resident)) {
        SetDialogue("[응급 처치] 같은 층에서 환자 가까이 다가가세요.");
        return;
    }
    auto& person=m_Residents[resident];
    if(!person.IsAutonomous() || person.rest==ResidentRest::Sleeping || person.health>=100.f) {
        SetDialogue("[응급 처치] 지금은 치료할 수 없습니다.");
        return;
    }
    const bool urgent=person.health<60.f || person.machineRecovery>0.f;
    if(!urgent && (person.relationship<=-25 || person.social.trust< -15)) {
        SetDialogue("[응급 처치] 주민이 치료를 거절했습니다.");
        return;
    }
    int use=-1;
    for(int item:{ItemArt::Bandage,ItemArt::ClothWrap,ItemArt::MedicalSupplies})
        if(m_Resources[item]>0) {use=item;break;}
    if(use==-1) {
        SetDialogue("[응급 처치] 붕대나 의료 소모품이 필요합니다. Ctrl+B로 깨끗한 옷감을 찢을 수 있습니다.");
        return;
    }
    const float old=person.health;
    --m_Resources[use];
    person.health=fminf(100.f,old+(use==ItemArt::ClothWrap?4.f:8.f));
    person.machineRecovery=fminf(person.machineRecovery,2.f);
    person.woundAge=0.f;
    auto& s=person.social;
    const bool recent=std::any_of(s.history.begin(),s.history.end(),[&](const Encounter& e){
        return e.event==SocialEvent::Treated && m_WorldSeconds-e.at<DayLighting::SecondsPerHour;
    });
    int gain=0;
    if(!recent && (s.lastReward<0.f || m_WorldSeconds-s.lastReward>=DayLighting::SecondsPerHour)) {
        gain=(urgent?3:1)+int(person.health-old>=7.f);
        s.trust=SocialBound(s.trust+(urgent?2:1));
        s.gratitude=SocialBound(s.gratitude+gain,0);
        s.lastReward=m_WorldSeconds;
        ObserveSocialAction(resident,1);
    }
    RememberPlayer(resident,SocialEvent::Treated,-1,gain);
    Gesture(5);
    SetDialogue("["+std::string(ResidentGivenName(resident))+"] 처치 완료 · 체력 "+
        std::to_string(int(old))+" → "+std::to_string(int(person.health))+"\n"+SocialSummary(resident,false));
    m_FeedbackItem=use;
}

void PrototypeWorld::InteractAt(float screenX,float screenY,bool aid)
{
    if(Riding() || TransitOpen()) return;
    if(!m_Renderer || IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    // A world click is an explicit choice, never an implicit keyboard action.
    // Check current reach again: the player or target may have moved since presentation.
    const auto hit=m_Renderer->PickAt(this,HomeAddress(m_Interior),m_PlayerFloor,screenX,screenY);
    using Kind=Renderer::PickKind;
    if(m_PlaceItem>=0 || m_MoveDecor>=0) {
        const float diff=screenX/WorldContent::kTileHalfWidthPixels;
        const float sum=(screenY+WorldContent::kCameraGroundOffsetPixels-
            WorldContent::ProjectedHeight(m_PlayerElevation))/WorldContent::kTileHalfHeightPixels;
        const bool floor=hit.kind==Kind::Empty || hit.kind==Kind::Ground;
        const bool ok=floor && PlaceAt(m_CameraX+(sum+diff)*.5f,m_CameraY+(sum-diff)*.5f);
        DismissDialogue();
        SetDialogue(ok?"배치했습니다.":"가까운 빈 바닥에만 놓을 수 있습니다.");
        return;
    }
    if(m_HomeLayoutOpen && hit.kind==Kind::Furniture) aid=true;
    if(!m_DialogueText.empty()) DismissDialogue();
    if(aid && hit.kind==Kind::Furniture && CanMoveDecor(hit.index)) {
        SetDialogue("가구를 놓을 바닥을 클릭하세요. · Esc 취소");
        m_MoveDecor=hit.index;m_PlaceRoom=RoomKey();m_DialogueRemaining=15.f;
        return;
    }
    if(aid) {
        if(hit.kind==Kind::Resident && hit.index>=0) OfferFirstAid(hit.index);
        return;
    }
    switch(hit.kind) {
    case Kind::Empty: return;
    case Kind::Supply:
        if(!CanClickSupply(hit.index)) break;
        CollectSupply(hit.index);
        return;
    case Kind::Wreck:
        if(!CanSalvage(hit.index)) break;
        SalvageGuard(hit.index);
        return;
    case Kind::EstateBag:
        if(hit.index>=0 && RecoverRemains(hit.index)) return;
        break;
    case Kind::Memorial:
        if(!CanVisitMemorial(hit.index)) break;
        InspectMemorial(hit.index);return;
    case Kind::Dropped:
        if(CollectDrop(hit.index)) return;
        break;
    case Kind::Transit:
        BoardCar(hit.index);return;
    case Kind::Furniture:
        InteractFurniture(hit.index);
        return;
    case Kind::Resident:
        if(!CanClickResident(hit.index)) break;
        if(hit.index!=m_HomeVisitor.resident || !HandleHomeVisitor(false)) OpenResidentMenu(hit.index);
        return;
    case Kind::Door: {
        const auto target=FindInteriorEntrance(false,hit.index);
        if(target.model<0) break;
        const auto* door=BuildingDoors::Get(target.model);
        if(door && !door->leaves.empty()) UseDoor(target);
        return;
    }
    case Kind::BenchOutput:
        CollectBenchOutput(hit.index);
        return;
    case Kind::Outlet:
        if(hit.index<0 || ReachableOutlet(hit.index)<0) break;
        if(RequireBackpack()) TryFillWaterFromOutlet(hit.index);
        return;
    case Kind::Water:
        if(!CanClickWater()) break;
        m_WaterInspected=true;
        Pickup();
        return;
    case Kind::Ground:
        if(hit.index>=0 && hit.index<int(m_Loot.size())) CollectGroundLoot(hit.index);
        return;
    case Kind::Cache:
        if(!StarterItemsVisible() || !IsNearEquipmentCache()) break;
        if(!m_Weapons.hasGun) Pickup();
        else SetDialogue("[장비함] 이미 장비를 받았습니다.");
        return;
    case Kind::Backpack:
        if(TryPickUpBackpack()) return;
        break;
    }
    SetDialogue("[상호작용] 선택한 대상에 가까이 다가가세요.");
}

void PrototypeWorld::CollectFocusedLoot()
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_BagOpen || m_CraftingOpen) return;
    using Kind=Renderer::PickKind;
    const auto hit=m_Renderer?m_Renderer->FocusedLoot(this,HomeAddress(m_Interior),m_PlayerFloor):Renderer::Pick{};
    switch(hit.kind) {
    case Kind::Ground:
        if(hit.index>=0 && hit.index<int(m_Loot.size())) CollectGroundLoot(hit.index);
        return;
    case Kind::Supply:
        if(CanClickSupply(hit.index)) {CollectSupply(hit.index);return;}
        break;
    case Kind::Dropped:
        if(CollectDrop(hit.index)) return;
        break;
    case Kind::Wreck:
        if(CanSalvage(hit.index)) {SalvageGuard(hit.index);return;}
        break;
    case Kind::BenchOutput: CollectBenchOutput(hit.index);return;
    case Kind::Cache:
        if(StarterItemsVisible() && IsNearEquipmentCache() && !m_Weapons.hasGun) {Pickup();return;}
        break;
    default: QuickCollect();return;
    }
    SetDialogue("[수집] 해당 물품에 가까이 다가가세요.");
}

void PrototypeWorld::QuickCollect(bool includeNearbyLoot)
{
    if(IsIncapacitated() || BackpackBusy() || TryPickUpBackpack() || RecoverRemains()) return;
    if(includeNearbyLoot && CollectDrop()) return;
    if(m_Interior.model<0) for(int i=0;i<int(m_Guards.size());++i)
        if(CanSalvage(i)) {SalvageGuard(i);return;}
    if(NearWaterPoint()) {
        m_WaterInspected=true;
        Pickup();
        return;
    }
    if(!RoomSupplies().empty()) {
        const int nearest=NearbySupply();
        if(nearest>=0) CollectSupply(nearest);
        else SetDialogue(SupplyStatus());
        return;
    }
    if(includeNearbyLoot && StarterItemsVisible()) {
        const int i=FindNearbyItem();
        if(i>=0 && (m_Weapons.hasGun || std::hypot(m_Loot[i].worldX-m_PlayerX,m_Loot[i].worldY-m_PlayerY) <=
             std::hypot(m_CachePosition.x-m_PlayerX,m_CachePosition.y-m_PlayerY))) {CollectGroundLoot(i);return;}
    }
    if(!RequireBackpack() || TryFillWaterFromOutlet()) return;
    if(StarterItemsVisible() && ((IsNearEquipmentCache() && !m_Weapons.hasGun) ||
        (includeNearbyLoot && FindNearbyItem()>=0))) {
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

bool PrototypeWorld::BackpackBusy() const
{
    return m_BackpackState!=BackpackState::Worn && m_BackpackState!=BackpackState::Grounded;
}

bool PrototypeWorld::BackpackOnGround() const
{
    return m_BackpackState==BackpackState::Grounded || m_BackpackState==BackpackState::Approaching ||
        (BackpackBusy() && m_BackpackAction>=BackpackMotion::GroundContact);
}

bool PrototypeWorld::BackpackSurfaceMatches(const MovementLocation& location,const MovementLocation& surface) const
{
    const auto& a=location.interior;
    const auto& b=surface.interior;
    return location.floor==surface.floor && std::abs(location.elevation-surface.elevation)<=.09f &&
        ((a.model<0 && b.model<0) || (a.model==b.model && a.facility==b.facility && a.index==b.index));
}

bool PrototypeWorld::TraceBackpackPath(float x,float y,MovementLocation& result) const
{
    const MovementLocation start={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    const auto nearby=m_Interior.model<0?FindInteriorEntrance(true):m_Interior;
    const int steps=(std::max)(1,int(std::ceil(std::hypot(x-start.x,y-start.y)/.035f)));
    result=start;
    for(int step=1;step<=steps;++step) {
        const float t=float(step)/steps;
        if(!TryMoveCharacter(result,start.x+(x-start.x)*t,start.y+(y-start.y)*t,nearby) ||
            !BackpackSurfaceMatches(result,start)) return false;
    }
    return true;
}

bool PrototypeWorld::FindBackpackPlacement()
{
    return FindGroundPlacement(m_BackpackGround,m_BackpackFacing,false);
}

bool PrototypeWorld::GroundClear(float x,float y,MovementLocation& ground,bool individual) const
{
    MovementLocation edge{};
    if(!TraceBackpackPath(x,y,ground)) return false;
    const float margin=WorldContent::MetresToTiles(.19f);
    if(!TraceBackpackPath(x+margin,y,edge) || !TraceBackpackPath(x-margin,y,edge) ||
        !TraceBackpackPath(x,y+margin,edge) || !TraceBackpackPath(x,y-margin,edge)) return false;
    bool occupied=false;
    for(const auto& drop:m_Dropped) {
        if(BackpackSurfaceMatches(drop.location,ground) &&
           std::hypot(drop.location.x-x,drop.location.y-y)<WorldContent::MetresToTiles(.46f)) {
            occupied=true;break;
        }
    }
    if(occupied) return false;
    if(individual) {
        if(BackpackOnGround() && BackpackSurfaceMatches(m_BackpackGround,ground) &&
            std::hypot(m_BackpackGround.x-x,m_BackpackGround.y-y)<WorldContent::MetresToTiles(.5f)) return false;
        for(const auto& decor:RoomDecorations())
            if(std::abs(WorldContent::TilesToMetres(decor.x-x))<decor.w+.2f &&
               std::abs(WorldContent::TilesToMetres(decor.y-y))<decor.d+.2f) {occupied=true;break;}
        if(occupied) return false;
        for(const auto& item:RoomSupplies())
            if(std::hypot(item.x-x,item.y-y)<WorldContent::MetresToTiles(item.fixture<0?.45f:.95f)) {occupied=true;break;}
        if(occupied) return false;
    }
    return true;
}

bool PrototypeWorld::FindGroundPlacement(MovementLocation& destination,int& orientation,bool individual) const
{
    for(int turn:{0,1,-1,2,-2,3,-3,4}) {
        const int facing=(m_PlayerFacing+8+turn)%8;
        float dx,dy;
        BackpackMotion::PlacementOffset(facing,dx,dy);
        const float x=m_PlayerX+WorldContent::MetresToTiles(dx),y=m_PlayerY+WorldContent::MetresToTiles(dy);
        MovementLocation ground{};
        if(!GroundClear(x,y,ground,individual)) continue;
        destination=ground;
        orientation=facing;
        return true;
    }
    return false;
}

PrototypeWorld::NearbyRemains PrototypeWorld::FindNearbyRemains(int requested) const
{
    NearbyRemains result;
    if(IsIncapacitated()) return result;
    float nearest=(std::numeric_limits<float>::max)();
    const MovementLocation player={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    const auto distanceTo=[&](const MovementLocation& location) {
        const float distance=std::hypot(location.x-m_PlayerX,location.y-m_PlayerY);
        MovementLocation reached{};
        if(distance>WorldContent::MetresToTiles(BackpackMotion::ReachMetres) ||
           !BackpackSurfaceMatches(player,location) || !TraceBackpackPath(location.x,location.y,reached))
            return (std::numeric_limits<float>::max)();
        return distance;
    };
    for(int i=0;i<int(m_Remains.size());++i) {
        if(requested>=0 && i!=requested) continue;
        const auto& remains=m_Remains[i];
        const bool gear=remains.weapons.hasGun || remains.weapons.hasKnife ||
            remains.weapons.reserve>0 || remains.gatheringTool || remains.drill;
        const bool goods=std::any_of(remains.items.begin(),remains.items.end(),[](int count){return count>0;});
        const float body=gear && requested<0?distanceTo(remains.body):(std::numeric_limits<float>::max)();
        const float bag=goods?distanceTo(remains.bag):(std::numeric_limits<float>::max)();
        const float distance=(std::min)(body,bag);
        if(distance>=nearest) continue;
        nearest=distance;
        result={i,body<(std::numeric_limits<float>::max)(),bag<(std::numeric_limits<float>::max)()};
    }
    return result;
}

bool PrototypeWorld::CanVisitMemorial(int index) const
{
    if(index<0 || index>=int(m_Remains.size())) return false;
    const auto& p=m_Remains[index].body;
    MovementLocation reached{};
    return std::hypot(p.x-m_PlayerX,p.y-m_PlayerY)<=WorldContent::MetresToTiles(BackpackMotion::ReachMetres) &&
        BackpackSurfaceMatches({m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior},p) &&
        TraceBackpackPath(p.x,p.y,reached);
}

void PrototypeWorld::InspectMemorial(int index)
{
    if(!CanVisitMemorial(index)) return;
    const auto& body=m_Remains[index];
    if(body.resident<0) {SetDialogue("[흔적] 이전 생존자가 남긴 자리입니다. F 유품 회수");return;}
    const auto& n=m_Residents[body.resident];
    static const char* causes[]={"기록 없음","경비 로봇에 의한 부상","탈수","굶주림","상처 감염"};
    std::string text=std::string("[추모] ")+ResidentGivenName(body.resident)+" · "+causes[n.deathCause];
    if(n.diedAt>=0) text+=" · "+std::to_string(1+int(DayLighting::WorldDay(n.diedAt)))+"일차 "+
        std::to_string(int(DayLighting::WorldHour(n.diedAt)))+"시";
    if(n.home>=0 && body.lockers.count(n.home)) text+="\n유품 보관함 · "+WorkSiteAddress(n.home)+" · Shift+V 조사";
    SetDialogue(text+(n.interred?"\n안장됨":"\nCtrl+H 가까운 주민 안장 · F 유품 회수"));
}

void PrototypeWorld::ShowMemorial(bool bury)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    static const char* causes[]={"기록 없음","경비 로봇에 의한 부상","탈수","굶주림","상처 감염"};
    std::string log="[추모 기록] 가까운 곳에서 Ctrl+H로 안장 · F 유품 회수";
    const MovementLocation here={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    float nearest=WorldContent::MetresToTiles(BackpackMotion::ReachMetres);
    int selected=-1;
    for(auto it=m_Remains.rbegin();it!=m_Remains.rend();++it) {
        if(it->resident<0) continue;
        auto& n=m_Residents[it->resident];
        const auto& p=it->body;
        log+="\n"+std::string(ResidentGivenName(it->resident))+" · "+causes[n.deathCause]+
            (n.diedAt<0.f?"":" · "+std::to_string(1+int(DayLighting::WorldDay(n.diedAt)))+"일차 "+
                std::to_string(int(DayLighting::WorldHour(n.diedAt)))+"시")+
            " · "+DirectionTo(p.x,p.y)+" · "+std::to_string(int(WorldContent::TilesToMetres(
                std::hypot(p.x-m_PlayerX,p.y-m_PlayerY))))+"m"+(n.interred?" · 안장됨":"");
        if(!bury || n.interred || !BackpackSurfaceMatches(here,p)) continue;
        const float gap=std::hypot(p.x-m_PlayerX,p.y-m_PlayerY);
        MovementLocation reached{};
        if(gap<=nearest && TraceBackpackPath(p.x,p.y,reached)) {nearest=gap;selected=it->resident;}
    }
    if(!bury) {SetDialogue(log.find('\n')==std::string::npos?"[추모 기록] 기록된 주민 사망이 없습니다.":log);return;}
    if(selected<0) {SetDialogue("[안장] 같은 층에서 수습할 주민 곁으로 다가가세요.");return;}
    auto& person=m_Residents[selected];
    person.interred=true;
    const auto text=std::string(ResidentGivenName(selected))+"의 안장을 마쳤습니다. 유품은 그 자리에 남습니다.";
    RecordMonitorEvent(person.village,"resident_buried",text);
    SetDialogue(text);
}

bool PrototypeWorld::RecoverRemains(int requested)
{
    const auto nearby=FindNearbyRemains(requested);
    if(nearby.index<0) return false;
    auto& remains=m_Remains[nearby.index];
    int recovered=0;
    if(nearby.bag && CanUseBackpack()) {
        int available=(std::max)(0,120-ResourceLoad());
        for(size_t item=0;item<remains.items.size() && available>0;++item) {
            const int count=(std::min)(available,remains.items[item]);
            if(item==ItemArt::Flashlight && count) ReceiveLamps(remains.lamps,count);
            if(count && ShelfDays(int(item))) {
                m_Age.Sync(int(item),m_Resources[item]);
                remains.age.Move(int(item),remains.items[item],count,&m_Age);
            } else if(count) m_Age[item]=fmaxf(m_Age[item],remains.age[item]);
            m_Resources[item]+=count;
            remains.items[item]-=count;
            available-=count;
            recovered+=count;
        }
    }
    if(nearby.body) {
        const auto takeTool=[&](bool& owned,bool& available) {
            if(owned || !available) return;
            owned=true;
            available=false;
            ++recovered;
        };
        takeTool(m_Weapons.hasKnife,remains.weapons.hasKnife);
        if(!m_HasGatheringTool && remains.gatheringTool) m_ToolUses=remains.toolUses;
        if(!m_HasDrill && remains.drill) m_DrillUses=remains.drillUses;
        takeTool(m_HasGatheringTool,remains.gatheringTool);
        takeTool(m_HasDrill,remains.drill);
        const bool takeGun=!m_Weapons.hasGun && remains.weapons.hasGun;
        if(takeGun) {
            m_Weapons.hasGun=true;
            m_Weapons.ammo=remains.weapons.ammo;
            remains.weapons.hasGun=false;
            remains.weapons.ammo=0;
            ++recovered;
        }
        if(m_Weapons.hasGun && remains.weapons.reserve>0) {
            const int count=(std::min)((std::numeric_limits<int>::max)()-m_Weapons.reserve,remains.weapons.reserve);
            m_Weapons.reserve+=count;
            remains.weapons.reserve-=count;
            recovered+=count>0?1:0;
        }
    }
    SetDialogue(std::string("[유품 회수] ")+ResidentGivenName(remains.resident)+
        (recovered>0?"의 물건을 챙겼습니다. 남은 물건은 원래 위치에 있습니다.":"의 물건을 회수하려면 배낭 공간이나 빈 장비 슬롯이 필요합니다."));
    return true;
}

bool PrototypeWorld::BackpackWithinReach() const
{
    const MovementLocation player={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    return m_BackpackState==BackpackState::Grounded && BackpackSurfaceMatches(player,m_BackpackGround) &&
        std::hypot(m_BackpackGround.x-m_PlayerX,m_BackpackGround.y-m_PlayerY)<=
            WorldContent::MetresToTiles(BackpackMotion::ReachMetres);
}

bool PrototypeWorld::CanUseBackpack() const
{
    if(Riding()) return BackpackEquipped();
    if(BackpackEquipped()) return true;
    MovementLocation result{};
    return BackpackWithinReach() && TraceBackpackPath(m_BackpackGround.x,m_BackpackGround.y,result);
}

bool PrototypeWorld::RequireBackpack()
{
    if(CanUseBackpack()) return true;
    if(!BackpackBusy()) {
        const float dx=m_BackpackGround.x-m_PlayerX,dy=m_BackpackGround.y-m_PlayerY;
        const int address=HomeAddress(m_BackpackGround.interior);
        const auto destination=address<0?std::string("야외"):WorkSiteAddress(address)+" · "+
            std::to_string(m_BackpackGround.floor+1)+"층";
        SetDialogue("[배낭] 가까이에서 F로 회수하세요.\n"+destination+"\n"+
            DirectionTo(m_BackpackGround.x,m_BackpackGround.y,.1f)+" · 약 "+
            std::to_string(int(std::lround(WorldContent::TilesToMetres(std::hypot(dx,dy)))))+"m");
    }
    return false;
}

bool PrototypeWorld::TryPickUpBackpack()
{
    if(!BackpackWithinReach()) return false;
    float dx,dy;
    BackpackMotion::PlacementOffset(m_BackpackFacing,dx,dy);
    MovementLocation spot{},bag{};
    if(!TraceBackpackPath(m_BackpackGround.x,m_BackpackGround.y,bag) ||
        !TraceBackpackPath(m_BackpackGround.x-WorldContent::MetresToTiles(dx),
            m_BackpackGround.y-WorldContent::MetresToTiles(dy),spot)) {
        SetDialogue("[배낭] 가방 옆의 빈 공간으로 이동하세요.");
        return true;
    }
    DismissDialogue();
    m_BackpackApproachSpeed=0.f;
    m_BackpackState=BackpackState::Approaching;
    return true;
}

void PrototypeWorld::ToggleBackpack()
{
    if(Riding()) return;
    if(IsIncapacitated() || !m_BagOpen || BackpackBusy()) return;
    if(BackpackEquipped()) {
        if(!FindBackpackPlacement()) {
            SetDialogue("[배낭] 내려놓을 수 있는 평평한 공간으로 이동하세요.");
            return;
        }
        DismissDialogue();
        FaceBackpackForAction();
        m_BackpackState=BackpackState::PuttingDown;
        m_BackpackAction=0.f;
    } else if(!TryPickUpBackpack()) {
        SetDialogue("[배낭] 내려놓은 배낭 옆에서 F를 누르세요.");
    }
}

void PrototypeWorld::FaceBackpackForAction()
{
    m_BackpackStartTurn=PlayerMotion::ShortestTurn(PlayerMotion::FacingAngle(m_BackpackFacing),m_PlayerYaw);
    m_PlayerFacing=m_BackpackFacing;
    m_BackpackStartSpeed=m_PlayerPoseSpeed;
    m_BackpackStartIdlePhase=m_PlayerIdlePhase;
    m_BackpackSettle=PlayerMotion::TransitionSeconds;
}

float PrototypeWorld::UpdateBackpack(float dt)
{
    if(m_BackpackState==BackpackState::Approaching) {
        float dx,dy;
        BackpackMotion::PlacementOffset(m_BackpackFacing,dx,dy);
        dx=m_BackpackGround.x-WorldContent::MetresToTiles(dx)-m_PlayerX;
        dy=m_BackpackGround.y-WorldContent::MetresToTiles(dy)-m_PlayerY;
        const float remaining=std::hypot(dx,dy);
        const float approachSpeed=(std::min)(PlayerMotion::WalkSpeed,std::sqrt(3.f*remaining));
        const auto step=PlayerMotion::ApproachVelocity({m_BackpackApproachSpeed,0.f},{approachSpeed,0.f},dt,
            approachSpeed<m_BackpackApproachSpeed?PlayerMotion::BrakingResponse:PlayerMotion::AccelerationResponse);
        m_BackpackApproachSpeed=step.velocity.x;
        const float stride=(std::min)(remaining,step.displacement.x);
        if(remaining>.0001f && stride>0.f) {
            const auto nearby=m_Interior.model<0?FindInteriorEntrance(true):m_Interior;
            const int steps=int(std::ceil(stride/.035f));
            for(int step=0;step<steps;++step) {
                const float portion=stride/(remaining*steps);
                if(TryMovePlayer(m_PlayerX+dx*portion,m_PlayerY+dy*portion,nearby)) continue;
                m_BackpackState=BackpackState::Grounded;
                SetDialogue("[배낭] 가방 옆의 빈 공간으로 이동하세요.");
                return stride*step/steps;
            }
        }
        if(remaining<=stride+.0001f) {
            FaceBackpackForAction();
            m_BackpackState=BackpackState::PickingUp;
            m_BackpackAction=1.f;
        }
        return stride;
    }
    const float settle=(std::min)(dt,m_BackpackSettle);
    m_BackpackSettle-=settle;
    dt-=settle;
    if(m_BackpackState==BackpackState::PuttingDown) {
        m_BackpackAction=(std::min)(1.f,m_BackpackAction+dt/BackpackMotion::Duration);
        if(m_BackpackAction>=1.f) {
            m_BackpackState=BackpackState::Grounded;
            m_Sounds.emit(GameSound::Cue::Bag);
        }
    } else if(m_BackpackState==BackpackState::PickingUp) {
        m_BackpackAction=(std::max)(0.f,m_BackpackAction-dt/BackpackMotion::Duration);
        if(m_BackpackAction<=0.f) {
            m_BackpackState=BackpackState::Worn;
            m_Sounds.emit(GameSound::Cue::Bag);
        }
    }
    return 0.f;
}

void PrototypeWorld::Pickup()
{
    if(IsIncapacitated()) return;
    if(NearWaterPoint()) {
        if(!m_WaterInspected) { SetDialogue("[식수 탱크] Q로 식수 표지와 저장량을 먼저 확인하세요."); return; }
        if(m_WaterServings==0) { SetDialogue("[식수 탱크] 탱크가 비었습니다. Enter로 보충 설비를 확인하세요."); return; }
        if(m_Thirst>=99.f) { SetDialogue("[식수 탱크] 지금은 물이 충분합니다."); return; }
        --m_WaterServings;
        m_Sounds.emit(GameSound::Cue::Drink);
        m_Thirst=fminf(100.f,m_Thirst+kWaterRecovery);
        SetDialogue("[식수 탱크] 식수를 마셨습니다. 남은 식수 "+std::to_string(m_WaterServings)+
            "회분. H로 현재 위치를 확인하세요.\n"+PumpNote());
        m_FeedbackItem=ItemArt::Water;
        return;
    }
	if(!StarterItemsVisible()) return;
	if (IsNearEquipmentCache() && (!m_Weapons.hasGun || FindNearbyItem()<0))
	{
		if (!m_Weapons.hasKnife)
		{
			m_Weapons.hasKnife = true;
			SetDialogue("[개인 장비함] 전투 칼을 받았습니다. Z로 근접 공격을 사용하세요.");
            m_FeedbackItem=ItemArt::Knife;
            m_Sounds.emit(GameSound::Cue::Pickup);
			return;
		}

		if (!m_Weapons.hasGun)
		{
			m_Weapons.hasGun = true;
			m_Weapons.ammo = PlayerWeapons::MagazineSize;
			m_Weapons.reserve = 18;
			SetDialogue("[개인 장비함] 권총과 탄약을 받았습니다. X로 사격하고 C로 장전하세요.");
            m_FeedbackItem=ItemArt::Pistol;
            m_Sounds.emit(GameSound::Cue::Pickup);
			return;
		}

		SetDialogue("장비함이 비었습니다.");
		return;
	}

	const int itemIndex = FindNearbyItem();

	if (itemIndex < 0)
	{
		SetDialogue("가까이 있는 물품이 없습니다.");
		return;
	}

    CollectGroundLoot(itemIndex);
}

void PrototypeWorld::CollectGroundLoot(int index)
{
    if(!RequireBackpack()) return;
    auto& loot=m_Loot[index];
    auto* actor=m_SceneGraph.FindActor(m_LootActors[index]);
    if(loot.collected || !actor || !actor->IsActive() || !StarterItemsVisible()) return;
    if(!InStarterReach(actor->GetWorldX(),actor->GetWorldY())) {
        SetDialogue("[줍기] 이 물품에 가까이 가세요.");
        return;
    }
    if(ResourceLoad()>=120) {
        SetDialogue("[줍기] 배낭이 가득 찼습니다.");
        return;
    }

    const int item=loot.type;
    ++m_Resources[item];
    loot.collected=true;
    actor->SetEnabled(false);
    m_SceneGraph.Cull(m_CameraX,m_CameraY,kChunkTileSize,ActiveChunkRadius());
    NotifyPickup(item);
    m_Sounds.emit(GameSound::Cue::Pickup);
}

void PrototypeWorld::MeleeAttack()
{
	const int guard=NearestGuard(2.8f);
	const float effort=PhysicalEffort(14.f);
	if (!m_Weapons.hasKnife || m_Stamina < effort || guard<0)
	{
		SetDialogue("[전투] 칼을 준비하고 시야 안의 경비 기계에 접근하세요.");
		return;
	}

	m_Stamina -= effort;
	m_Sounds.emit(GameSound::Cue::Impact);
	Gesture(1);
	InterruptGuard(guard,24.f);
}

void PrototypeWorld::RangedAttack()
{
	if (!m_Weapons.CanFire())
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

	m_Sounds.emit(GameSound::Cue::Impact);
	Gesture(2);
	--m_Weapons.ammo;
	const float accuracy = 0.65f;
	const bool hit = Noise(static_cast<int>(m_PlayerX * 10.f), static_cast<int>(m_PlayerY * 10.f), m_Weapons.ammo + 31) < accuracy;

	if (hit)
	{
		InterruptGuard(guard,22.f);
	}
	else
	{
		SetDialogue("[전투] 사격이 빗나갔습니다.");
	}
}

void PrototypeWorld::Reload()
{
	if (!m_Weapons.StartReload())
	{
		SetDialogue("[장전] 장전할 수 없습니다.");
		return;
	}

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

		if (distance < nearestDistance && InStarterReach(actor->GetWorldX(),actor->GetWorldY()))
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

	return InStarterReach(cache->GetWorldX(),cache->GetWorldY());
}

int PrototypeWorld::NearestGuard(float range) const
{
    if(m_Interior.model>=0) return -1;
    int selected=-1;
    for(int i=0;i<int(m_Guards.size());++i) {
        if(m_Guards[i].disabled) continue;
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

void PrototypeWorld::InterruptGuard(int index,float power)
{
    auto& guard=m_Guards[index];
    if(guard.disabled || power<=0.f) return;
    guard.health=fmaxf(0.f,guard.health-power);
    guard.impactRemaining=.22f;
    if(guard.health<=0.f) {
        guard.disabled=true;guard.collapseRemaining=1.25f;
        guard.target=NoTarget;guard.state=GuardState::Idle;guard.timer=0.f;
        SetDialogue("[경비 기계] 가동이 멈췄습니다. 잔해에서 F로 부품을 회수할 수 있습니다.");
        return;
    }
    guard.target=PlayerTarget;
    guard.state=GuardState::Recovering;
    guard.timer=(std::min)(5.f,power*.1f);
    SetDialogue("[전투] 명중했습니다. 경비 기계가 잠시 멈춥니다.");
}

bool PrototypeWorld::ApplyBandage(bool improvised)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_Wrapped ||
       (!m_Bleeding && m_WoundRestRemaining<=0.f && m_Health>=100.f)) {
        SetDialogue(m_Wrapped?"[붕대] 이미 감아 두었습니다. 휴식이 필요합니다.":"[붕대] 지금은 사용할 수 없습니다.");
        return false;
    }
    Gesture(5);
    m_Bleeding=false;m_Wrapped=true;
    m_WoundRestRemaining=fmaxf(m_WoundRestRemaining,improvised?kWoundRestSeconds:kWoundRestSeconds*.5f);
    m_Health=fminf(100.f,m_Health+(improvised?4.f:8.f));
    SetDialogue(improvised?"[부상] 임시 붕대를 감았습니다. 침대에서 쉬세요.":"[부상] 붕대를 감았습니다. 쉬면서 회복하세요.");
    return true;
}

bool PrototypeWorld::CanSalvage(int index) const
{
    if(index<0 || index>=int(m_Guards.size()) || m_Interior.model>=0 || IsIncapacitated() ||
       m_Sleeping || BackpackBusy() || m_BagOpen || !CanUseBackpack()) return false;
    const auto& g=m_Guards[index];
    if(!g.disabled || g.salvaged || g.collapseRemaining>0.f) return false;
    const auto p=g.Position();
    const float dx=p[0]-m_PlayerX,dy=p[1]-m_PlayerY;
    if(WorldContent::TilesToMetres(std::hypot(dx,dy))>1.5f) return false;
    for(int step=1;step<=12;++step)
        if(!CanWalk(m_PlayerX+dx*step/12.f,m_PlayerY+dy*step/12.f)) return false;
    return true;
}

void PrototypeWorld::SalvageGuard(int index)
{
    if(!CanSalvage(index)) return;
    if(ResourceLoad()>118) {SetDialogue("[잔해] 두 칸을 비워 주세요.");return;}
    auto& g=m_Guards[index];
    ++m_Resources[ItemArt::Scrap];++m_Resources[ItemArt::MachinePart];
    g.salvaged=true;m_FeedbackItem=ItemArt::MachinePart;
    m_Sounds.emit(GameSound::Cue::Pickup);
    SetDialogue("[잔해] 고철 1개와 기계 부품 1개를 회수했습니다.");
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
    const int art=cache?ItemArt::Cache:m_Loot[index].type;
    const bool reachable=InStarterReach(actor->GetWorldX(),actor->GetWorldY());
    const auto kindId=cache?Renderer::PickKind::Cache:Renderer::PickKind::Ground;
    const float z=m_StarterElevation+(cache?0.f:SupplyMesh::pantryHeight(index/2));
    const unsigned id=m_Renderer->RegisterPick(kindId,index,reachable);
    m_Renderer->DrawSupply(art,sx,sy,z,id);
    m_Renderer->TagLoot(id,art,std::hypot(actor->GetWorldX()-m_PlayerX,actor->GetWorldY()-m_PlayerY),
        sx,sy+WorldContent::ProjectedHeight(z+.24f));
}

void PrototypeWorld::BeginCameraBlend()
{
    if(!m_Renderer) return;
    m_BlendStart=m_WorldSeconds;m_FromX=m_CameraX;m_FromY=m_CameraY;
    m_FromZoom=m_Renderer->ViewZoom();
}

float PrototypeWorld::Noise(int x, int y, int salt) const
{
	unsigned int value = static_cast<unsigned int>(x) * 374761393u + static_cast<unsigned int>(y) * 668265263u + static_cast<unsigned int>(salt) * 1442695041u + m_WorldSeed;
	value = (value ^ (value >> 13)) * 1274126177u;
	value ^= value >> 16;
	return static_cast<float>(value & 0x00ffffffu) / 16777215.f;
}

bool PrototypeWorld::CanReachResident(const MovementLocation& origin,const ResidentNpc& npc,float distance) const
{
    const bool inside=origin.interior.model>=0;
    if(inside!=(npc.interior.model>=0) || npc.floor!=origin.floor) return false;
    if(inside && (npc.interior.index!=origin.interior.index || npc.interior.facility!=origin.interior.facility)) return false;

    const auto* layout=inside?BuildingInterior::Get(origin.interior.model):nullptr;
    if(inside && !layout) return false;
    const float doorProgress=inside?DoorProgress(origin.interior.facility,origin.interior.index):0.f;
    const int steps=(std::max)(1,int(std::ceil(WorldContent::TilesToMetres(distance)/.10f)));
    for(int i=0;i<=steps;++i) {
        const float t=float(i)/steps;
        const float x=origin.x+(npc.worldX-origin.x)*t, y=origin.y+(npc.worldY-origin.y)*t;
        if(inside) {
            const float z=origin.elevation+(npc.elevation-origin.elevation)*t;
            if(layout->BlocksConversation(InteriorLocalPosition(origin.interior,x,y,z),doorProgress)) return false;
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
        if(!npc.IsAutonomous() || !actor || !actor->IsActive()) continue;
        const float distance=hypotf(npc.worldX-m_PlayerX,npc.worldY-m_PlayerY);
        if(distance<nearestDistance && PlayerCanReach(npc)) {
            nearestDistance=distance;
            nearest=int(i);
        }
    }
    return nearest;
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
    const bool stepBack=entering && frontage>-.85f && !IsInteriorDoorOpen(target.facility,target.index) &&
        npc.interior.model<0;
    const auto setGoal=[&](float offset) {
        const auto point=ModularBuildings::Rotate({door.position.x,door.position.y+offset,0.f},
            target.facingX,target.facingY);
        npc.goalX=target.x+WorldContent::MetresToTiles(point.x);
        npc.goalY=target.y+WorldContent::MetresToTiles(point.y);
    };
    if(align || stepBack) {
        setGoal((std::min)(-.95f,frontage));
        return;
    }
    if(!IsInteriorDoorOpen(target.facility,target.index)) {
        const float progress=DoorProgress(target.facility,target.index);
        if(DoorSweepBlocked(target,progress,1.f)) {
            npc.goalX=npc.worldX;
            npc.goalY=npc.worldY;
            return;
        }
        m_InteriorDoors[DoorKey(target.facility,target.index)]={target,progress,true};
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
    const int vehicle=NearbyCar();
    if(vehicle>=0) {
        const auto& car=m_Cars[vehicle];
        if(focus) *focus={car.X(),car.Y(),14.f};
        return car.fuel<4.f?L"E 공공차 탑승 · 주유 필요":L"E 공공 자율주행차 탑승";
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
    const auto target=FindInteriorEntrance();
    const auto* door=BuildingDoors::Get(target.model);
    if(door && !door->leaves.empty()) {
        const bool open=IsInteriorDoorOpen(target.facility,target.index);
        const auto progress=DoorProgress(target.facility,target.index);
        const auto feet=InteriorLocalPosition(target,m_PlayerX,m_PlayerY,m_PlayerElevation);
        if(BuildingDoors::Sweeps(target.model,feet,progress,open?0.f:1.f))
            return L"문에서 한 걸음 물러나세요";
        const auto home=HouseDoorPrompt(target,open);
        if(!home.empty()) return home;
        return open?L"E 문 닫기":L"E 문 열기";
    }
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

void PrototypeWorld::InitializeStreetscape()
{
    using namespace SupplyMesh;
    m_Streetscape.assign(m_BlockGround.size(),0);
    auto index=[](int x,int y){return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    auto place=[&](int x,int y,int id) {
        if(abs(x)>=kWorldExtent-3 || abs(y)>=kWorldExtent-3) return false;
        const int p=index(x,y);
        if(!m_BlockGround[p] || m_SidewalkTiles[p] || m_AlleyLinks[p] ||
           m_RoadClasses[p] || m_RailTiles[p] || m_BackgroundCrossings[p] ||
           m_FacilityFootprints[p] || m_BuildingFootprints[p] || m_RiverRoadLandings[p]) return false;
        for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i) {
            const int q=p+i+j*kWorldSide;
            if(m_BuildingAccess[q] || m_FacilityAccess[q] || m_Streetscape[q]) return false;
        }
        m_Streetscape[p]=id-StreetLamp+1;
        return true;
    };
    // Follow the outside of the sidewalk. Keep lights on straight runs,
    // with planting between lights at the edge of undeveloped land.
    for(const auto& r:m_RoadPaintSegments) {
        if(r.bridgeDeck || r.bridgeApproach || r.nearJunction || r.crossingDirection) continue;
        const int x=int(ceilf(r.x)),y=int(ceilf(r.y));
        const int station=r.alongX?x:y;
        if(station%4) continue;
        for(int side:{-1,1}) {
            const int offset=(int(ceilf(r.halfWidth))+1+(side<0))*side;
            const int px=x+(r.alongX?0:offset),py=y+(r.alongX?offset:0);
            const bool light=(station/4+(side>0))%2==0;
            place(px,py,light?StreetLamp:Noise(px,py,905)>.48f?Hedge:Garden);
        }
    }
    for(int i=0;i<int(m_Facilities.size()+m_Buildings.size());++i) {
        const auto site=GetWorkSite(i);
        const int zone=i>=int(m_Facilities.size())?m_Buildings[i-m_Facilities.size()].zone:
            UrbanZoneAt(site.x,site.y,MonitoringCityForDistrict(site.district));
        const int x=site.access[0],y=site.access[1];
        // Zero leaves open space in the forecourt.
        const int palette[][4]={{Garden,Hedge,Bench,Garden},{0,Bench,Recycling,Garden},
            {0,Recycling,0,Hedge},{Bench,Garden,Hedge,Recycling}};
        const int theme=zone>=0 && zone<3?zone:3;
        int placed=0;
        // Try the frontage first, then fill the rest of the forecourt.
        for(int n=0;n<48 && placed<6;++n) {
            const int span=n<12?3:5;
            const int px=x+int(Noise(x,y,771+n*2)*(2*span+1))-span;
            const int py=y+int(Noise(x,y,772+n*2)*(2*span+1))-span;
            const int variant=(placed+int(Noise(x,y,914)*4))%4;
            const int fixture=palette[theme][variant];
            if(!fixture || place(px,py,fixture)) ++placed;
        }
        // Only mark real public stops. Neighbouring addresses can share one.
        WalkTile stop;
        if(ParkingNear(site.access,-1,stop)) {
            const int p=index(stop[0],stop[1]);
            const int d=(TrafficAt(stop)&(East|West))?1:kWorldSide;
            if(!m_Streetscape[p-d] && !m_Streetscape[p+d])
                m_Streetscape[p]=(d==1?BayX:BayY)-StreetLamp+1;
        }
    }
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
        return m_Terrain[cell]==Terrain::Road && !m_RoadClasses[cell] && !m_RailTiles[cell] && !m_SidewalkTiles[cell];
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
    // A group of adjoining access paths is one paved forecourt. Recessing
    // each arm independently leaves a raised square between every four arms.
    // Keep the surface links for walking, but flatten the entire shared pad.
    for(int cell:paths) {
        if(!m_AlleyLinks[cell]) m_AlleyDepthCm[cell]=0;
        const int east=cell+1,north=cell+kWorldSide,corner=north+1;
        if((m_AlleySurfaceEdges[cell]&3)==3 && (m_AlleySurfaceEdges[east]&6)==6 &&
           (m_AlleySurfaceEdges[north]&9)==9 && (m_AlleySurfaceEdges[corner]&12)==12) {
            for(int pad:{cell,east,north,corner}) m_AlleyDepthCm[pad]=0;
        }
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
        const int nextDepth=depth+7;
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
    m_PlayerVelocity={};
    m_PlayerPoseSpeed=0.f;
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

    // A fitted indoor camera often shows a subset of the active street mesh.
    // Reuse only inside the existing padded projection, reserving the same
    // margin for raised geometry as the streaming path below.
    const bool sameSize=request.width==m_BackgroundWidth && request.height==m_BackgroundHeight;
    if((m_Interior.model>=0 || m_BlendStart>=0.f) && request.radius<=m_BackgroundRadius &&
       request.stageHash==m_BackgroundStageHash && request.width<=m_BackgroundWidth && request.height<=m_BackgroundHeight) {
        const float dx=m_CameraX-m_BackgroundCenterX,dy=m_CameraY-m_BackgroundCenterY;
        // The radius includes six guard tiles, plus any drop in visible radius
        // when fitting a smaller floor. Both projected edges must still fit.
        const float guardTiles=float(m_BackgroundRadius-request.radius+6);
        if(std::abs(dx)<=guardTiles && std::abs(dy)<=guardTiles &&
           std::abs(dx-dy)*WorldContent::kTileHalfWidthPixels<=.5f*(m_BackgroundWidth-request.width)+150.f*WorldContent::kGameplayZoom &&
           std::abs(dx+dy)*WorldContent::kTileHalfHeightPixels<=.5f*(m_BackgroundHeight-request.height)+140.f*WorldContent::kGameplayZoom)
            return;
    }
    const bool changed=!sameSize || request.originX!=m_BackgroundCenterX || request.originY!=m_BackgroundCenterY ||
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
        const bool withinActiveMesh=sameSize && preparer && preparer->enabled && request.radius==m_BackgroundRadius &&
            request.stageHash==m_BackgroundStageHash &&
            std::abs(dx-dy)*WorldContent::kTileHalfWidthPixels<=150.f*WorldContent::kGameplayZoom &&
            std::abs(dx+dy)*WorldContent::kTileHalfHeightPixels<=140.f*WorldContent::kGameplayZoom;
        if(withinActiveMesh && !(hasRequestedMesh && m_Renderer->IsWorldBackgroundUploadReady())) {
            if(!hasRequestedMesh) QueueBackgroundPreparation(std::move(request));
            return;
        }

        if(hasRequestedMesh) {
            m_Renderer->CommitWorldBackground(request.originX*4.f,request.originY*4.f);
            m_BackgroundOccluders=std::move(preparer->stagedOccluders);
            preparer->staged=false;
        } else {
            PreparedBackground prepared;
            if(m_PreviousScene && m_PreviousScene->key.SameScene(request)) {
                prepared=std::move(m_PreviousScene->data);
            } else if(!m_BackgroundWidth) {
                std::future<PreparedBackground> initial;
                try { initial=std::async(std::launch::async,[this,request]{return BuildBackground(request);}); }
                catch(const std::system_error&) {}
                m_Renderer->WarmSceneAssets();
                prepared=initial.valid()?initial.get():BuildBackground(request);
            } else prepared=BuildBackground(request);

            // Save just the last displaced cell for a quick return through a doorway.
            // Streaming keeps its staged VBO and never copies a mesh on ordinary movement.
            PreviousScene* old=nullptr;
            if(m_BackgroundWidth && m_BackgroundStageHash==request.stageHash) {
                if(!m_PreviousScene) m_PreviousScene=std::make_unique<PreviousScene>();
                old=m_PreviousScene.get();
                old->key={m_BackgroundCenterX,m_BackgroundCenterY,m_BackgroundRadius,m_BackgroundWidth,
                    m_BackgroundHeight,request.detailedGround,request.referenceLook,m_BackgroundStageHash,{}};
                old->data.occluders=std::move(m_BackgroundOccluders);
            } else m_PreviousScene.reset();
            m_BackgroundOccluders=std::move(prepared.occluders);
            if(preparer) {
                m_Renderer->UploadWorldBackground(std::move(prepared.mesh),request.originX*4.f,request.originY*4.f,
                    old?&old->data.mesh:nullptr);
                preparer->staged=false;
                preparer->stagedOccluders.clear();
            } else {
                if(old) old->data.mesh=std::move(m_BackgroundMesh);
                m_BackgroundMesh=std::move(prepared.mesh);
                m_Renderer->UploadWorldBackground(m_BackgroundMesh,request.originX*4.f,request.originY*4.f);
            }
            if(old && old->data.mesh.vertices.capacity()*sizeof(Background::RenderVertex)>32u*1024u*1024u)
                m_PreviousScene.reset();
        }
        m_BackgroundCenterX=request.originX;
        m_BackgroundCenterY=request.originY;
        m_BackgroundRadius=request.radius;
        m_BackgroundWidth=request.width;
        m_BackgroundHeight=request.height;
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
        const float py=((x-originX)+(y-originY))*WorldContent::kTileHalfHeightPixels-WorldContent::kCameraGroundOffsetPixels;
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
        // One edge of an approach may already be on land while the other
        // still spans water. The centre tile alone cannot classify a bank.
        if(!span.approach) continue;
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
                if(!isMotorRoad(approachCell(bank,inside),approachTile(bank,inside))) continue;
                const int outside=approachCell(bank,inside+side);
                const auto neighbor=approachTile(bank,inside+side);
                // Urban walking tiles already own their kerbs. Continue the
                // bridge kerb along bare banks that have no sidewalk mesh.
                if(m_SidewalkTiles[outside] || m_RiverRoadLandings[outside] || isAccess(outside) ||
                   (neighbor!=Terrain::Water && neighbor!=Terrain::Field &&
                    neighbor!=Terrain::Forest && neighbor!=Terrain::Mountain && neighbor!=Terrain::Chasm)) continue;
                Background::AppendBridgeApproachCurb(result.mesh,alongX,bank,edge,side,originX,originY);
            }
        }
    }
    if(detailedGround) {
        std::vector<int> candidates;
        m_RenderIndex.SelectBuildings(m_Buildings,originX,originY,radius+WorldContent::OrdinaryBuildingSearchRadius(),candidates);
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
            const int frontage=(py+kWorldExtent)*kWorldSide+px+kWorldExtent;
            if(GetTerrain(px,py)!=Terrain::Road || (!m_RoadClasses[frontage] &&
                !std::binary_search(m_FormerRoadEdges.begin(),m_FormerRoadEdges.end(),frontage))) continue;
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
    const std::array<int,11> state={{m_Weapons.hasGun,m_Weapons.hasKnife,m_Weapons.ammo,m_Weapons.reserve,m_Weapons.reloading,
        strike?2:warning?1:0,m_Interior.model>=0,m_PlayerFloor,m_InjurySite,m_WoundRestRemaining>0.f,m_Wrapped}};
    if(!m_EquipmentLabel.empty() && state==m_EquipmentState)
        return m_EquipmentLabel;
    m_EquipmentState=state;
	std::wstring text=m_Weapons.hasGun?L"권총  "+std::to_wstring(m_Weapons.ammo)+L" / "+std::to_wstring(m_Weapons.reserve):(m_Weapons.hasKnife?L"전투 칼":L"맨손");
	if(m_Weapons.reloading) text+=L" · 장전 중";
    if(m_Interior.model>=0) text+=L"  ·  "+std::to_wstring(m_PlayerFloor+1)+L"층";
    if(m_WoundRestRemaining>0.f) {
        text+=m_InjurySite==1?L" · 팔 부상":m_InjurySite==2?L" · 다리 부상":L" · 부상";
        if(m_Wrapped) text+=L" (붕대)";
    }
    if(strike) text+=L"\n공격 임박 · 왼쪽 Ctrl 방어 또는 이탈";
    else if(warning) text+=L"\n경비 구역 · 거리를 벌리세요";
	return m_EquipmentLabel=text;
}

void PrototypeWorld::DismissDialogue()
{
    m_Investigating=false;
    m_PlaceItem=m_MoveDecor=m_PlaceRoom=-1;
    m_Boarding=-1;m_MapOpen=false;m_VitalsOpen=false;
    m_ResidentPanel=0;
    m_CraftingOpen=false;
    m_PendingBarter={};
    m_HomeLayoutOpen=false;
    m_ConversingResident=-1;
    m_OpenBox={-1,-1};m_StorageOpen=false;m_BagOpen=false;m_FeedbackItem=-1;m_PickupNotice=false;
	m_InspectionPanel=false;
	m_DialogueRemaining=0.f;
	m_DialogueText.clear();
	m_DialoguePages.clear();
	m_DialoguePage=0;
}
