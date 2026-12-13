#include "stdafx.h"
#include "FrameProfile.h"
#include "PrototypeWorld.h"
#include "FacilityArtRules.h"
#include "BuildingModel.h"
#include "Renderer.h"
#include "ItemArt.h"
#include "ScreenScale.h"
#include "WorldBackground.h"
#include "BridgeRoad.h"
#include "BuildingInterior.h"
#include "GroundMaterials.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace {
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

void PrototypeWorld::RenderIndex::Build(const std::vector<BuildingParcel>& buildings,const std::vector<RoadPaintSegment>& paint) {
    columns.resize(kWorldSide);
    for(int index=0;index<int(buildings.size());++index) {
        const auto& parcel=buildings[index];
        columns[parcel.x+kWorldExtent].push_back(index);
    }
    // The painted road layout stays fixed after world generation.
    roadOrder.resize(paint.size());
    for(size_t index=0;index<roadOrder.size();++index) roadOrder[index]=index;
    std::sort(roadOrder.begin(),roadOrder.end(),[&paint](size_t a,size_t b) {
        return paint[a].x<paint[b].x;
    });
}

void PrototypeWorld::RenderIndex::SelectBuildings(const std::vector<BuildingParcel>& buildings,int centerX,int centerY,int radius,std::vector<int>& candidates) const {
    candidates.clear();
    if(columns.empty()) {
        for(int index=0;index<int(buildings.size());++index) {
            const auto& parcel=buildings[index];
            if(std::abs(parcel.x-centerX)<=radius && std::abs(parcel.y-centerY)<=radius)
                candidates.push_back(index);
        }
        return;
    }
    const int firstX=(std::max)(-kWorldExtent,centerX-radius);
    const int lastX=(std::min)(kWorldExtent,centerX+radius);
    for(int x=firstX;x<=lastX;++x)
        for(int index:columns[x+kWorldExtent])
            if(std::abs(buildings[index].y-centerY)<=radius) candidates.push_back(index);
    // Stable depth sorts rely on the original parcel order for equal-depth objects.
    std::sort(candidates.begin(),candidates.end());
}

void PrototypeWorld::WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const
{
    const float localX=worldX-m_CameraX,localY=worldY-m_CameraY;
    *screenX=(localX-localY)*(WorldContent::kTileHalfWidthPixels);
    *screenY=((localX+localY)*(WorldContent::kTileHalfHeightPixels)-WorldContent::kCameraGroundOffsetPixels);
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

float PrototypeWorld::BackpackRenderElevation() const {
    if(m_BackpackGround.usesBuildingSurface) return m_BackpackGround.elevation;
    return m_BackgroundPilotEnabled && m_Renderer->HasPhotoAssets()?
        AlleyHeightOffsetAt(m_BackpackGround.x,m_BackpackGround.y):0.f;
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
        visibility.cutaway=true;
    }
    visibility.doorProgress=DoorProgress(facility,index);
    return visibility;
}

// Frame the entire active slab in the same isometric coordinates used by
// picking. The street zoom is kept separately and restored on exit.
void PrototypeWorld::FrameInterior()
{
    if(m_Interior.model<0) {
        if(m_Renderer->EndInteriorView() || m_FramedModel>=0) {
            m_CameraX=m_PlayerX;m_CameraY=m_PlayerY;
            m_FramedModel=-1;
            Resize(int(std::lround(m_Renderer->ViewWidth())),int(std::lround(m_Renderer->ViewHeight())));
        }
        return;
    }
    const auto& t=m_Interior;
    const bool changed=m_FramedModel!=t.model || m_FramedFloor!=m_PlayerFloor || m_FramedFacing!=t.facingX*2+t.facingY;
    if(changed) {
        const auto* model=ModularBuildings::Get(t.model);
        if(!model) return;
        ModularBuildings::Bounds floor;
        for(const auto& part:model->parts) {
            if(part.role!=ModularBuildings::Floor || part.roofAttached || part.visualOnly ||
               (std::max)(0,part.floor)!=m_PlayerFloor) continue;
            floor.Add(part.bounds.minimum);floor.Add(part.bounds.maximum);
        }
        if(floor.minimum.x>floor.maximum.x) floor=model->bounds;
        const auto bounds=ModularBuildings::RotateBounds(floor,t.facingX,t.facingY);
        const auto lo=bounds.minimum,hi=bounds.maximum;
        m_FrameX=WorldContent::MetresToTiles((lo.x+hi.x)*.5f);
        m_FrameY=WorldContent::MetresToTiles((lo.y+hi.y)*.5f);
        const float span=WorldContent::MetresToTiles(hi.x-lo.x+hi.y-lo.y);
        m_FrameWidth=span*WorldContent::kTileHalfWidthPixels+32.f;
        m_FrameHeight=span*WorldContent::kTileHalfHeightPixels+WorldContent::ProjectedHeight(hi.z-lo.z+3.f);
        m_FrameRise=WorldContent::ProjectedHeight((hi.z+lo.z)*.5f+1.f)-WorldContent::kCameraGroundOffsetPixels;
        m_FramedModel=t.model;m_FramedFloor=m_PlayerFloor;m_FramedFacing=t.facingX*2+t.facingY;
    }
    const bool follow=m_Renderer->SetInteriorView(m_FrameWidth,m_FrameHeight,changed);
    const float shift=m_FrameRise/(2.f*WorldContent::kTileHalfHeightPixels);
    m_CameraX=t.x+m_FrameX+shift;m_CameraY=t.y+m_FrameY+shift;
    if(follow) {
        const float rise=WorldContent::ProjectedHeight(m_PlayerElevation)/(2.f*WorldContent::kTileHalfHeightPixels);
        m_CameraX=m_PlayerX+rise;m_CameraY=m_PlayerY+rise;
    }
    const int width=int(std::lround(m_Renderer->ViewWidth())),height=int(std::lround(m_Renderer->ViewHeight()));
    Resize(width,height);
}

void PrototypeWorld::Render(float elapsedSeconds,RenderStageProfile* profile)
{
    using Clock=std::chrono::steady_clock;
    const auto started=profile?Clock::now():Clock::time_point{};
    FrameInterior();
    if(m_BlendStart>=0.f) {
        const float dt=(m_WorldSeconds-m_BlendStart)/.24f;
        if(dt>=0.f && dt<1.f) {
            const float t=dt*dt*(3.f-2.f*dt);
            if(m_Interior.model<0) {m_CameraX=m_PlayerX;m_CameraY=m_PlayerY;}
            m_CameraX=m_FromX+(m_CameraX-m_FromX)*t;
            m_CameraY=m_FromY+(m_CameraY-m_FromY)*t;
            m_Renderer->BlendViewZoom(m_FromZoom,t);
        } else m_BlendStart=-1.f;
        Resize(int(std::lround(m_Renderer->ViewWidth())),int(std::lround(m_Renderer->ViewHeight())));
    }
    const bool indoors=m_Interior.model>=0;
    m_Renderer->SetTerrainCamera(m_CameraX,m_CameraY,WorldContent::kTileHalfHeightPixels);
    const float entryDistance=m_PlayerMotion==PlayerMotion::Run?.18f:.12f;
    const float entryBlend=(std::min)(1.f,m_PlayerEntryDistance/entryDistance);
    const float playerPhase=m_PlayerMotion==PlayerMotion::Idle?m_PlayerIdlePhase:m_PlayerGaitPhase;
    m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,playerPhase,entryBlend);
    m_Renderer->SetWorldLayout(m_Layout);
    m_Renderer->BeginFrame(elapsedSeconds);
    using Pick=Renderer::PickKind;
    const bool interactive=!m_Sleeping && !BackpackBusy() && !IsIncapacitated();
    m_Renderer->BeginPicking(interactive?this:nullptr,HomeAddress(m_Interior),m_PlayerFloor,
        interactive && BackpackWithinReach());
    const auto weather=DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds);
    m_Renderer->SetWorldLight(DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),weather));
    const auto setupDone=profile?Clock::now():started;
    if(m_Renderer->HasPhotoAssets()) {
        if(!m_BackgroundWidth && !indoors)
            PrefetchBuildingModels(int(floorf(m_CameraX)),int(floorf(m_CameraY)),VisibleTileRadius());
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
    constexpr int droppedBackpack=10;
    auto& actors=m_VisibleRenderActors;
    actors.clear();
    actors.reserve(m_Residents.size()+m_Loot.size()+128);
    auto addActor=[&](ActorId id,int kind,int index) {
        if(indoors && kind==2 && m_Residents[index].interior.model>=0) {
            const auto& npc=m_Residents[index];
            if(HomeAddress(npc.interior)!=HomeAddress(m_Interior) || npc.floor!=m_PlayerFloor) return;
        }
        const Actor* actor=m_SceneGraph.FindActor(id);
        if(actor && actor->IsActive())
            actors.push_back({actor->GetWorldX(),actor->GetWorldY(),kind,index,actors.size()});
    };
    if(StarterItemsVisible()) {
        if(!m_Weapons.hasGun) addActor(m_EquipmentCacheActor,0,0);
        for(int index=0;index<int(m_Loot.size());++index)
            if(!m_Loot[index].collected) addActor(m_LootActors[index],1,index);
    }
    m_Occupied.clear();
    for(int index=0;index<int(m_Residents.size());++index) {
        const auto& n=m_Residents[index];
        if(!n.IsAutonomous()) continue;
        if(n.car<0) addActor(m_ResidentActors[index],2,index);
        if(n.interior.model>=0 && n.rest!=ResidentRest::Sleeping) m_Occupied.push_back(HomeAddress(n.interior));
    }
    std::sort(m_Occupied.begin(),m_Occupied.end());
    if(!m_WorldEnded && !Riding()) addActor(m_PlayerActor,4,0);
    constexpr int vehicle=12;
    for(int i=0;i<int(m_Cars.size());++i) {
        const auto& car=m_Cars[i];
        if(std::abs(car.X()-centerX)<=radius && std::abs(car.Y()-centerY)<=radius)
            actors.push_back({car.X(),car.Y(),vehicle,i,actors.size()});
    }
    if(BackpackOnGround() && ((m_BackpackGround.interior.model<0) ||
        (m_Interior.model==m_BackpackGround.interior.model && m_Interior.index==m_BackpackGround.interior.index &&
         m_Interior.facility==m_BackpackGround.interior.facility && m_PlayerFloor==m_BackpackGround.floor))) {
        actors.push_back({m_BackpackGround.x,m_BackpackGround.y,droppedBackpack,0,actors.size()});
    }
    if(abs(m_WaterPoint[0]-centerX)<=radius && abs(m_WaterPoint[1]-centerY)<=radius)
        actors.push_back({float(m_WaterPoint[0]),float(m_WaterPoint[1]),6,0,actors.size()});
    constexpr int neighborhoodTap=11;
    for(int i=0;i<int(m_NeighborhoodWater.size());++i) {
        const auto& outlet=m_NeighborhoodWater[i];
        const auto t=outlet.access;
        if(outlet.placed && abs(t[0]-centerX)<=radius && abs(t[1]-centerY)<=radius)
            actors.push_back({float(t[0]),float(t[1]),neighborhoodTap,i,actors.size()});
    }
    for(int i=0;i<int(m_Guards.size());++i) addActor(m_Guards[i].actor,9,i);
    m_Renderer->ClearActorSightlines();
    const float playerHeight=PlayerRenderElevation();
    const auto& supplies=RoomSupplies();
    const unsigned taken=supplies.empty()?0:TakenSupplies();
    const auto& furnishings=RoomDecorations();
    if(!furnishings.empty() && !m_Renderer->UseCachedRoomMarks(m_WorldSeed,m_DecorKey,m_Interior.model)) {
        std::vector<Renderer::RoomMark> marks;
        marks.reserve(furnishings.size()+supplies.size());
        for(const auto& d:furnishings) {
            const int kind=SupplyMesh::kind(d.asset);
            const int textile=kind==SupplyMesh::HomeBed?1:kind==SupplyMesh::Sofa?2:kind==SupplyMesh::ShoeRack?3:0;
            marks.push_back({WorldContent::TilesToMetres(d.x-m_Interior.x),WorldContent::TilesToMetres(d.y-m_Interior.y),
                d.w,d.d,SupplyMesh::lamp(d.asset),textile,d.z});
        }
        for(const auto& s:supplies) if(s.fixture>=0)
            marks.push_back({WorldContent::TilesToMetres(s.x-m_Interior.x),WorldContent::TilesToMetres(s.y-m_Interior.y),.62f,.39f,0});
        m_Renderer->SetRoomMarks(m_WorldSeed,m_DecorKey,m_Interior.model,marks);
    }
    for(int i=0;i<int(supplies.size());++i) {
        if(taken&(1u<<i)) continue;
        const auto& item=supplies[i];
        const float dx=WorldContent::TilesToMetres(item.x-m_PlayerX);
        const float dy=WorldContent::TilesToMetres(item.y-m_PlayerY);
        if(dx*dx+dy*dy<100.f)
            m_Renderer->AddActorSightline({dx,dy,item.feet.z-playerHeight-1.35f+(item.fixture>=0?SupplyMesh::CounterHeight:0.f)});
    }
    auto elevation=[&](const RenderActor& actor) {
        if(actor.kind==2 && m_Residents[actor.index].usesBuildingSurface) return m_Residents[actor.index].elevation;
        return m_BackgroundPilotEnabled && m_Renderer->HasPhotoAssets()?AlleyHeightOffsetAt(actor.x,actor.y):0.f;
    };
    // Only expose world objects in the current space. Do not reveal stock behind closed doors.
    auto nearbyObject=[&](const MovementLocation& loc) {
        if(loc.floor!=m_PlayerFloor || HomeAddress(loc.interior)!=HomeAddress(m_Interior)) return;
        const float x=WorldContent::TilesToMetres(loc.x-m_PlayerX),y=WorldContent::TilesToMetres(loc.y-m_PlayerY);
        if(x*x+y*y<=64.f) m_Renderer->AddActorSightline({x,y,loc.elevation-playerHeight-1.08f});
    };
    if(BackpackOnGround()) nearbyObject(m_BackpackGround);
    for(const auto& item:m_Dropped) nearbyObject(item.location);
    for(const auto& body:m_Remains) nearbyObject(body.bag);
    // Limit the full player rig and its sun pass at crowded sites. Reserve
    // priority for a conversation partner before ranking visible neighbours.
    const float detailRadius=WorldContent::MetresToTiles(m_Renderer->ViewZoom()>=1.6f?6.f:3.f);
    std::array<std::pair<float,int>,4> closeResidents;
    closeResidents.fill({detailRadius*detailRadius,-1});
    for(const auto& actor:actors) {
        const bool tap=actor.kind==neighborhoodTap || actor.kind==6;
        const bool loose=actor.kind==0 || actor.kind==1;
        if(tap || loose) {
            if(m_Interior.model>=0) continue;
            const float dx=WorldContent::TilesToMetres(actor.x-m_PlayerX);
            const float dy=WorldContent::TilesToMetres(actor.y-m_PlayerY);
            const float distance=tap?24.f:10.f;
            if(dx*dx+dy*dy<=distance*distance)
                m_Renderer->AddActorSightline({dx,dy,(tap?1.08f:.32f)-1.35f-playerHeight});
            continue;
        }
        if(actor.kind!=2 && actor.kind!=9) continue;
        float sx,sy; WorldToScreen(actor.x,actor.y,&sx,&sy);
        if(std::abs(sx)>m_WindowWidth*.5f+kActorMargins[0] || std::abs(sy)>m_WindowHeight*.5f+kActorMargins[2]) continue;
        if(actor.kind==2) {
            const float dx=actor.x-m_PlayerX,dy=actor.y-m_PlayerY;
            const float distance2=dx*dx+dy*dy;
            if(distance2<detailRadius*detailRadius) {
                auto farthest=std::max_element(closeResidents.begin(),closeResidents.end());
                const float rank=actor.index==m_ConversingResident?-1.f:distance2;
                if(rank<farthest->first) *farthest={rank,actor.index};
            }
        }
        m_Renderer->AddActorSightline({WorldContent::TilesToMetres(actor.x-m_PlayerX),
            WorldContent::TilesToMetres(actor.y-m_PlayerY),elevation(actor)-playerHeight});
    }
    const bool photo=m_Renderer->HasPhotoAssets();
    const bool cacheDecorations=photo && m_BackgroundPreparer!=nullptr;
    if(cacheDecorations && m_TerrainDecorations.empty())
        m_TerrainDecorations.resize(size_t(kWorldSide)*kWorldSide,TerrainDecorationState::Unknown);
    if(cacheDecorations) {
        for(const auto& actor:actors) if(actor.kind==neighborhoodTap || actor.kind==6)
            m_TerrainDecorations[(int(actor.y)+kWorldExtent)*kWorldSide+int(actor.x)+kWorldExtent]=TerrainDecorationState::Absent;
    }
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
    if(photo && abs(centerX-m_StartX)<=radius+10 && abs(centerY-m_StartY)<=radius+10) {
        // Stable, sparse wear around the junction. Avoid doors, lots and bridges.
        for(int ty=m_StartY-10;ty<=m_StartY+10;++ty)
        for(int tx=m_StartX-10;tx<=m_StartX+10;++tx) {
            if(abs(tx)>=kWorldExtent || abs(ty)>=kWorldExtent) continue;
            const int cell=(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent;
            if(m_FacilityFootprints[cell] || m_BuildingFootprints[cell] ||
                m_FacilityAccess[cell] || m_BuildingAccess[cell]) continue;
            const bool verge=m_SidewalkTiles[cell]!=0;
            const bool wall=verge && (m_BuildingFootprints[cell+1] || m_BuildingFootprints[cell+kWorldSide] ||
                m_FacilityFootprints[cell+1] || m_FacilityFootprints[cell+kWorldSide]);
            const float wear=Noise(tx,ty,4921);
            if(wear<(wall?.32f:verge?.68f:.88f) || (!verge && GetTerrain(tx,ty)!=Terrain::Road)) continue;
            float x,y;
            WorldToScreen(float(tx),float(ty),&x,&y);
            if(fabsf(x)>m_WindowWidth*.5f+48 || fabsf(y)>m_WindowHeight*.5f+48) continue;
            const float sign=Noise(tx,ty,4922)>.5f?1.f:-1.f;
            const float slope=Noise(tx,ty,4923)*9.f-4.5f;
            const int count=2+int(Noise(tx,ty,4924)*4);
            x-=sign*count*3.f;
            const float rootX=x,rootY=y;
            for(int i=0;i<count;++i) {
                const float nx=x+sign*(3+8*Noise(tx,ty,4930+i));
                const float ny=y+10*Noise(tx,ty,4940+i)-5+slope;
                m_Renderer->DrawLine(x,y,nx,ny,1.2f,.09f,.09f,.08f,.52f);
                if(i==1) m_Renderer->DrawLine(x,y,x+sign*9,y-slope*2-3,1,.10f,.10f,.09f,.41f);
                m_Renderer->DrawDiamond(nx+2,ny-2,3.f+i,1.5f+i*.4f,.53f,.50f,.43f,.49f);
                x=nx;y=ny;
            }
            if(verge || wear>.97f) {
                const float size=(verge?21.f:10.f)+Noise(tx,ty,4925)*9.f;
                m_Renderer->DrawGroundShadow(rootX,rootY,size,.27f*size,.76f);
                if(wall || wear>.92f)
                    m_Renderer->DrawSprite(23,0,rootX+sign*6,rootY-1,size*.81f,size*.54f,.77f,1.f,sign>0);
                m_Renderer->DrawSprite(23,wear>.83f?2:1,rootX,rootY-3,size,size*.81f,.89f,1.f,sign<0);
            }
        }
    }
    // Keep the active floor and its occupants together above the outdoor scene.
    auto insideActor=[&](const RenderActor& actor) {
        return actor.kind==0 || actor.kind==1 || actor.kind==4 || (actor.kind==2 && m_Residents[actor.index].interior.model>=0) ||
            (actor.kind==droppedBackpack && m_BackpackGround.interior.model>=0);
    };
    // Preserve equal-depth submission order without allocating a sort buffer.
    std::sort(actors.begin(),actors.end(),[&](const RenderActor& a,const RenderActor& b) {
        if(indoors && insideActor(a)!=insideActor(b)) return insideActor(b);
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
    auto drawOutdoorDiagonal=[&](int diagonal) {
        const int firstX=centerX-radius+(std::max)(diagonal,0);
        const int lastX=centerX+radius+(std::min)(diagonal,0);
        for(int tileX=firstX;tileX<=lastX;++tileX)
        {
            const int tileY=centerY+diagonal-(tileX-centerX);
            if(indoors && tileX==m_Interior.x && tileY==m_Interior.y) continue;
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
                    if(m_Buildings[building].crateCount>0) {
                        const auto access=GetWorkSite(int(m_Facilities.size())+building).access;
                        float crateX,crateY;
                        WorldToScreen(float(access[0]),float(access[1]),&crateX,&crateY);
                        m_Renderer->DrawSupply(ItemArt::Crate,crateX+WorldContent::kPixelsPerMetre*.75f,crateY);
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
    };
    // Finish the street before drawing the cutaway. Keep its color, but discard
    // foreground depth so a neighbouring roof cannot obscure the active room.
    for(int diagonal=radius*2;diagonal>=-radius*2-int(indoors);--diagonal)
    {
        const bool roomPass=diagonal < -radius*2;
        if(roomPass) {
            // Complete the rainy street before the sheltered floor is drawn.
            // Exterior scenery remains visible around the cutaway.
            m_Renderer->DrawRain(weather,m_WorldSeconds);
            m_Renderer->BeginInteriorLayer();
            float sx,sy;
            WorldToScreen(float(m_Interior.x),float(m_Interior.y),&sx,&sy);
            SetSiteLife(HomeAddress(m_Interior));
            m_Renderer->DrawBuildingModel(m_Interior.model,sx,sy,m_Interior.facingX,m_Interior.facingY,
                {WorldContent::TilesToMetres(m_PlayerX-m_Interior.x),WorldContent::TilesToMetres(m_PlayerY-m_Interior.y),
                 1.55f+PlayerRenderElevation()},BuildingVisibility(m_Interior.model,m_Interior.index,m_Interior.facility));
            while(nextActor<actors.size() && !insideActor(actors[nextActor])) ++nextActor;
        } else drawOutdoorDiagonal(diagonal);
        const float farEdge=float(centerX+centerY+diagonal);
        while(nextActor<actors.size() && (roomPass ||
              ((!indoors || !insideActor(actors[nextActor])) && actors[nextActor].x+actors[nextActor].y>farEdge-1.f)))
        {
            const RenderActor& entry=actors[nextActor++];
            if(!roomPass && entry.x+entry.y>farEdge) continue;
            paintAt(entry.x,entry.y,[&](float sx,float sy) {
                if(entry.kind==vehicle) {
                    const auto& car=m_Cars[entry.index];
                    const unsigned pick=car.passenger==EmptyCar?m_Renderer->RegisterPick(Pick::Transit,entry.index,CanBoard(entry.index)):0;
                    // A lane change moves laterally, but the chassis stays parallel to traffic.
                    const auto heading=(TrafficAt(car.tile)&Flow)?LaneHeading(car.tile):car.direction;
                    m_Renderer->DrawTransit(sx,sy,heading[0],heading[1],car.passenger!=EmptyCar,pick);
                } else if(entry.kind==9) {
                    const auto& guard=m_Guards[entry.index];
                    const bool charging=guard.state==GuardState::Windup;
                    const bool alert=charging || guard.state==GuardState::Pursuit || guard.state==GuardState::Warning;
                    const float collapse=guard.disabled?1.f-guard.collapseRemaining/1.25f:0.f;
                    float turn=0.f;
                    if(!guard.disabled && guard.target!=NoTarget &&
                       (guard.target==PlayerTarget || (guard.target>=0 && guard.target<int(m_Residents.size())))) {
                        const float tx=guard.target==PlayerTarget?m_PlayerX:m_Residents[guard.target].worldX;
                        const float ty=guard.target==PlayerTarget?m_PlayerY:m_Residents[guard.target].worldY;
                        const float base=guard.facingRight?.06f:-1.63f;
                        const float delta=std::atan2(tx-entry.x,entry.y-ty)-base;
                        const float aim=guard.state==GuardState::Warning?GuardMesh::ease((kGuardWarningSeconds-guard.timer)*2.f):
                            guard.state==GuardState::Recovering?GuardMesh::ease(guard.timer*2.f):1.f;
                        turn=std::remainder(delta,6.283185f)*aim;
                    }
                    if(guard.Surveyor() && guard.state==GuardState::Idle && !guard.disabled)
                        turn=.61f*std::sin(m_WorldSeconds*1.85f+guard.home[0]);
                    const auto pose=GuardMesh::animate({
                        float(m_WorldSeconds)+entry.index*1.71f,guard.treadPhase,
                        charging?1.f-guard.timer/1.2f:0.f,
                        guard.state==GuardState::Recovering?GuardMesh::unit((guard.timer-1.55f)/.45f):0.f,
                        guard.impactRemaining/.22f,collapse,guard.facingRight,alert,guard.salvaged,turn
                    });
                    unsigned pick=0;
                    if(guard.disabled && guard.collapseRemaining<=0.f && !guard.salvaged)
                        pick=m_Renderer->RegisterPick(Pick::Wreck,entry.index,CanSalvage(entry.index));
                    m_Renderer->DrawGroundShadow(sx,sy,npcHeight*.89f,npcHeight*.44f,.81f);
                    const float z=elevation(entry);
                    m_Renderer->DrawGuard(sx,sy-WorldContent::ProjectedHeight(z),z,guard.patrol,pose,pick,guard.Surveyor());
                    if(pick) m_Renderer->TagLoot(pick,ItemArt::Count,std::hypot(entry.x-m_PlayerX,entry.y-m_PlayerY),
                        sx,sy+WorldContent::ProjectedHeight(.65f));
                } else if(entry.kind==neighborhoodTap) {
                    const auto& outlet=m_NeighborhoodWater[entry.index];
                    auto visualStock=outlet.stock; // Rendering must never renew a shared stock.
                    const bool stocked=AvailableHarvest(visualStock,WaterOutletRule(outlet))>0;
                    m_Renderer->DrawSupply(SupplyMesh::Outlet+int(stocked),sx,sy,0,
                        m_Renderer->RegisterPick(Pick::Outlet,entry.index,ReachableOutlet(entry.index)>=0));
                } else if(entry.kind==6) {
                    const int state=int(m_PumpState)+(m_PumpFlowUntil>m_WorldSeconds?4:0);
                    m_Renderer->DrawSupply(SupplyMesh::Tap+state,sx,sy,0,
                        m_Renderer->RegisterPick(Pick::Water,0,CanClickWater()));
                } else if(entry.kind==terrainDecoration)
                    DrawTerrainDecoration(entry.x,entry.y,sx,sy);
                else if(entry.kind==2) {
                    const auto& npc=m_Residents[entry.index];
                    const unsigned pick=m_Renderer->RegisterPick(Pick::Resident,entry.index,CanClickResident(entry.index));
                    const float z=elevation(entry);
                    if(npc.usesBuildingSurface) sy+=WorldContent::ProjectedHeight(z);
                    const int motion=npc.running?PlayerMotion::Run:npc.walking?PlayerMotion::Walk:PlayerMotion::Idle;
                    const float idle=std::fmod(m_WorldSeconds*.43f+(entry.index%137)*.381966f,1.f);
                    const float phase=npc.walking?npc.gaitPhase:idle;
                    const float blend=npc.walking?(std::min)(1.f,npc.stepDistance/.12f):1.f;
                    bool skinned=false;
                    const bool fullRig=std::any_of(closeResidents.begin(),closeResidents.end(),
                        [&](const auto& who){return who.second==entry.index;});
                    const bool seated=npc.rest==ResidentRest::Sitting;
                    if((seated || npc.rest==ResidentRest::Sleeping) && npc.home>=0 && HomeAddress(npc.interior)==npc.home) {
                        const auto& paths=RoutesForHome(npc.home);
                        const auto& route=seated?paths.sofa:paths.bed;
                        const int variant=(entry.index/3+int(npc.isLegacy))&1;
                        if(!route.steps.empty()) skinned=DrawRestingPerson(route.furniture,4+2*(npc.role%3)+variant,0,pick);
                    }
                    if(!skinned && (fullRig || npcHeight*m_Renderer->ViewZoom()>=19.f)) {
                        BackpackMotion::Visual noPack;
                        noPack.worn=false;
                        const int variant=(entry.index/3+int(npc.isLegacy))&1;
                        const bool working=npc.jobProgress>0.f && !npc.walking &&
                            m_ConversingResident!=entry.index && npc.machineRecovery<=0.f && npc.threatWait<=0.f;
                        const int gesture=npc.jobTask==MakeShaft || npc.jobTask==MakeDrill?3:4;
                        const float action=(m_WorldSeconds-npc.activityStart)/1.65f;
                        const bool active=action>=0.f && action<1.f && npc.activity;
                        const int manner=active?npc.activity:
                            npc.woundAge>0.f?11:working?gesture:
                            npc.mournUntil>m_WorldSeconds?12:m_ConversingResident==entry.index?13:0;
                        m_Renderer->SetGesture(manner,active?action:manner>=11?std::fmod(m_WorldSeconds*.37f+entry.index*.17f,1.f):
                            std::fmod(2.f*npc.jobProgress/kBenchDuration,1.f));
                        m_Renderer->SetClothing(4+2*(npc.role%3)+variant,0,false,pick,!fullRig);
                        skinned=m_Renderer->DrawPlayerModel(sx,sy,z,motion,npc.facing,phase,npc.interior.model<0,
                            PlayerMotion::Idle,idle,blend,noPack);
                        m_Renderer->SetClothing(0,0,false);
                        m_Renderer->SetGesture(0,0.f);
                    }
                    if(!skinned && m_Renderer->HasPlayerAnimation()) {
                        m_Renderer->SetPlayerAnimation(motion,npc.facing,phase,blend);
                        m_Renderer->DrawPlayerShadow(sx,sy,npcHeight,npc.interior.model<0);
                        m_Renderer->SetBatchPick(pick);
                        m_Renderer->DrawPlayerSprite(sx,sy,npcHeight,z,
                            npc.role==1?.92f:.72f,npc.isLegacy?.68f:.90f,npc.role==2?.94f:.70f);
                        m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,playerPhase,entryBlend);
                    } else if(!skinned) {
                        m_Renderer->SetBatchPick(pick);
                        m_Renderer->BeginActorDepth(sy,z,npcHeight);
                        DrawCharacter(sx,sy,npc.isLegacy,npc.walking,false,npc.gaitPhase);
                        m_Renderer->EndActorDepth();
                    }
                    m_Renderer->SetBatchPick(0);
                    if(entry.index==m_LastPumpVisitor && m_PumpFlowUntil>m_WorldSeconds) {
                        const float y=sy+npcHeight+6;
                        m_Renderer->DrawDiamond(sx,y,8,11,.05f,.15f,.18f);
                        m_Renderer->DrawDiamond(sx,y,5,8,.54f,.91f,1.f);
                        m_Renderer->DrawCircle(sx,y-1,2.4f,8,.54f,.91f,1.f);
                    }
                }
                else if(entry.kind==4)
                    DrawCharacter(sx,sy,false,m_PlayerMoving,true);
                else if(entry.kind==droppedBackpack) {
                    const float ground=BackpackRenderElevation();
                    m_Renderer->DrawGroundBackpack(sx,sy+WorldContent::ProjectedHeight(ground),ground,
                        m_BackpackFacing,m_BackpackGround.interior.model<0,m_BackpackAction);
                }
                else DrawLevelObject(entry.kind,entry.index,elapsedSeconds);
            },entry.kind==4 || entry.kind==9 || (entry.kind==2 && !m_Residents[entry.index].usesBuildingSurface),entry.kind==4);
        }
    }
    m_Renderer->ClearActorSightlines();
    for(int i=0;i<int(furnishings.size());++i) {
        const auto& decor=furnishings[i];
        float x,y;
        WorldToScreen(decor.x,decor.y,&x,&y);
        if(std::abs(x)>m_WindowWidth*.5f+24.f ||
           std::abs(y+WorldContent::ProjectedHeight(decor.z))>m_WindowHeight*.5f+36.f) continue;
        const int kind=SupplyMesh::kind(decor.asset);
        const bool work=kind==SupplyMesh::ToolDesk || kind==SupplyMesh::ToolRack;
        const bool usable=work || SupplyMesh::isContainer(decor.asset) || kind==SupplyMesh::SideTable || kind==SupplyMesh::Cistern || kind==SupplyMesh::Kitchen || kind==SupplyMesh::WashBasin ||
            kind==SupplyMesh::ShoeRack || kind==SupplyMesh::Seats || SupplyMesh::isRest(kind) || kind==SupplyMesh::Wardrobe ||
            kind==SupplyMesh::LockerBank || kind==SupplyMesh::FileDrawers || kind==SupplyMesh::Cartons ||
            kind==SupplyMesh::Books || kind==SupplyMesh::ReadingTable || kind==SupplyMesh::Terminal;
        const unsigned pick=usable?m_Renderer->RegisterPick(Pick::Furniture,i,
            CanReachFurniture(i,work?1.8f:1.5f)):0;
        const bool cold=decor.asset==SupplyMesh::Fridge && FridgePowered();
        m_Renderer->DrawSupply(cold?SupplyMesh::FridgeOn:decor.asset,x,y,decor.z,pick);
        if(i==m_ProductionDesk) {
            const int city=WorkshopCityAt(HomeAddress(m_Interior));
            if(city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered) {
                const float y0=y+WorldContent::ProjectedHeight(decor.z+1.08f);
                const float r=WorldContent::kPixelsPerMetre*.18f;
                for(int blade=0;blade<3;++blade) {
                    const float a=blade*2.0944f+m_WorldSeconds*4.f;
                    m_Renderer->DrawLine(x,y0,x+r*cosf(a),y0+r*sinf(a)*.64f,r*.24f,.64f,.71f,.66f);
                }
            }
            for(int item:{ItemArt::Shaft,ItemArt::Drill,ItemArt::MachinePart}) {
                if(!HasBenchOutput(item)) continue;
                const float offset=item==ItemArt::MachinePart?.51f:item==ItemArt::Drill?-.12f:.12f;
                float px,py;
                WorldToScreen(decor.x+WorldContent::MetresToTiles(offset),decor.y-WorldContent::MetresToTiles(.09f),&px,&py);
                const auto id=m_Renderer->RegisterPick(Pick::BenchOutput,item,CanCollectBenchOutput(item));
                m_Renderer->DrawSupply(item,px,py,decor.z+.90f,id);
                if(item!=ItemArt::Shaft) m_Renderer->TagLoot(id,item,std::hypot(decor.x-m_PlayerX,decor.y-m_PlayerY),
                    px,py+WorldContent::ProjectedHeight(decor.z+1.16f));
            }
        }
        if(decor.scatter>=0) {
            WorldToScreen(decor.scatterX,decor.scatterY,&x,&y);
            m_Renderer->DrawSupply(decor.scatter,x,y,decor.z);
        }
    }
    for(int index=0;index<int(m_Remains.size());++index) {
        const auto& body=m_Remains[index];
        auto drawAt=[&](const MovementLocation& loc,int asset,float shift) {
            if(loc.floor!=m_PlayerFloor || HomeAddress(loc.interior)!=HomeAddress(m_Interior)) return;
            float x,y;
            WorldToScreen(loc.x,loc.y,&x,&y);
            if(std::abs(x)>m_WindowWidth*.5f+50.f ||
               std::abs(y+WorldContent::ProjectedHeight(loc.elevation))>m_WindowHeight*.5f+65.f) return;
            if(asset==SupplyMesh::Shroud && body.resident>=0) {
                const auto& n=m_Residents[body.resident];
                const float elapsed=m_WorldSeconds-n.diedAt;
                if(n.diedAt>=0.f && elapsed>=0.f && elapsed<3.f) {
                    BackpackMotion::Visual empty;
                    empty.worn=false;
                    const int variant=(body.resident/3+int(n.isLegacy))&1;
                    m_Renderer->SetClothing(4+2*(n.role%3)+variant,0,false);
                    m_Renderer->SetGesture(10,(std::min)(1.f,elapsed/1.08f));
                    const bool drawn=m_Renderer->DrawPlayerModel(x,y+WorldContent::ProjectedHeight(loc.elevation),
                        loc.elevation,PlayerMotion::Idle,n.facing,0.f,loc.interior.model<0,
                        PlayerMotion::Idle,0.f,1.f,empty);
                    m_Renderer->SetGesture(0,0.f);
                    m_Renderer->SetClothing(0,0,false);
                    if(drawn) return;
                }
            }
            const bool bag=asset==SupplyMesh::PropertyBag;
            const auto id=m_Renderer->RegisterPick(bag?Pick::EstateBag:Pick::Memorial,index,
                bag?FindNearbyRemains(index).bag:CanVisitMemorial(index));
            m_Renderer->DrawSupply(asset,x+shift,y,loc.elevation,id);
        };
        int marker=SupplyMesh::Shroud;
        if(body.resident>=0 && m_Residents[body.resident].interred) {
            const auto terrain=GetTerrain(int(std::lround(body.body.x)),int(std::lround(body.body.y)));
            marker=body.body.interior.model>=0 || terrain==Terrain::Road || terrain==Terrain::Bridge?
                SupplyMesh::Plaque:SupplyMesh::Memorial;
        }
        drawAt(body.body,marker,0.f);
        if(std::any_of(body.items.begin(),body.items.end(),[](int count){return count>0;}))
            drawAt(body.bag,SupplyMesh::PropertyBag,body.body.x==body.bag.x && body.body.y==body.bag.y?
                WorldContent::kPixelsPerMetre*.52f:0.f);
    }
    for(const auto& drop:m_Dropped) {
        const auto& loc=drop.location;
        if(loc.floor!=m_PlayerFloor || HomeAddress(loc.interior)!=HomeAddress(m_Interior)) continue;
        float x,y;
        WorldToScreen(loc.x,loc.y,&x,&y);
        if(std::abs(x)>m_WindowWidth*.5f+24.f ||
           std::abs(y+WorldContent::ProjectedHeight(loc.elevation))>m_WindowHeight*.5f+36.f) continue;
        const auto id=m_Renderer->RegisterPick(Pick::Dropped,drop.id,CanCollectDrop(drop));
        m_Renderer->DrawGroundShadow(x,y+WorldContent::ProjectedHeight(loc.elevation),
            .43f*WorldContent::kPixelsPerMetre,.16f*WorldContent::kPixelsPerMetre,.64f);
        m_Renderer->DrawSupply(drop.item,x,y,loc.elevation,id);
        m_Renderer->TagLoot(id,drop.item,std::hypot(loc.x-m_PlayerX,loc.y-m_PlayerY),x,y+WorldContent::ProjectedHeight(loc.elevation+.2f));
    }
    if(!supplies.empty()) {
        for(int i=0;i<int(supplies.size());++i) {
            const auto& item=supplies[i];
            float x,y;
            WorldToScreen(item.x,item.y,&x,&y);
            if(item.fixture>=0) m_Renderer->DrawSupply(item.fixture,x,y,item.feet.z);
            if(taken&(1u<<i)) continue;
            const float base=item.feet.z+(item.fixture>=0?SupplyMesh::CounterHeight:0.f);
            const auto id=m_Renderer->RegisterPick(Pick::Supply,i,CanClickSupply(i));
            if(item.fixture<0) m_Renderer->DrawGroundShadow(x,y+WorldContent::ProjectedHeight(base),
                .38f*WorldContent::kPixelsPerMetre,.14f*WorldContent::kPixelsPerMetre,.56f);
            m_Renderer->DrawSupply(item.item,x,y,base,id);
            m_Renderer->TagLoot(id,item.item,std::hypot(item.x-m_PlayerX,item.y-m_PlayerY),x,y+WorldContent::ProjectedHeight(base+.2f));

        }
    }
    m_Renderer->EndRoom();
    if(!indoors) m_Renderer->DrawRain(weather,m_WorldSeconds);
    m_Renderer->ResetWorldLight();
    InteractionFocus focus;
    const int closeItem=m_Renderer->NearLootItem();
    m_RenderedPrompt=Riding()?GetInteractionPrompt(&focus):closeItem==ItemArt::Count?L"E  고철 · 기계부품 회수":
        closeItem>=0?std::wstring(L"E  ")+ItemArt::Name(closeItem)+(closeItem==ItemArt::Cache?L" 열기":L" 줍기"):GetInteractionPrompt(&focus);
    if(focus.width>0) {
        float x,y;
        ActorWorldToScreen(focus.x,focus.y,&x,&y,false);
        for(int side:{-1,1}) for(int edge:{-1,1}) {
            const float tip=x+side*focus.width;
            m_Renderer->DrawLine(tip,y,tip-side*5,y+edge*3,3,.05f,.14f,.14f);
            m_Renderer->DrawLine(tip,y,tip-side*5,y+edge*3,1.5f,.53f,1.f,.84f);
        }
    }
    // Small, non-pickable drops make public water legible even through a faded facade.
    if(!indoors) for(const auto& actor:actors) {
        if(actor.kind!=6 && actor.kind!=neighborhoodTap) continue;
        const float dx=actor.x-m_PlayerX,dy=actor.y-m_PlayerY;
        const float radius=WorldContent::MetresToTiles(24.f);
        if(dx*dx+dy*dy>radius*radius) continue;
        bool available=m_WaterServings>0;
        if(actor.kind==neighborhoodTap) {
            const auto& outlet=m_NeighborhoodWater[actor.index];
            auto stock=outlet.stock;
            available=AvailableHarvest(stock,WaterOutletRule(outlet))>0;
        }
        float x,y;WorldToScreen(actor.x,actor.y,&x,&y);
        const float px=1.f/m_Renderer->ViewZoom();
        y+=WorldContent::ProjectedHeight(1.52f)+10.f*px;
        for(int pass=0;pass<2;++pass) {
            const float r=pass?(available?.35f:.58f):.06f,g=pass?(available?.91f:.61f):.14f,b=pass?(available?1.f:.62f):.17f;
            const float size=px*(pass?1.f:1.4f);
            m_Renderer->DrawLine(x,y+5*size,x,y-2*size,2.8f*size,r,g,b);
            m_Renderer->DrawLine(x,y+2*size,x,y-3*size,5.4f*size,r,g,b);
            m_Renderer->DrawLine(x,y,x,y-2*size,7.f*size,r,g,b);
        }
    }
    // Screen-sized guides stay legible when a large factory fits in one view.
    const float pixel=1.f/m_Renderer->ViewZoom();
    if(indoors && !m_WorldEnded && m_Renderer->ViewZoom()<1.9f) {
        float x,y;
        ActorWorldToScreen(m_PlayerX,m_PlayerY,&x,&y,true);
        y+=WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres)+9.f*pixel;
        for(float side:{-1.f,1.f}) {
            m_Renderer->DrawLine(x+side*6*pixel,y+5*pixel,x,y,6*pixel,.04f,.09f,.11f);
            m_Renderer->DrawLine(x+side*6*pixel,y+5*pixel,x,y,3*pixel,1.f,.94f,.74f);
        }
    }
    if(indoors && m_PlayerFloor==0) {
        const auto local=ModularBuildings::MainEntry(m_Interior.model).position;
        const auto door=ModularBuildings::Rotate(local,m_Interior.facingX,m_Interior.facingY);
        WorldToScreen(m_Interior.x+WorldContent::MetresToTiles(door.x),
            m_Interior.y+WorldContent::MetresToTiles(door.y),&doorScreenX,&doorScreenY);
        doorScreenY+=WorldContent::ProjectedHeight(door.z);
        showDoor=true;
    }
    if(showDoor) {
        const float unit=indoors?1.85f*pixel:1.f;
        for(float side:{-1.f,1.f})
            m_Renderer->DrawLine(doorScreenX+side*5*unit,doorScreenY+7*unit,doorScreenX,doorScreenY+2*unit,4*unit,.06f,.12f,.14f);
        for(float side:{-1.f,1.f})
            m_Renderer->DrawLine(doorScreenX+side*5*unit,doorScreenY+7*unit,doorScreenX,doorScreenY+2*unit,2*unit,.56f,.92f,.85f);
    }
    if(m_FlashlightOn && !m_Sleeping && !BackpackBusy()) {
        // Probe at wrist height so shelves below the beam do not occlude it.
        // The indoor obstacle grid includes the current pose of the door.
        const auto hand=m_Renderer->BeamHand();
        const float fx=sinf(m_PlayerYaw),fy=-cosf(m_PlayerYaw);
        const auto* layout=indoors?BuildingInterior::Get(m_Interior.model):nullptr;
        const float door=layout?DoorProgress(m_Interior.facility,m_Interior.index):0.f;
        auto* limits=m_Renderer->BeamLimits();
        for(int i=0;i<=16;++i) {
            const float slope=(i-8)/16.f;
            for(int k=1;k<=50;++k) {
                const float distance=k*.15f;
                const float x=m_PlayerX+WorldContent::MetresToTiles(hand.x+(fx-slope*fy)*distance);
                const float y=m_PlayerY+WorldContent::MetresToTiles(hand.y+(fy+slope*fx)*distance);
                if(layout?layout->BlocksConversation(InteriorLocalPosition(m_Interior,x,y,
                    m_PlayerElevation+hand.z-1.5f),door):!CanWalk(x,y)) {
                    limits[i]=distance;break;
                }
            }
        }
    }
    const auto actorsDone=profile?Clock::now():groundDone;
    m_Renderer->EndFrame();
    if(!indoors) PrefetchBuildingModels(centerX,centerY,radius);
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

void PrototypeWorld::DrawWorldBackground() {
    CameraProjection::Camera camera;camera.pixelsPerMetre=WorldContent::kPixelsPerMetre;
    camera.center={(m_CameraX-m_BackgroundCenterX)*4,(m_CameraY-m_BackgroundCenterY)*4,
        WorldContent::kCameraGroundOffsetPixels/(CameraProjection::Fixed35().up.z*camera.pixelsPerMetre)};
    const bool groundLighting=m_BackgroundPilotEnabled && m_GroundLightingEnabled;
    m_Renderer->DrawWorldBackground(nullptr,camera,DayLighting::WorldHour(m_WorldSeconds),groundLighting,
        DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds));
}

void PrototypeWorld::DrawFacadeShadows() {
    const auto light=DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds));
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
        const float delta=halfWidth/(WorldContent::kTileHalfWidthPixels);
        const float lo=(WorldContent::kCameraGroundOffsetPixels-halfHeight)/(WorldContent::kTileHalfHeightPixels);
        const float hi=(WorldContent::kCameraGroundOffsetPixels+halfHeight)/(WorldContent::kTileHalfHeightPixels);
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
        const auto light=DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds));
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
                const bool negativeSide=(road.crossingDirection>0)==road.alongX;
                const float from=negativeSide?-edge:.13f,to=negativeSide?-.13f:edge;
                if(detailedRoad) {
                    // Twin inset strips and short threshold marks delimit the pedestrian zone.
                    paint(road,-.52f,-.44f,-edge,edge,RoadMark::MineralInlay,alpha);
                    paint(road,.44f,.52f,-edge,edge,RoadMark::MineralInlay,alpha);
                    for(int sign:{-1,1}) for(int bar=0;bar<3;++bar) {
                        const float lateral=sign*(edge-.13f-bar*.19f);
                        paint(road,-.27f,.27f,lateral-.028f,lateral+.028f,RoadMark::MineralInlay,.64f);
                    }
                    const float stop=road.crossingDirection>0?-.89f:.89f;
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
                    paint(road,-0.92f,-0.85f,from,to,RoadMark::WhitePaint,alpha);
                else paint(road,0.85f,0.92f,from,to,RoadMark::WhitePaint,alpha);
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
        if(m_RenderIndex.roadOrder.empty() || m_RenderIndex.roadOrder.size()!=m_RoadPaintSegments.size()) {
            for(const auto& road:m_RoadPaintSegments) drawRoad(road);
        } else {
            auto& nearby=m_RenderIndex.visiblePaint;
            nearby.clear();
            const auto first=std::lower_bound(m_RenderIndex.roadOrder.begin(),m_RenderIndex.roadOrder.end(),-paintRadius,
                [this](size_t index,float edge) {return m_RoadPaintSegments[index].x-m_CameraX<edge;});
            for(auto it=first;it!=m_RenderIndex.roadOrder.end();++it) {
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

void PrototypeWorld::SetSiteLife(int address)
{
    if(address<0 || address>=int(m_Facilities.size()+m_Buildings.size())) {
        m_Renderer->SetSiteLife(0,0,0);return;
    }
    const int city=WorkshopCityAt(address);
    const bool running=city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered;
    const bool restored=running || (address==m_CisternSite && m_PumpState==PumpState::Operational);
    const int count=int(m_Facilities.size());
    const int stage=int(address<count?m_Facilities[address].developmentStage:m_Buildings[address-count].developmentStage);
    const float wear=.52f+.48f*float(((m_WorldSeed+unsigned(address))*2654435761u)>>24)/255.f;
    m_Renderer->SetSiteLife(restored?.08f:wear/(1+stage),
        std::binary_search(m_Occupied.begin(),m_Occupied.end(),address)?1.f:0.f,running?1.f:0.f);
}

void PrototypeWorld::DrawBuilding(int x,int y,float sx,float sy)
{
    const int index=BuildingAt(x,y);
    if(index<0)return;
    const auto& parcel=m_Buildings[index];
    const int model=parcel.model;
    const int address=int(m_Facilities.size())+index;
    SetSiteLife(address);
    m_Renderer->DrawBuildingModel(model,sx,sy,parcel.facingX,parcel.facingY,
        {WorldContent::TilesToMetres(m_PlayerX-x),WorldContent::TilesToMetres(m_PlayerY-y),
         1.55f+PlayerRenderElevation()},BuildingVisibility(model,index,false),
        m_Renderer->RegisterPick(Renderer::PickKind::Door,address,FindInteriorEntrance(false,address).model>=0));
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
bool PrototypeWorld::DrawRestingPerson(const RoomDecor& furniture,int clothing,int injury,unsigned pick)
{
    const int kind=SupplyMesh::kind(furniture.asset);
    const bool sofa=kind==SupplyMesh::Sofa;
    const float z=furniture.z+(kind==SupplyMesh::Bed?.90f:sofa?0.f:.77f);
    float x,y;WorldToScreen(furniture.x,furniture.y,&x,&y);
    BackpackMotion::Visual rest;
    rest.worn=false;
    m_Renderer->SetClothing(clothing,injury,false,pick);
    m_Renderer->SetGesture(sofa?9:8,std::fmod(m_WorldSeconds*.022f,1.f));
    const bool drawn=m_Renderer->DrawPlayerModel(x,y+WorldContent::ProjectedHeight(z),
        z,PlayerMotion::Idle,7,0,false,0,0.f,1.f,rest);
    m_Renderer->SetGesture(0,0.f);
    m_Renderer->SetClothing(0,0,false);
    return drawn;
}

void PrototypeWorld::DrawCharacter(float screenX, float screenY, bool legacy, bool moving, bool player,float gaitPhase)
{
    const float height=WorldContent::kPlayerScreenHeight;
    if(player && m_Sleeping) {
        const auto& items=RoomDecorations();
        int index=m_RestIndex;
        if(index<0 || index>=int(items.size()) || !SupplyMesh::isRest(items[index].asset)) {
            index=NearbyRestFurniture();
            m_RestIndex=index;
        }
        if(index>=0) {
            const auto& bed=items[index];
            const int clothes=m_Outfit==ItemArt::Jacket?1:m_Outfit==ItemArt::Workwear?2:0;
            const bool drawn=DrawRestingPerson(bed,clothes+ClothingFlags(),m_Wrapped?m_InjurySite:0,0);
            if(drawn) return;
        }
    }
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
        const bool hasAction=m_BackpackState==BackpackState::PuttingDown || m_BackpackState==BackpackState::PickingUp;
        const float elevation=PlayerRenderElevation();
        BackpackMotion::Visual backpack;
        backpack.worn=BackpackEquipped();
        backpack.facingOffset=PlayerMotion::ShortestTurn(PlayerMotion::FacingAngle(m_PlayerFacing),m_PlayerYaw);
        if(hasAction && m_BackpackSettle>0.f) {
            backpack.worn=m_BackpackState==BackpackState::PuttingDown;
        } else if(hasAction) {
            backpack.action=m_BackpackAction;
            backpack.landingLift=BackpackRenderElevation()-elevation;
        }
        const auto pose=PlayerMotion::PoseAtSpeed(m_PlayerPoseSpeed);
        const float fromPhase=pose.from==PlayerMotion::Idle?m_PlayerIdlePhase:m_PlayerGaitPhase;
        const float left=m_GestureEnd-m_WorldSeconds;
        const bool hurt=left<=0.f && !hasAction && m_WoundRestRemaining>0.f && !m_Wrapped &&
            m_HandTool<0 && !m_FlashlightOn;
        m_Renderer->SetGesture(hurt?(m_InjurySite==2?16:m_InjurySite==3?17:11):left>0.f?m_Gesture:0,hurt?m_PlayerGaitPhase:1.f-left/.72f);
        const int clothes=m_Outfit==ItemArt::Jacket?1:m_Outfit==ItemArt::Workwear?2:0;
        m_Renderer->SetClothing(clothes+ClothingFlags(),m_Wrapped?m_InjurySite:0,m_FlashlightOn && !m_Sleeping && !hasAction);
        if(!m_Sleeping && !hasAction && !IsIncapacitated()) {
            const int held=left<=0.f?m_HandTool:m_Gesture==3?ItemArt::Pick:m_Gesture==6?ItemArt::Drill:-1;
            m_Renderer->SetHandTool(held);
        }
        if(m_Renderer->DrawPlayerModel(screenX,screenY,elevation,pose.to,
            m_PlayerFacing,m_PlayerGaitPhase,m_Interior.model<0,
            pose.from,fromPhase,pose.weight,backpack)) return;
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
