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

constexpr int kBarterItems[]={ItemArt::Crop,ItemArt::Wood,ItemArt::MachinePart};

const char* BarterItemName(int item) {
    if(item==ItemArt::Wood) return "목재";
    if(item==ItemArt::MachinePart) return "기계부품";
    return "작물";
}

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
	std::cout << "\n[기록 보관소] 신호가 감지되었습니다. WASD 또는 방향키로 폐허를 탐험하세요.\n";
	std::cout << "[레벨 1] F: 줍기·채집·마시기, B: 배낭, Z: 근접 공격, X: 사격, C: 장전.\n";
	SetDialogue("WASD  이동    ·    청록색 물탱크 옆에서 E로 물 마시기\n금색 표식 근처에서 F로 줍기    ·    B로 배낭 열기\nF1  공방 안내    ·    F5  저장    ·    F9  이어하기");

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

float PrototypeWorld::PhysicalEffort(float base) const
{
    return m_Thirst<kLowNeed?base*1.5f:base;
}

void PrototypeWorld::ApplyPlayerDamage(float amount)
{
    if(IsIncapacitated()) return;
    if(amount>0) m_Sounds.emit(GameSound::Cue::Hurt);
    m_Health=fmaxf(0.f,m_Health-amount);
    if(!IsIncapacitated()) return;

    m_Sleeping=false;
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
    npc.workRoute.clear();
    npc.workDestination=-1;
    npc.rest=ResidentRest::Awake;
    npc.walking=false;
}

void PrototypeWorld::ApplyResidentHit(int resident)
{
    auto& npc=m_Residents[resident];
    if(!npc.IsAutonomous()) return;
    npc.health=fmaxf(0.f,npc.health-8.f);
    if(npc.health>0.f) {
        npc.machineRecovery=8.f;
        RecordMonitorEvent(npc.village,"machine_attack","경비 로봇에 맞은 주민이 잠시 쉬고 있습니다.",
            MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
        return;
    }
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
    RecordMonitorEvent(npc.village,"resident_died","경비 로봇에 맞은 주민이 사망했습니다.",
        MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
}

void PrototypeWorld::ResolvePlayerDeath()
{
    if(!IsIncapacitated() || m_WorldEnded) return;
    const int successor=FindSuccessor();
    Remains body;
    body.resident=m_ControlledResident;
    body.body={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    body.bag=BackpackOnGround()?m_BackpackGround:body.body;
    body.hadBackpack=true;
    body.items=m_Resources;
    for(auto& shop:m_CityWorkshops) SettleOreOrder(shop,body.items);
    body.lockers=std::move(m_PlayerLockers);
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
            body.lockers[address][ItemArt::Crop]+=site.storedCrops;
            site.storedCrops=0;
        }
    }
    m_Remains.push_back(std::move(body));
    if(m_ControlledResident>=0) m_Residents[m_ControlledResident].health=0.f;

    m_Resources.fill(0);
    m_Weapons={};
    m_HasGatheringTool=m_HasDrill=false;
    m_Knowledge.fill(0);
    m_PlayerDiscovery=0;
    m_KnowsMorse=m_KnowsEnglish=false;
    m_CrateWorkshop=-1;
    m_Sleeping=m_Bleeding=false;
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
    m_ExerciseDistance=m_CombatExperience=m_SurvivalExperience=0.f;
    m_CombatLevel=m_SurvivalLevel=1;
    m_GatherReadyAt=m_WorldSeconds;
    m_PlayerDiscovery=npc.personalKnowledge;
    if(npc.field>=0) m_Facilities[npc.field].playerCropPlot=npc.cropPlot;
    npc.cropPlot={};
    MoveResidentPossessions(npc,m_Resources,m_PlayerLockers);
    RecordMonitorEvent(npc.village,"player_succeeded","살아 있는 기존 주민에게 조작이 넘어갔습니다.");
    const auto& location=m_Remains.back().body;
    SetDialogue("[주민 계승] 주민 "+std::to_string(successor+1)+"의 삶을 이어갑니다.\n"+
        (npc.home>=0?"내 거처: "+WorkSiteAddress(npc.home)+"\n":std::string{})+
        "이전 인물이 있던 좌표 "+std::to_string(int(std::lround(location.x)))+", "+
        std::to_string(int(std::lround(location.y)))+" · 현장에서 F로 소지품 회수");
}

bool PrototypeWorld::HasResidentPowerOrder(int resident) const
{
    const auto& npc=m_Residents[resident];
    const auto& shop=m_CityWorkshops[npc.village];
    return resident==shop.worker && shop.site>=0 && npc.personalKnowledge>0 &&
        (shop.stage==WorkshopStage::ShaftOrdered || shop.stage==WorkshopStage::Powered);
}

void PrototypeWorld::UpdateResidentRoutine(size_t i)
{
    auto& npc=m_Residents[i];
    if(npc.rest!=ResidentRest::Sleeping) {
        if(npc.hydration<35.f && npc.drinkingWater>0) {
            --npc.drinkingWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
            npc.meals==0 && npc.belongings[5]==0;
        if(hungry && npc.pantry==0) TryShareResidentMeal(int(i));
        EatResidentMeal(npc);
    }
    auto& shop=m_CityWorkshops[npc.village];
    const bool crateOrder=npc.crateOrderPending && npc.crateWorkshop>=0 &&
        size_t(npc.crateWorkshop)<m_Facilities.size()+m_Buildings.size();
    const bool crateReady=crateOrder && npc.belongings[ItemArt::Wood]>=kCrateWood;
    const bool poweredOrder=HasResidentPowerOrder(int(i));
    const bool poweredWork=poweredOrder && npc.belongings[ItemArt::Scrap]>=kWorkshopMaterialCost &&
        npc.belongings[ItemArt::MachinePart]>=kWorkshopMaterialCost;
    const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
        npc.meals==0 && npc.belongings[5]==0;
    // Complete a nearby water stop before starting another trip home to rest.
    const float drinkRange=kWaterRecovery*kResidentWalkSpeed/kHydrationLoss;
    const bool finishingWater=npc.rest==ResidentRest::Awake && npc.supplyItem==ItemArt::RawWater &&
        npc.workDestination==npc.supplySite && !npc.workRoute.empty() && npc.workRoute.size()<=drinkRange;
    const bool takingCareOfNeeds=(!finishingWater && UpdateResidentRest(npc)) ||
        (hungry && UpdateFoodWork(npc)) || UpdateResidentWater(npc) ||
        (finishingWater && UpdateResidentRest(npc));
    const bool refiningOre=shop.worker==int(i) && shop.oreOrder==OreOrder::Pending && npc.personalKnowledge>0;
    if(!takingCareOfNeeds && refiningOre) {
        UpdateOreOrder(npc,shop);
    } else if(!takingCareOfNeeds && crateReady) {
        if(AtWorkStation(npc,npc.crateWorkshop)) {
            npc.belongings[ItemArt::Wood]-=kCrateWood;
            ++npc.personalCrates;
            npc.crateOrderPending=false;
            RecordMonitorEvent(npc.village,"crate_produced","주민이 개인 보관 상자를 만들었습니다.",GetWorkSite(npc.crateWorkshop).district);
            FinishResidentWork(npc);
        }
    } else if(!takingCareOfNeeds && poweredWork) {
        UpdatePoweredWork(npc,shop);
    } else if(!takingCareOfNeeds && npc.home>=0) {
        const bool gathering=(crateOrder && ObtainResidentMaterial(npc,ItemArt::Wood,kCrateWood)) ||
            (poweredOrder && (ObtainResidentMaterial(npc,ItemArt::Scrap,kWorkshopMaterialCost) ||
                ObtainResidentMaterial(npc,ItemArt::MachinePart,kWorkshopMaterialCost)));
        const bool provision=i>=m_OriginalResidents || m_WorldSeconds>=30.f;
        if(!gathering && (!provision || !UpdateFoodWork(npc)) && !UpdateResidentFarm(npc) &&
           !StoreResidentSurplus(npc,poweredOrder)) {
            const int destination=int(i)==shop.worker && shop.site>=0?shop.site:npc.home;
            if(AtWorkStation(npc,destination)) {
                npc.goalX=npc.worldX;
                npc.goalY=npc.worldY;
            }
        }
    }
}

void PrototypeWorld::Update(float deltaTime)
{
    if(m_WorldEnded) return;
    const float motionDt=(std::max)(0.f,(std::min)(deltaTime,.25f));
    AdvanceDoors(motionDt);
    if(m_Bleeding) ApplyPlayerDamage(kBleedingPerSecond*motionDt);
    const bool incapacitated=IsIncapacitated();
    const bool handlingBackpack=BackpackBusy();
    const auto previousMotion=m_PlayerMotion;
    const float previousPoseSpeed=m_PlayerPoseSpeed;
    const float oldX=m_PlayerX,oldY=m_PlayerY;
    float actualDistance=incapacitated?0.f:UpdateBackpack(motionDt);
    float targetYaw=m_PlayerYaw;
    const float previousDay=DayLighting::WorldDay(m_WorldSeconds);
	m_WorldSeconds += motionDt;
	float screenMoveX = 0.f;
	float screenMoveY = 0.f;

	if (m_MoveLeft) screenMoveX -= 1.f;

	if (m_MoveRight) screenMoveX += 1.f;

	if (m_MoveUp) screenMoveY += 1.f;

	if (m_MoveDown) screenMoveY -= 1.f;
    const float inputLength=std::hypot(screenMoveX,screenMoveY);
    const bool hasMovementInput=!incapacitated && !handlingBackpack && inputLength>0.f;
    if(incapacitated || handlingBackpack) {
        m_PlayerVelocity={};
    } else if(hasMovementInput || m_PlayerVelocity.Speed()>0.f) {
        PlayerMotion::GroundVelocity target;
        if(hasMovementInput) {
            // Convert screen-relative input to a direction on the ground plane.
            const bool sprint=m_RunHeld && m_Stamina>18.f && m_Satiety>=kLowNeed &&
                m_Thirst>=kLowNeed && m_Fatigue<=kHighFatigue;
            const float scale=(sprint?PlayerMotion::RunSpeed:kPlayerSpeed)*.70710678f/inputLength;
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
    if(hasMovementInput || m_PlayerMoving) m_Sleeping=false;
    if(!incapacitated) {
        m_Satiety=fmaxf(0.f,m_Satiety-motionDt*(m_PlayerMoving?.09f:.05f));
        m_Thirst=fmaxf(0.f,m_Thirst-motionDt*kHydrationLoss);
        m_Fatigue=UpdateHumanFatigue(m_Fatigue,motionDt,m_PlayerMoving,m_Sleeping);
        if(m_Sleeping && !m_Bleeding) {
            m_WoundRestRemaining=fmaxf(0.f,m_WoundRestRemaining-motionDt);
            m_Health=fminf(100.f,m_Health+motionDt*kSleepHealingPerSecond);
            if(m_Fatigue<=0.f && m_WoundRestRemaining<=0.f) {
                m_Sleeping=false;
                SetDialogue("[수면] 충분히 쉬었습니다.");
            }
        }
    }

    if(m_PlayerMoving) {
        const float dx=m_PlayerX-oldX,dy=m_PlayerY-oldY;
        m_PlayerFacing=PlayerMotion::Direction(dx-dy,dx+dy);
        targetYaw=PlayerMotion::Heading(dx-dy,dx+dy);
        if(!handlingBackpack) {
            const float effort=PhysicalEffort(m_PlayerVelocity.Speed()>kPlayerSpeed+PlayerMotion::StopSpeed?.66f:.22f);
            m_Stamina=fmaxf(fminf(m_Stamina,18.f),m_Stamina-actualDistance*effort);
            m_ExerciseDistance+=actualDistance;
            if(m_ExerciseDistance>=24.f) {
                m_ExerciseDistance=0.f;
                AddSurvivalExperience(6.f);
            }
        }
    } else if(hasMovementInput) {
        m_PlayerFacing=PlayerMotion::Direction(screenMoveX,screenMoveY);
        targetYaw=PlayerMotion::Heading(screenMoveX,screenMoveY);
    } else if(!incapacitated && !handlingBackpack) {
        const bool fatigued=m_Fatigue>kHighFatigue;
        const float cap=fatigued?kFatiguedStaminaCap:100.f;
        if(m_Stamina<cap) {
            const float recovery=7.f*(m_Satiety<kLowNeed?.45f:1.f)*(m_Thirst<kLowNeed?.5f:1.f)*
                (fatigued?.5f:1.f)*(m_WoundRestRemaining>0.f?.5f:1.f);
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
    const float stride=actualDistance/PlayerMotion::StrideDistance((previousPoseSpeed+m_PlayerPoseSpeed)*.5f);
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
        npc.hydration=fmaxf(0.f,npc.hydration-motionDt*kHydrationLoss);
        const float energyUsed=motionDt*(npc.walking && npc.machineRecovery<=0.f?1.25f:1.f);
        npc.hunger=fminf(ResidentNpc::MealHunger,npc.hunger+energyUsed);
        npc.fatigue=UpdateHumanFatigue(npc.fatigue,motionDt,npc.walking,npc.rest==ResidentRest::Sleeping);
        if(npc.rest==ResidentRest::Sleeping) npc.health=fminf(100.f,npc.health+motionDt*kSleepHealingPerSecond);
        const bool suspended=UpdateResidentThreat(npc,m_ResidentThreats[i],motionDt);
        if(npc.machineRecovery>0.f) {
            npc.walking=false; npc.stepDistance=0.f;
            npc.machineRecovery=fmaxf(0.f,npc.machineRecovery-motionDt);
            continue;
        }
        if(suspended && int(i)==m_HomeVisitor.resident) FinishHomeVisit();
        if(int(i)==m_ConversingResident) {
            FaceResidentTowardPlayer(npc);
            npc.gaitPhase=PlayerMotion::Advance(npc.gaitPhase,0.f,PlayerMotion::Idle,motionDt);
            if(int(i)==m_HomeVisitor.resident) m_HomeVisitor.until+=motionDt;
            continue;
        }
        if(!suspended && motionDt>0.f && m_PumpState==PumpState::Operational &&
           npc.hydration<35.f) TryResidentPumpDrink(int(i));
        if(!suspended && (int(i)!=m_HomeVisitor.resident || !UpdateHomeVisitor(npc))) UpdateResidentRoutine(i);

		const float dx=npc.goalX-npc.worldX,dy=npc.goalY-npc.worldY;
		const float distance=sqrtf(dx*dx+dy*dy);
		if(distance>.003f) {
            const float speed=suspended?PlayerMotion::RunSpeed:kResidentWalkSpeed;
            const float step=(std::min)(distance,motionDt*speed);
            InteriorTarget nearby;
            if(int(i)==m_HomeVisitor.resident && m_HomeVisitor.stage>=HomeVisit::Invited)
                nearby=HomeEntrance(m_HomeVisitor.home);
            else if(npc.rest==ResidentRest::Entering || npc.usesBuildingSurface || npc.interior.model>=0)
                nearby=ResidentHomeEntrance(npc);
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
    if((m_DialogueRemaining<=0.f && m_ConversingResident>=0) ||
       (m_HomeLayoutOpen && (m_DialogueRemaining<=0.f || !IsPlayersHome(HomeAddress(m_Interior)))))
        DismissDialogue();
	m_BagSiteCheckTimer -= deltaTime;
	if(m_BagSiteCheckTimer <= 0.f) {
        m_BagSiteCheckTimer=.3f;
        if(m_BagOpen && InventoryLockerSite()!=m_BagSite) ShowResources();
    }

	if (m_Weapons.FinishReload(deltaTime))
		SetDialogue("[장전 완료] 전투 경험치가 높을수록 장전 시간이 짧아집니다.");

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

bool PrototypeWorld::CanTalkToResident(int resident) const
{
    const auto& npc=m_Residents[resident];
    return npc.IsAutonomous() && npc.relationship>-25 && npc.rest!=ResidentRest::Sleeping &&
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
    auto& resident=m_Residents[owner];
    const bool atHome=HomeAddress(resident.interior)==address;
    if(!CanHost(resident) || (!atHome && !PlayerCanReach(resident))) {
        SetDialogue("[방문] 지금은 거주자가 응답할 수 없습니다.");return false;
    }
    if(resident.relationship<0) {
        SetDialogue("[방문] 거주자가 문 앞에서 이야기하자고 합니다.");return false;
    }
    ClearGuestAccess();
    m_GuestHome=address;
    SetDialogue("[방문] 거주자가 이번 방문을 허락했습니다.");
    return true;
}

void PrototypeWorld::RequestGuestStorage(int owner)
{
    auto& resident=m_Residents[owner];
    if(m_GuestHome!=resident.home || !CanHost(resident) || !PlayerCanReach(resident) ||
       resident.relationship<50 || resident.pantry<2) {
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
    if(resident.warnedIntruder) resident.relationship=(std::max)(-100,resident.relationship-12);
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
       m_HomePolicy==HomePolicy::Restricted || IsIncapacitated() || m_Sleeping ||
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
        if(resident.home<0 || resident.fatigue>=resident.restThreshold ||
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
        auto route=VillagePath(ResidentRouteStart(resident),access,10);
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
            SetDialogue("[방문] 이웃이 거래를 제안했습니다. 필요한 물건 "+std::string(BarterItemName(visit.wantedItem))+"\n"+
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
        bool granted=false;
        const int owner=HomeResident(address);
        if(m_Interior.model<0 && !IsPlayersHome(address) && owner>=0 && m_GuestHome!=address) {
            if(!RequestHomeEntry(address,owner)) return;
            granted=true;
            if(IsInteriorDoorOpen(target.facility,target.index)) return;
        }
        const unsigned key=DoorKey(target.facility,target.index);
        const bool opening=!IsInteriorDoorOpen(target.facility,target.index);
        const float progress=DoorProgress(target.facility,target.index);
        if(DoorSweepBlocked(target,progress,opening?1.f:0.f)) {
            SetDialogue("[문] 문짝이 움직일 공간을 비워 주세요.");
            return;
        }
        m_InteriorDoors[key]={target,progress,opening};
        m_Sounds.emit(GameSound::Cue::Door);
        if(!granted) DismissDialogue();
        return;
    }
    const int npc=FindResidentForAction();
    if(npc<0) {
        if(conversationOnly || m_ConversingResident>=0) SetDialogue("[대화] 같은 공간의 주민에게 가까이 가세요.");
        else QuickCollect(includeNearbyLoot);
        return;
    }
    if(!CanTalkToResident(npc)) {
        SetDialogue(m_Residents[npc].relationship<=-25?"[대화] 주민이 대화를 거절했습니다.":
            "[대화] 주민이 지금은 대화할 수 없습니다.");
        return;
    }
    auto& resident=m_Residents[npc];
    resident.relationship=(std::min)(100,resident.relationship+2);
    if(resident.walking) resident.gaitPhase=0.f;
    resident.walking=false;
    resident.stepDistance=0.f;
    FaceResidentTowardPlayer(resident);
    m_Sounds.emit(GameSound::Cue::Talk);
    PrintGeneratedNpcDialogue(npc);
}

void PrototypeWorld::HelpResident(bool parts)
{
    const int index=FindResidentForAction();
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
    const int i=FindResidentForAction();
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

void PrototypeWorld::UseSite(bool chooseBarterItem)
{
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
    if(!CanHost(npc) || npc.relationship<0 ||
       (size_t(resident)<m_ResidentThreats.size() && m_ResidentThreats[resident]>=0))
        return "주민이 지금은 교환할 수 없습니다.";
    if(!IsBarterItem(item) || m_Resources[item]<=0)
        return "교환할 품목이 배낭에 없습니다. 작물·목재·기계부품을 가져오세요.";
    if(npc.meals<2) return "주민에게 교환할 여분 보존식이 없습니다.";
    if(npc.belongings[item]>=kResidentStorageLimit) return "주민의 소지품에 더 받을 공간이 없습니다.";
    if(item==ItemArt::Wood && ((!npc.crateOrderPending && npc.personalCrates>0) ||
       npc.homeSupplies[item]>=kCrateWood-npc.belongings[item]))
        return "주민은 보관 상자에 필요한 목재를 이미 갖췄습니다.";
    if(item==ItemArt::MachinePart && (!HasResidentPowerOrder(resident) ||
       npc.homeSupplies[item]>=kWorkshopMaterialCost-npc.belongings[item]))
        return "주민에게 기계부품이 필요한 공방 작업이 없습니다.";
    // One unit leaves the bag before one unit enters it.
    if(ResourceLoad()>120) return "배낭에 교환품을 받을 공간이 없습니다.";
    return nullptr;
}

int PrototypeWorld::ChooseBarterItem(int resident,int after,bool preferWorkSupplies) const
{
    int first=0;
    const int count=int(sizeof(kBarterItems)/sizeof(kBarterItems[0]));
    for(int i=0;i<count;++i) if(kBarterItems[i]==after) first=i+1;
    for(int i=0;i<count;++i) {
        const int item=kBarterItems[preferWorkSupplies?count-1-i:(first+i)%count];
        if(!BarterRefusal(resident,item)) return item;
    }
    return -1;
}

bool PrototypeWorld::BarterWithResident(int resident,bool chooseItem,int visitorRequest)
{
    int item=visitorRequest;
    if(chooseItem || item<0) {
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
    SetDialogue("[물물교환 제안] "+std::string(BarterItemName(item))+" 1개 ↔ 보존 식량 1개\nEnter 수락 · Shift+Enter 품목 선택",
        m_ConversingResident==resident?resident:-1);
    m_PendingBarter={resident,item};
}

bool PrototypeWorld::CompleteBarter(int resident,int item)
{
    if(!PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[물물교환] 거래를 제안한 주민에게 가까이 가세요.");return false;
    }
    if(const char* reason=BarterRefusal(resident,item)) {
        SetDialogue("[물물교환] "+std::string(reason));return false;
    }
    auto& npc=m_Residents[resident];
    --m_Resources[item];
    ++m_Resources[ItemArt::Ration];
    --npc.meals;
    ++npc.belongings[item];
    SetDialogue("[물물교환] "+std::string(BarterItemName(item))+" 1개를 건네고 보존 식량 1개를 받았습니다.",
        m_ConversingResident==resident?resident:-1);
    m_FeedbackItem=ItemArt::Ration;
    return true;
}

void PrototypeWorld::ToggleSleep()
{
    if(IsIncapacitated()) return;
    if(m_Sleeping) {m_Sleeping=false; SetDialogue("[수면] 잠에서 깼습니다.");return;}
    if(m_Bleeding) {SetDialogue("[수면] 먼저 배낭의 의료 소모품으로 지혈하세요.");return;}
    if(m_Interior.model<0) {SetDialogue("[수면] 실내에 들어가서 잠을 청하세요.");return;}
    const int site=HomeAddress(m_Interior),owner=HomeResident(site);
    if(IsPlayersHome(site) && HasHomeSpot(HomeUse::Rest) && !CanUseHomeSpot(HomeUse::Rest)) {
        SetDialogue("[수면] 지정한 휴식 자리로 이동하세요. "+HomeSpotDirections(HomeUse::Rest));return;
    }
    if(owner>=0 && !IsPlayersHome(site) && !(m_GuestBed && m_GuestHome==site)) {
        const auto& resident=m_Residents[owner];
        if(m_GuestHome!=site || resident.relationship<18 || !CanHost(resident) || !PlayerCanReach(resident)) {
            SetDialogue("[수면] 거주자가 침대 사용을 허락하지 않았습니다.");return;
        }
        m_GuestBed=true;
        SetDialogue("[수면] 거주자가 침대 사용을 허락했습니다. Shift+R로 쉽니다.");return;
    }
    m_Sleeping=true;
    m_PlayerVelocity={};
    SetDialogue("[수면] 쉬는 중 · 이동하거나 Shift+R로 일어납니다.");
}

void PrototypeWorld::EatCrop(int food)
{
    if(IsIncapacitated()) return;
    if((food!=ItemArt::Crop && food!=ItemArt::Fish) || !m_Resources[food]) {SetDialogue("[식사] 배낭에 먹을 식량이 없습니다.");return;}
    if(m_Satiety>=99.f && m_Stamina>=100.f && m_Health>=100.f) {SetDialogue("[식사] 지금은 충분히 회복했습니다.");return;}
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
    npc.relationship=(std::min)(100,npc.relationship+12);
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
            SetDialogue("[생활] 가까운 주민 앞에서 I로 살펴보세요.");return;
        }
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

void PrototypeWorld::SetDialogue(const std::string& utf8Text,int speaker)
{
    const int length=MultiByteToWideChar(CP_UTF8,0,utf8Text.data(),int(utf8Text.size()),nullptr,0);
    std::wstring text(length,L'\0');
    if(length) MultiByteToWideChar(CP_UTF8,0,utf8Text.data(),int(utf8Text.size()),&text[0],length);
    SetDialogue(text,speaker);
}

void PrototypeWorld::SetDialogue(const std::wstring& text,int speaker)
{
    m_PendingBarter={};
    m_HomeLayoutOpen=false;
    m_ConversingResident=speaker;
    m_BagOpen=false;m_FeedbackItem=-1;
    m_InspectionPanel=false;
    m_DialogueText=text;
    if(text.empty()) {DismissDialogue();return;}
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
void PrototypeWorld::InteractAt(float screenX,float screenY)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_BagOpen) return;
    if(m_Interior.model>=0) {
        const auto& items=RoomSupplies();
        const unsigned taken=TakenSupplies();
        int hit=-1;
        float best=14.f;
        for(int i=0;i<int(items.size());++i) {
            if(taken&(1u<<i)) continue;
            float x,y;
            WorldToScreen(items[i].x,items[i].y,&x,&y);
            const float distance=std::hypot(screenX-x,screenY-y-WorldContent::ProjectedHeight(items[i].feet.z+(items[i].fixture>=0?SupplyMesh::CounterHeight:0.f))-4.f);
            if(distance<best) {best=distance;hit=i;}
        }
        if(hit>=0) {
            if(hit==NearbySupply()) CollectSupply(hit);
            else SetDialogue("[실내] 물건 가까이로 이동하세요.");
            return;
        }
    }
    int picked=-1;
    float best=(std::numeric_limits<float>::max)();
    if(m_Interior.model<0) {
        for(int index=0;index<int(m_Loot.size());++index) {
            const auto* actor=m_SceneGraph.FindActor(m_LootActors[index]);
            if(m_Loot[index].collected || !actor || !actor->IsActive()) continue;
            float x,y;
            WorldToScreen(actor->GetWorldX(),actor->GetWorldY(),&x,&y);
            const auto art=WorldContent::GroundItem(ItemArt::Water+int(m_Loot[index].type));
            const float iconY=y+4.f;
            const float dx=screenX-x;
            const float iconDy=screenY-iconY;
            const float markerDy=screenY-(y+art.cellSize+6.f);
            const float halfSize=art.cellSize*.5f;
            const bool iconHit=std::abs(dx)<=halfSize && std::abs(iconDy)<=halfSize;
            const bool markerHit=std::abs(dx)<=7.f && std::abs(markerDy)<=9.f;
            if(!iconHit && !markerHit) continue;
            const float dy=iconHit && markerHit?(std::min)(std::abs(iconDy),std::abs(markerDy)):
                std::abs(iconHit?iconDy:markerDy);
            const float distance=dx*dx+dy*dy;
            if(distance<best) {
                picked=index;
                best=distance;
            }
        }
    }
    if(picked>=0) CollectGroundLoot(picked);
    else Interact(false,false);
}

void PrototypeWorld::QuickCollect(bool includeNearbyLoot)
{
    if(IsIncapacitated() || BackpackBusy() || TryPickUpBackpack() || RecoverRemains()) return;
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
    if(TryFillWaterFromOutlet()) return;
    if(m_Interior.model<0 && ((IsNearEquipmentCache() && !m_Weapons.hasGun) ||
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
    for(int turn:{0,1,-1,2,-2,3,-3,4}) {
        const int facing=(m_PlayerFacing+8+turn)%8;
        float dx,dy;
        BackpackMotion::PlacementOffset(facing,dx,dy);
        const float x=m_PlayerX+WorldContent::MetresToTiles(dx),y=m_PlayerY+WorldContent::MetresToTiles(dy);
        MovementLocation ground{},edge{};
        if(!TraceBackpackPath(x,y,ground)) continue;
        const float margin=WorldContent::MetresToTiles(.19f);
        if(!TraceBackpackPath(x+margin,y,edge) || !TraceBackpackPath(x-margin,y,edge) ||
            !TraceBackpackPath(x,y+margin,edge) || !TraceBackpackPath(x,y-margin,edge)) continue;
        m_BackpackGround=ground;
        m_BackpackFacing=facing;
        return true;
    }
    return false;
}

PrototypeWorld::NearbyRemains PrototypeWorld::FindNearbyRemains() const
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
        const auto& remains=m_Remains[i];
        const bool gear=remains.weapons.hasGun || remains.weapons.hasKnife ||
            remains.weapons.reserve>0 || remains.gatheringTool || remains.drill;
        const bool goods=std::any_of(remains.items.begin(),remains.items.end(),[](int count){return count>0;});
        const float body=gear?distanceTo(remains.body):(std::numeric_limits<float>::max)();
        const float bag=goods?distanceTo(remains.bag):(std::numeric_limits<float>::max)();
        const float distance=(std::min)(body,bag);
        if(distance>=nearest) continue;
        nearest=distance;
        result={i,body<(std::numeric_limits<float>::max)(),bag<(std::numeric_limits<float>::max)()};
    }
    return result;
}

bool PrototypeWorld::RecoverRemains()
{
    const auto nearby=FindNearbyRemains();
    if(nearby.index<0) return false;
    auto& remains=m_Remains[nearby.index];
    int recovered=0;
    if(nearby.bag) {
        int available=(std::max)(0,120-ResourceLoad());
        for(size_t item=0;item<remains.items.size() && available>0;++item) {
            const int count=(std::min)(available,remains.items[item]);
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
        takeTool(m_HasGatheringTool,remains.gatheringTool);
        takeTool(m_HasDrill,remains.drill);
        const bool takeGun=!m_Weapons.hasGun && remains.weapons.hasGun;
        if(takeGun) {
            m_Weapons.hasGun=true;
            m_Weapons.ammo=remains.weapons.ammo;
            m_Weapons.upgradeLevel=remains.weapons.upgradeLevel;
            remains.weapons.hasGun=false;
            remains.weapons.ammo=remains.weapons.upgradeLevel=0;
            ++recovered;
        }
        if(m_Weapons.hasGun && remains.weapons.reserve>0) {
            const int count=(std::min)((std::numeric_limits<int>::max)()-m_Weapons.reserve,remains.weapons.reserve);
            m_Weapons.reserve+=count;
            remains.weapons.reserve-=count;
            recovered+=count>0?1:0;
        }
    }
    SetDialogue(recovered>0?"[유품 회수] 물건을 챙겼습니다. 배낭 한도나 이미 보유한 장비 때문에 남은 물건은 원래 위치에 있습니다.":
        "[유품 회수] 배낭 공간이나 사용할 장비 슬롯이 필요합니다.");
    return true;
}

bool PrototypeWorld::BackpackWithinReach() const
{
    const MovementLocation player={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    return m_BackpackState==BackpackState::Grounded && BackpackSurfaceMatches(player,m_BackpackGround) &&
        std::hypot(m_BackpackGround.x-m_PlayerX,m_BackpackGround.y-m_PlayerY)<=
            WorldContent::MetresToTiles(BackpackMotion::ReachMetres);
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
            SetDialogue("[배낭] 바닥의 배낭 옆에서 F를 누르면 다시 멥니다.");
        }
    } else if(m_BackpackState==BackpackState::PickingUp) {
        m_BackpackAction=(std::max)(0.f,m_BackpackAction-dt/BackpackMotion::Duration);
        if(m_BackpackAction<=0.f) {
            m_BackpackState=BackpackState::Worn;
            m_Sounds.emit(GameSound::Cue::Bag);
            SetDialogue("[배낭 착용] 배낭을 다시 멨습니다. B로 소지품을 확인하세요.");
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
            "회분. 녹색 표지는 재배지로 이어집니다.\n"+PumpNote());
        m_FeedbackItem=ItemArt::Water;
        return;
    }
	if(m_Interior.model>=0) return;
	if (IsNearEquipmentCache() && (!m_Weapons.hasGun || FindNearbyItem()<0))
	{
		if (!m_Weapons.hasKnife)
		{
			m_Weapons.hasKnife = true;
			SetDialogue("[폐허 장비함] 전투 칼을 받았습니다. Z로 근접 공격을 사용하세요.");
            m_FeedbackItem=ItemArt::Knife;
            m_Sounds.emit(GameSound::Cue::Pickup);
			return;
		}

		if (!m_Weapons.hasGun)
		{
			m_Weapons.hasGun = true;
			m_Weapons.ammo = PlayerWeapons::MagazineSize;
			m_Weapons.reserve = 18;
			SetDialogue("[폐허 장비함] 권총과 탄약을 받았습니다. X로 사격하고 C로 장전하세요.");
            m_FeedbackItem=ItemArt::Pistol;
            m_Sounds.emit(GameSound::Cue::Pickup);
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

    CollectGroundLoot(itemIndex);
}

void PrototypeWorld::CollectGroundLoot(int index)
{
    auto& loot=m_Loot[index];
    auto* actor=m_SceneGraph.FindActor(m_LootActors[index]);
    if(loot.collected || !actor || !actor->IsActive() || m_Interior.model>=0) return;
    if(std::hypot(actor->GetWorldX()-m_PlayerX,actor->GetWorldY()-m_PlayerY)>=1.65f) {
        SetDialogue("[줍기] 이 물품에 가까이 가세요.");
        return;
    }
    if(ResourceLoad()>=120) {
        SetDialogue("[줍기] 배낭이 가득 찼습니다.");
        return;
    }

    const int item=ItemArt::Water+int(loot.type);
    ++m_Resources[item];
    loot.collected=true;
    actor->SetEnabled(false);
    m_SceneGraph.Cull(m_CameraX,m_CameraY,kChunkTileSize,ActiveChunkRadius());
    SetDialogue(std::wstring(ItemArt::Name(item))+L"  +1    ·    보유 "+std::to_wstring(m_Resources[item])+L"개\nB  배낭에서 사용");
    m_FeedbackItem=item;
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
	InterruptGuard(guard,24.f + m_Weapons.upgradeLevel * 7.f);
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
	--m_Weapons.ammo;
	const float accuracy = fminf(0.92f, 0.58f + m_CombatLevel * 0.07f);
	const bool hit = Noise(static_cast<int>(m_PlayerX * 10.f), static_cast<int>(m_PlayerY * 10.f), m_Weapons.ammo + m_CombatLevel * 31) < accuracy;

	if (hit)
	{
		InterruptGuard(guard,18.f + m_CombatLevel * 4.f + m_Weapons.upgradeLevel * 6.f);
	}
	else
	{
		SetDialogue("[전투] 사격이 빗나갔습니다. 전투 레벨을 올리면 정확도가 증가합니다.");
	}
}

void PrototypeWorld::Reload()
{
	if (!m_Weapons.StartReload(m_CombatLevel))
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
    m_Renderer->DrawGroundShadow(sx,sy,size*.55f,size*.15f,.42f);
    m_Renderer->DrawSupply(art,sx,sy);
    if(!cache || !m_Weapons.hasGun) {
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
    if(IsIncapacitated() || BackpackBusy() || m_Sleeping || m_BagOpen) return L"";
    if(BackpackWithinReach()) {
        if(focus) *focus={m_BackpackGround.x,m_BackpackGround.y,10.f};
        return L"F 바닥의 배낭 다시 메기";
    }
    if(FindNearbyRemains().index>=0) return L"F 유품 회수";
    const int supply=NearbySupply();
    if(supply>=0) {
        const auto& target=RoomSupplies()[supply];
        return std::wstring(L"F  ")+ItemArt::Name(target.item)+(target.harvest?L" 채집":L" 줍기");
    }
    if(NearWaterPoint()) {
        if(focus) *focus={float(m_WaterPoint[0]),float(m_WaterPoint[1]),21.f};
        if(m_PumpState==PumpState::Repaired && m_WaterServings<8) return L"Enter  펌프 시험 가동";
        if(m_PumpState==PumpState::Diagnosed && m_Resources[ItemArt::Wood]>=2) return L"Enter  손잡이 교체";
        if(m_PumpState==PumpState::Operational) {
            if(!m_WaterServings) return m_PumpReserve?L"Enter  탱크 보충":L"식수 소진";
            if(m_Thirst>=99.f && m_WaterServings<8 && m_PumpReserve) return L"Enter  탱크 보충";
            if(m_Thirst>=99.f) return L"Q  급수대 확인";
        }
        return L"E 식수 마시기";
    }
    const auto target=FindInteriorEntrance();
    const auto* door=BuildingDoors::Get(target.model);
    if(door && !door->leaves.empty()) {
        const bool open=IsInteriorDoorOpen(target.facility,target.index);
        const int address=HomeAddress(target);
        if(IsPlayersHome(address))
            return open?L"E 문 닫기 · Shift+E 방문 설정":L"E 문 열기 · Shift+E 방문 설정";
        if(m_Interior.model<0 && HomeResident(address)>=0 && m_GuestHome!=address) return L"E 노크";
        return open?L"E 문 닫기":L"E 문 열기";
    }
    const int resident=FindNearbyResident();
    if(resident>=0) {
        const auto& npc=m_Residents[resident];
        if(focus) *focus={npc.worldX,npc.worldY,8.f};
        return L"E 주민과 대화";
    }
    if(m_Interior.model<0) {
        const int outlet=ReachableOutlet();
        if(outlet>=0) {
            const auto& tile=m_NeighborhoodWater[outlet].access;
            if(focus) *focus={float(tile[0]),float(tile[1]),12.f};
            return L"F 급수전에서 식수 받기";
        }
        if(IsNearEquipmentCache() && !m_Weapons.hasGun) {
            if(focus) *focus={float(m_StartX-2),float(m_StartY),10.f};
            return L"F 보급함에서 장비 받기";
        }
        const int item=FindNearbyItem();
        if(item>=0) {
            if(focus) *focus={m_Loot[item].worldX,m_Loot[item].worldY,10.f};
            return std::wstring(L"F ")+ItemArt::Name(ItemArt::Water+int(m_Loot[item].type))+L" 줍기";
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
    const std::array<int,8> state={{m_Weapons.hasGun,m_Weapons.hasKnife,m_Weapons.ammo,m_Weapons.reserve,m_Weapons.reloading,
        strike?2:warning?1:0,m_Interior.model>=0,m_PlayerFloor}};
    if(!m_EquipmentLabel.empty() && state==m_EquipmentState)
        return m_EquipmentLabel;
    m_EquipmentState=state;
	std::wstring text=m_Weapons.hasGun?L"권총  "+std::to_wstring(m_Weapons.ammo)+L" / "+std::to_wstring(m_Weapons.reserve):(m_Weapons.hasKnife?L"전투 칼":L"맨손");
	if(m_Weapons.reloading) text+=L" · 장전 중";
    if(m_Interior.model>=0) text+=L"  ·  "+std::to_wstring(m_PlayerFloor+1)+L"층";
    if(strike) text+=L"\n공격 임박 · 왼쪽 Ctrl 방어 또는 이탈";
    else if(warning) text+=L"\n경비 구역 · 거리를 벌리세요";
	return m_EquipmentLabel=text;
}

void PrototypeWorld::DismissDialogue()
{
    m_PendingBarter={};
    m_HomeLayoutOpen=false;
    m_ConversingResident=-1;
    m_BagOpen=false;m_FeedbackItem=-1;
	m_InspectionPanel=false;
	m_DialogueRemaining=0.f;
	m_DialogueText.clear();
	m_DialoguePages.clear();
	m_DialoguePage=0;
}
