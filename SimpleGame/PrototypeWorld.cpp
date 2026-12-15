#include "stdafx.h"
#include "WorldSimulationInternal.h"
#include "SupplyMesh.h"
#include "WorldSound.inl"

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
    const float door=DoorPose(m_Interior.facility,m_Interior.index);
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
    UpdateSoundscape(motionDt);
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
    if(hasMovementInput || m_PlayerMoving) {if(m_Sleeping) RestEndSound();m_Sleeping=false;m_WakeAt=0.f;}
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
                if(danger) m_Sounds.emit(GameSound::Cue::Startle);
                RestEndSound();m_Sleeping=false;m_WakeAt=0.f;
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
    if(m_WorldSeconds>=m_NextVacancyCheck) {
        m_NextVacancyCheck=m_WorldSeconds+5.f;
        FillVacancy(false);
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
        using C=GameSound::Cue;
        const auto weather=CurrentWeather();
        const bool run=m_PlayerPoseSpeed>PlayerMotion::WalkSpeed+PlayerMotion::StopSpeed;
        const auto surface=m_Interior.model>=0?(m_PlayerFloor>0?C::UpperFloor:C::Indoor):
            weather.snow>.12f?C::Snow:weather.wetness>.38f?C::WetStep:
            ground==Terrain::Bridge?C::Grate:ground==Terrain::Rubble || ground==Terrain::Mountain?C::Gravel:
            soft && weather.calendar.season==2?C::Leaves:soft?C::Soil:C::Paved;
        m_Sounds.emit(surface);
        if(run) m_Sounds.emit(C::Run);
        if(m_Outfit>=0) m_Sounds.emit(C::Fabric);
        if(BackpackEquipped()) m_Sounds.emit(C::Pack);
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
        ResidentDefense(int(i),motionDt);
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
        const float oldGait=npc.gaitPhase;
        npc.gaitPhase=PlayerMotion::Advance(npc.gaitPhase,moved,motion,motionDt);
        if(walking && int(oldGait*2)!=int(npc.gaitPhase*2) && npc.car<0)
            SpatialSound(GameSound::Cue(int(GameSound::Cue::StepA)+i%3),npc.worldX,npc.worldY,3.5f,
                (npc.running?.86f:.53f)*(HomeAddress(npc.interior)==HomeAddress(m_Interior)?1.f:.2f));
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

    AdvanceReload(deltaTime);
}

void PrototypeWorld::AdvanceReload(float deltaTime)
{
    if(!m_Weapons.reloading) return;
    const float before=m_Weapons.ReloadProgress();
    if(m_Weapons.FinishReload(deltaTime)) m_Sounds.emit(GameSound::Cue::Ready);
    else if(before<.46f && m_Weapons.ReloadProgress()>=.46f) m_Sounds.emit(GameSound::Cue::Charge);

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
    const float doorProgress=inside?DoorPose(origin.interior.facility,origin.interior.index):0.f;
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
    const std::array<int,11> state={{InCombat(),m_Weapons.hasGun,m_Weapons.ammo,m_Weapons.reserve,m_Weapons.reloading,
        strike?2:warning?1:0,m_Interior.model>=0,m_PlayerFloor,m_InjurySite,m_WoundRestRemaining>0.f,m_Wrapped}};
    if(!m_EquipmentLabel.empty() && state==m_EquipmentState)
        return m_EquipmentLabel;
    m_EquipmentState=state;
	std::wstring text=m_Weapons.hasGun?L"권총  "+std::to_wstring(m_Weapons.ammo)+L" / "+std::to_wstring(m_Weapons.reserve):L"맨손";
	if(InCombat()) {
        text+=m_Weapons.reloading?L" · 장전 중":L" · 좌클릭 공격";
    }
    else if(m_Weapons.reloading) text+=L" · 장전 중";
    else if(m_Interior.model<0 && m_Weapons.hasGun) text+=L" · 우클릭 전투";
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
    if(StorageOpen()) m_Sounds.emit(OpenFridge()?GameSound::Cue::FridgeClose:GameSound::Cue::DrawerClose);
    else if(m_BagOpen) m_Sounds.emit(GameSound::Cue::Zip);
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
