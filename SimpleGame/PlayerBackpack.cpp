#include "stdafx.h"
#include "WorldSimulationInternal.h"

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
        const bool gear=remains.weapons.hasGun ||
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
        if(remains.weapons.reserve>0) {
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
        ConsumeFeedback(ItemArt::Water);
        m_Thirst=fminf(100.f,m_Thirst+kWaterRecovery);
        SetDialogue("[식수 탱크] 식수를 마셨습니다. 남은 식수 "+std::to_string(m_WaterServings)+
            "회분. H로 현재 위치를 확인하세요.\n"+PumpNote());
        m_FeedbackItem=ItemArt::Water;
        return;
    }
	if(!StarterItemsVisible()) return;
	if (IsNearEquipmentCache() && (!m_Weapons.hasGun || FindNearbyItem()<0))
	{
		if (!m_Weapons.hasGun)
		{
			m_Weapons.hasGun = true;
			m_Weapons.ammo = PlayerWeapons::MagazineSize;
			m_Weapons.reserve += (std::min)(18, (std::numeric_limits<int>::max)()-m_Weapons.reserve);
			SetDialogue("[개인 장비함] 권총과 탄약을 받았습니다. 우클릭으로 전투 전환 · 좌클릭으로 공격");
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
    ItemSound(item);
}

bool PrototypeWorld::SelectCombat()
{
    if(m_Interior.model>=0 || Riding() || IsIncapacitated() || m_Sleeping || BackpackBusy() ||
       m_MapOpen || m_BagOpen || ResidentMenuOpen() || TransitOpen() || CraftInProgress() ||
       CraftingOpen() || VitalsOpen()) return false;
    if(!m_Weapons.hasGun) return false;
    CancelAim();
    m_InCombat=true;
    if(!m_Weapons.ammo) m_Weapons.StartReload();
    return true;
}

void PrototypeWorld::PointCombat(float x,float y,bool attack)
{
    if(!InCombat()) return;
    if(!m_Weapons.hasGun || CraftingOpen() || VitalsOpen() ||
       Riding() || m_Interior.model>=0 || IsIncapacitated() || m_Sleeping || ResidentMenuOpen() || TransitOpen()) { EndCombat();return; }
    if(!AimAt(x,y,false)) return;
    if(!attack) {
        m_Aiming=m_WorldSeconds-m_Attack.start>.38f && m_Weapons.CanFire();
        return;
    }
    if(!m_Weapons.reloading) {
        if(m_Weapons.ammo || !m_Weapons.reserve) RangedAttack();
        if(!m_Weapons.ammo) m_Weapons.StartReload();
    }
}

bool PrototypeWorld::AimAt(float x,float y,bool held)
{
    m_Aiming=false;
    if(m_Interior.model>=0 || Riding() || IsIncapacitated() || m_Sleeping || BackpackBusy() ||
       m_MapOpen || m_BagOpen || ResidentMenuOpen() || TransitOpen() || CraftInProgress()) return false;
    if(held && !m_Weapons.CanFire()) {
        SetDialogue(m_Weapons.hasGun?"탄약이 부족하거나 장전 중입니다.":"권총이 필요합니다.");
        return false;
    }
    float px,py;
    ActorWorldToScreen(m_PlayerX,m_PlayerY,&px,&py,true);
    const float u=(x-px)/WorldContent::kTileHalfWidthPixels;
    const float v=(y-py-WorldContent::ProjectedHeight(.9f))/WorldContent::kTileHalfHeightPixels;
    if(u*u+v*v<.0001f) return false;
    m_PlayerYaw=PlayerMotion::Heading(u,v);
    m_PlayerFacing=PlayerMotion::Direction(u,v);
    m_Aiming=held;
    return true;
}

PrototypeWorld::AttackTrace PrototypeWorld::TraceAttack() const
{
    return TraceAttack(m_PlayerX,m_PlayerY,m_PlayerYaw);
}

PrototypeWorld::AttackTrace PrototypeWorld::TraceAttack(float originX,float originY,float yaw) const
{
    AttackTrace t;
    t.x=originX;t.y=originY;t.start=m_WorldSeconds;
    t.dx=sinf(yaw);t.dy=-cosf(yaw);
    t.length=15.f;
    constexpr float radius=.23f;
    for(int i=0;i<int(m_Guards.size());++i) {
        if(m_Guards[i].disabled) continue;
        auto p=m_Guards[i].Position();
        const float x=p[0]-t.x,y=p[1]-t.y;
        const float along=x*t.dx+y*t.dy,side=x*t.dy-y*t.dx;
        if(along<0.f) continue;
        if(fabsf(side)>radius) continue;
        const float d=fmaxf(0.f,along-sqrtf(fmaxf(0.f,radius*radius-side*side)));
        if(d<t.length) { t.guard=i;t.length=d; }
    }
    float dx=t.dx*t.length,dy=t.dy*t.length;
    const int steps=int(ceilf(t.length*10.f));
    for(int k=1;k<=steps;++k) {
        const float f=float(k)/steps;
        if(!CanWalk(t.x+dx*f,t.y+dy*f)) {
            t.blocked=true;t.guard=-1;t.length*=float(k-1)/steps;break;
        }
    }
    return t;
}

void PrototypeWorld::RangedAttack()
{
    CancelAim();
    if(m_Interior.model>=0 || Riding() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    if(!m_Weapons.CanFire()) {
        if(m_Weapons.hasGun && !m_Weapons.reloading) m_Sounds.emit(GameSound::Cue::Empty);
        SetDialogue(m_Weapons.hasGun?"탄약이 부족하거나 장전 중입니다.":"권총이 필요합니다.");return;
    }
    if(m_WorldSeconds-m_Attack.start<.25f) return;
    m_Attack=TraceAttack();
    --m_Weapons.ammo;
    m_Sounds.emit(GameSound::Cue::Pulse);
    if(m_Attack.guard>=0) m_Sounds.emit(GameSound::Cue::Impact);
    else if(m_Attack.blocked) m_Sounds.emit(GameSound::Cue::Ricochet);
    Gesture(2);
    if(m_Attack.guard>=0) InterruptGuard(m_Attack.guard,22.f);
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

void PrototypeWorld::InterruptGuard(int index,float power,int attacker)
{
    auto& guard=m_Guards[index];
    if(guard.disabled || power<=0.f) return;
    guard.health=fmaxf(0.f,guard.health-power);
    guard.impactRemaining=.22f;
    if(guard.health<=0.f) {
        const auto p=guard.Position();
        SpatialSound(GameSound::Cue::Breakup,p[0],p[1],10.f);
        guard.respawnAt=m_WorldSeconds+DayLighting::SecondsPerDay*.5f;
        guard.disabled=true;guard.collapseRemaining=1.25f;
        guard.target=NoTarget;guard.state=GuardState::Idle;guard.timer=0.f;
        if(attacker==PlayerTarget) SetDialogue("[경비 기계] 가동 정지 · 전투 해제 후 가까이에서 잔해를 클릭하세요.");
        return;
    }
    guard.target=attacker;
    guard.state=GuardState::Recovering;
    guard.timer=(std::min)(5.f,power*.1f);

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
    m_Sounds.emit(GameSound::Cue::Salvage);
    SetDialogue("[잔해] 고철 1개와 기계 부품 1개를 회수했습니다.");
}
