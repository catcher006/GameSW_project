#include "stdafx.h"
#include <tuple>
#include <set>
#include "PrototypeWorld.h"
#include "FacilityArtRules.h"
#include "BuildingModel.h"
#include "BuildingInterior.h"
#include "Renderer.h"
#include "ItemArt.h"
#include "ScreenScale.h"
#include "FacilityCatalog.h"
#include "FacilityBalance.h"
#include "UrbanPlanning.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <climits>
#include <limits>
#include <iostream>
#include <iterator>
#include <queue>
#include "WorldExplorationInternal.h"

// The guard follows the last traversable approach segment and never leaves the supply site.
std::array<float,2> PrototypeWorld::DistrictGuard::Position() const
{
    return {{home[0]+(approach[0]-home[0])*offset,
             home[1]+(approach[1]-home[1])*offset}};
}

int PrototypeWorld::GuardStrip(float x)
{
    return (std::max)(0,(std::min)(kWorldSide/32,(int(std::floor(x))+kWorldExtent)/32));
}

void PrototypeWorld::IndexGuardCandidates()
{
    for(auto& strip:m_GuardCandidates) strip.clear();
    // The widest guard radius is four tiles. Exact range and line of sight remain in consider().
    for(int i=0;i<int(m_Residents.size());++i) {
        if(!m_Residents[i].IsAutonomous()) continue;
        const float x=m_Residents[i].worldX;
        for(int strip=GuardStrip(x-4.f);strip<=GuardStrip(x+4.f);++strip)
            m_GuardCandidates[strip].push_back(i);
    }
}

void PrototypeWorld::DistrictGuard::Lock(float x,float y)
{
    const auto p=Position();
    markX=x;markY=y;locked=true;struck.clear();
    if(Attack()==GuardAttack::Pulse) { markX=p[0];markY=p[1]; }
}

bool PrototypeWorld::DistrictGuard::Covers(float x,float y) const
{
    const auto p=Position();
    if(Attack()!=GuardAttack::Laser)
        return hypotf(x-markX,y-markY)<=(patrol?DropRadius:PulseRadius);
    const float vx=markX-p[0],vy=markY-p[1];
    const float f=fminf(1.f,fmaxf(0.f,((x-p[0])*vx+(y-p[1])*vy)/fmaxf(.000001f,vx*vx+vy*vy)));
    return hypotf(x-p[0]-vx*f,y-p[1]-vy*f)<=BeamWidth;
}

// One locked attack can affect any number of outdoor actors, including late arrivals.
void PrototypeWorld::ResolveGuardArea(DistrictGuard& guard,float elapsed,bool initial)
{
    const float before=DistrictGuard::FlashSeconds-guard.flash;
    const float duration=fminf(guard.flash,elapsed);
    guard.flash=fmaxf(0.f,guard.flash-duration);
    const auto kind=guard.Attack();
    if((kind==GuardAttack::Drop && !initial) ||
       (kind==GuardAttack::Pulse && before>=DistrictGuard::WaveSeconds) ||
       (kind==GuardAttack::Laser && duration<=0.f)) return;
    const auto origin=guard.Position();
    auto contact=[&](int id,float x,float y) {
        if(!guard.Covers(x,y)) return;
        if(kind==GuardAttack::Pulse) {
            const float d=hypotf(x-origin[0],y-origin[1]);
            if(d>guard.WaveRadius(before+duration)+.04f || d+.04f<guard.WaveRadius(before)) return;
            if(std::find(guard.struck.begin(),guard.struck.end(),id)!=guard.struck.end()) return;
        }
        const float dx=x-origin[0],dy=y-origin[1];
        for(int step=1;step<=12;++step)
            if(!CanWalk(origin[0]+dx*step/12.f,origin[1]+dy*step/12.f)) return;
        const bool first=std::find(guard.struck.begin(),guard.struck.end(),id)==guard.struck.end();
        if(first) guard.struck.push_back(id);
        const float damage=kind==GuardAttack::Laser?guard.Damage()*duration/DistrictGuard::FlashSeconds:guard.Damage();
        if(id!=PlayerTarget) {
            ApplyResidentHit(id,damage);
            return;
        }
        if(first) {
            Gesture(kind==GuardAttack::Pulse?PlayerMotion::ElectricHit:kind==GuardAttack::Laser?PlayerMotion::BeamHit:PlayerMotion::HeavyHit);
            m_Sounds.emit(kind==GuardAttack::Pulse?GameSound::Cue::Shock:kind==GuardAttack::Laser?GameSound::Cue::Scorch:GameSound::Cue::Hurt);
            m_InjurySite=1+int((unsigned(guard.district)+unsigned(m_WorldSeconds))%3u);
            m_Wrapped=false;m_WoundRestRemaining=kWoundRestSeconds;
            m_Bleeding=true;m_Sleeping=false;m_WakeAt=0.f;
            CancelCrafting();
        }
        ApplyPlayerDamage(damage);
        if(first && !IsIncapacitated()) SetDialogue("[부상] 출혈이 시작됐습니다. 안전한 곳에서 지혈하세요.");
    };
    if(m_Interior.model<0 && !IsIncapacitated()) contact(PlayerTarget,m_PlayerX,m_PlayerY);
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& npc=m_Residents[i];
        if(npc.IsAutonomous() && npc.interior.model<0) contact(i,npc.worldX,npc.worldY);
    }
}

void PrototypeWorld::FireGuard(DistrictGuard& guard,float overshoot)
{
    guard.flash=DistrictGuard::FlashSeconds;
    guard.state=GuardState::Recovering;
    guard.timer=fmaxf(0.f,2.f-overshoot);
    const auto p=guard.Position();
    if(hypotf(p[0]-m_PlayerX,p[1]-m_PlayerY)<4.f)
        m_Sounds.emit(guard.Attack()==GuardAttack::Laser?GameSound::Cue::Ray:
            guard.Attack()==GuardAttack::Drop?GameSound::Cue::Fall:GameSound::Cue::Wave);
    else if(guard.target>=0) SpatialSound(GameSound::Cue::Distant,p[0],p[1],13.f,m_Interior.model>=0?.31f:.84f);
    ResolveGuardArea(guard,overshoot,true);
}

void PrototypeWorld::UpdateSupplyGuard(DistrictGuard& guard,float dt)
{
    guard.impactRemaining=fmaxf(0.f,guard.impactRemaining-dt);
    if(guard.disabled) {
        guard.collapseRemaining=fmaxf(0.f,guard.collapseRemaining-dt);
        if(guard.respawnAt<0.f) guard.respawnAt=m_WorldSeconds+DayLighting::SecondsPerDay*.5f;
        if(m_WorldSeconds<guard.respawnAt || guard.collapseRemaining>0.f) return;
        const auto wreck=guard.Position();
        const auto nearby=[&](float x,float y) {
            return hypotf(x-guard.home[0],y-guard.home[1])<6.f || hypotf(x-wreck[0],y-wreck[1])<6.f;
        };
        if(nearby(m_PlayerX,m_PlayerY)) return;
        for(const auto& n:m_Residents)
            if(n.IsAutonomous() && hypotf(n.worldX-guard.home[0],n.worldY-guard.home[1])<3.f) return;
        DistrictGuard replacement;
        replacement.actor=guard.actor;
        replacement.home=guard.home;
        replacement.approach=guard.approach;
        replacement.district=guard.district;
        replacement.patrol=guard.patrol;
        guard=std::move(replacement);
        if(auto* actor=m_SceneGraph.FindActor(guard.actor)) actor->SetEnabled(true);
        m_MapDirty=true;
        return;
    }
    if(guard.flash>0.f) ResolveGuardArea(guard,dt,false);
    if(guard.state==GuardState::Windup) {
        if(!guard.locked) {
            // Old saves only recorded the actor id.
            const bool npc=guard.target>=0 && guard.target<int(m_Residents.size());
            guard.Lock(npc?m_Residents[guard.target].worldX:m_PlayerX,npc?m_Residents[guard.target].worldY:m_PlayerY);
            if(guard.patrol) guard.timer=DistrictGuard::ChargeSeconds;
        }
        if(guard.timer>.28f && guard.timer-dt<=.28f && guard.target==PlayerTarget)
            m_Sounds.emit(GameSound::Cue::Scan);
        guard.timer-=dt;
        if(guard.timer>0.f) return;
        const float overshoot=-guard.timer;
        FireGuard(guard,overshoot);
        return;
    }
    if(guard.state==GuardState::Recovering && guard.timer>0.f) {
        guard.timer=fmaxf(0.f,guard.timer-dt);
        return;
    }
    const auto& home=guard.home;
    const auto pos=guard.Position();
    int selected=NoTarget;
    float best=100.f, targetX=0.f, targetY=0.f;
    auto consider=[&](int id,float x,float y) {
        const float ox=guard.patrol?pos[0]:float(home[0]),oy=guard.patrol?pos[1]:float(home[1]);
        const float radius=guard.patrol?4.f:3.f;
        if(std::abs(x-ox)>radius || std::abs(y-oy)>radius || hypotf(x-ox,y-oy)>radius) return;
        const float dx=x-pos[0],dy=y-pos[1],distance=dx*dx+dy*dy;
        if(distance>=best) return;
        for(int i=1;i<=12;++i)
            if(!CanWalk(pos[0]+dx*i/12.f,pos[1]+dy*i/12.f)) return;
        selected=id; best=distance; targetX=x; targetY=y;
    };
    {
        if(m_Interior.model<0 && !IsIncapacitated()) consider(PlayerTarget,m_PlayerX,m_PlayerY);
        for(int i:m_GuardCandidates[GuardStrip(guard.patrol?pos[0]:float(home[0]))]) {
            const auto& npc=m_Residents[i];
            if(npc.IsAutonomous() && npc.interior.model<0 && npc.machineRecovery<=0.f) consider(i,npc.worldX,npc.worldY);
        }
    }
    if(selected==NoTarget) {
        guard.locked=false;
        guard.target=NoTarget;
        guard.state=GuardState::Idle;
        guard.timer=0.f;
        if(guard.patrol) {
            // Survey units pause to scan at regular intervals while idle.
            // Their route, warning time and encounter reach remain unchanged.
            const bool scan=guard.Surveyor() && std::fmod(m_WorldSeconds+float(std::abs(guard.home[0])%8),8.f)<1.25f;
            const float stride=scan?0.f:guard.Surveyor()?.166f:.14f;
            guard.offset=(std::max)(0.f,(std::min)(1.f,guard.offset+(guard.outbound?1.f:-1.f)*dt*stride));
            if(guard.offset<=0.f || guard.offset>=1.f) guard.outbound=guard.offset<=0.f;
        } else guard.offset=fmaxf(0.f,guard.offset-dt*.5f);
        return;
    }
    if(selected!=guard.target) guard.state=GuardState::Idle;
    guard.target=selected;
    const float homeDistance=hypotf(targetX-home[0],targetY-home[1]);
    const float dx=targetX-pos[0],dy=targetY-pos[1];
    guard.timer=fmaxf(0.f,guard.timer-dt);
    if(guard.state==GuardState::Idle || guard.state==GuardState::Warning) {
        const bool detected=guard.state==GuardState::Idle;
        guard.state=GuardState::Pursuit;
        guard.timer=0.f;
        if(detected && hypotf(pos[0]-m_PlayerX,pos[1]-m_PlayerY)<4.5f)
            m_Sounds.emit(!guard.patrol?GameSound::Cue::Alert:guard.Surveyor()?GameSound::Cue::Locate:GameSound::Cue::Sweep);
        if(detected && selected==PlayerTarget) SetDialogue("[경비 로봇] 감지됨");
    }
    if(guard.timer>0.f) return;
    const float reach=guard.Reach();
    const float distance=hypotf(dx,dy);
    if(!guard.patrol && homeDistance>kGuardPursuitLimit) {
        guard.state=GuardState::Warning;
        guard.offset=fmaxf(0.f,guard.offset-dt*.5f);
        return;
    }
    if(distance<=reach) {
        guard.Lock(targetX,targetY);
        FireGuard(guard,dt);
        return;
    }
    guard.state=GuardState::Pursuit;
    const auto& approach=guard.approach;
    const float along=(targetX-home[0])*(approach[0]-home[0])+(targetY-home[1])*(approach[1]-home[1]);
    const float length2=float((approach[0]-home[0])*(approach[0]-home[0])+(approach[1]-home[1])*(approach[1]-home[1]));
    const float target=fmaxf(0.f,fminf(1.f,along/(std::max)(1.f,length2)));
    const float step=dt*.6f/std::sqrt((std::max)(1.f,length2));
    guard.offset+=fmaxf(-step,fminf(step,target-guard.offset));
}

void PrototypeWorld::SelectResidentThreat(size_t guardIndex)
{
    const auto& guard=m_Guards[guardIndex];
    if(guard.disabled || guard.target<0 || guard.state==GuardState::Idle || guard.state==GuardState::Recovering) return;
    const auto& npc=m_Residents[guard.target];
    if(guard.state!=GuardState::Windup) {
        const auto position=guard.Position();
        const float centreX=guard.patrol?position[0]:float(guard.home[0]);
        const float centreY=guard.patrol?position[1]:float(guard.home[1]);
        // Distant detection can keep a narrow passage blocked even as the patrol moves away.
        // The first actionable warning is enough to reroute. React again if the guard can strike.
        if(npc.threatWait<=0.f && npc.retreatGuard==int(guardIndex)) return;
        if(std::hypot(npc.worldX-centreX,npc.worldY-centreY)>kGuardPursuitLimit) return;
    }

    const auto distance=[&](const DistrictGuard& enemy) {
        const auto position=enemy.Position();
        return std::hypot(npc.worldX-position[0],npc.worldY-position[1]);
    };
    int& closest=m_ResidentThreats[guard.target];
    if(closest<0 || distance(guard)<distance(m_Guards[closest])) closest=int(guardIndex);
}

void PrototypeWorld::ChooseResidentRetreat(ResidentNpc& npc,const DistrictGuard& guard)
{
    const auto position=guard.Position();
    const float ox=guard.patrol?position[0]:float(guard.home[0]);
    const float oy=guard.patrol?position[1]:float(guard.home[1]);
    const auto clearance=[&](float x,float y) {return std::hypot(x-ox,y-oy);};
    const float fromGuard=std::hypot(npc.worldX-position[0],npc.worldY-position[1]);
    float best=clearance(npc.worldX,npc.worldY);
    npc.goalX=npc.worldX;
    npc.goalY=npc.worldY;
    constexpr float d=.70710678f;
    const float directions[][2]={{1,0},{0,1},{-1,0},{0,-1},{d,d},{-d,d},{-d,-d},{d,-d}};
    for(const auto& dir:directions) {
        const float x=npc.worldX+dir[0],y=npc.worldY+dir[1];
        const float distance=clearance(x,y);
        if(distance<=best || std::hypot(x-position[0],y-position[1])<fromGuard) continue;
        bool clear=true;
        for(int step=1;step<=25 && clear;++step) {
            const float t=step*.04f;
            const float nextX=npc.worldX+dir[0]*t,nextY=npc.worldY+dir[1]*t;
            clear=CanWalk(nextX,nextY-dir[1]*.04f) && CanWalk(nextX,nextY);
        }
        if(clear) {
            npc.goalX=x;
            npc.goalY=y;
            best=distance;
        }
    }
    npc.rethinkAt=m_WorldSeconds+kGuardWarningSeconds;
}

bool PrototypeWorld::UpdateResidentThreat(ResidentNpc& npc,int guardIndex,float dt)
{
    if(guardIndex>=0 || npc.machineRecovery>0.f) {
        if(npc.threatWait<=0.f) {
            SpatialSound(npc.health<65.f?GameSound::Cue::Cry:GameSound::Cue::Alarmed,npc.worldX,npc.worldY,5.f);
            // Keep the work order and inventory. Rebuild the route and validate the source on return.
            npc.workRoute.clear();
            npc.workDestination=-1;
            npc.supplyItem=-1;
            npc.supplySite=-1;
            npc.waterToCarry=0;
            npc.rethinkAt=m_WorldSeconds;
        }
        npc.threatWait=kGuardWarningSeconds;
        if(npc.machineRecovery>0.f) {
            npc.goalX=npc.worldX;
            npc.goalY=npc.worldY;
            return true;
        }
        npc.rest=ResidentRest::Awake;
        const bool reached=npc.walking && std::hypot(npc.goalX-npc.worldX,npc.goalY-npc.worldY)<.003f;
        if(npc.retreatGuard!=guardIndex || reached || m_WorldSeconds>=npc.rethinkAt) {
            ChooseResidentRetreat(npc,m_Guards[guardIndex]);
            npc.retreatGuard=guardIndex;
        }
        return true;
    }
    if(npc.threatWait<=0.f) return false;
    npc.threatWait=fmaxf(0.f,npc.threatWait-dt);
    if(npc.threatWait>0.f) return true;

    npc.goalX=npc.worldX;
    npc.goalY=npc.worldY;
    npc.rethinkAt=m_WorldSeconds;
    return false;
}

void PrototypeWorld::BlockSupplyGuard()
{
    for(auto& guard:m_Guards) {
        if(guard.target!=PlayerTarget || guard.state!=GuardState::Windup) continue;
        guard.state=GuardState::Recovering;
        Gesture(PlayerMotion::Brace);
        m_Sounds.emit(GameSound::Cue::Deflect);
        guard.timer=5.f;
        SetDialogue("[방어] 공격을 막았습니다. 로봇이 멈춘 동안 물자를 챙기거나 물러나세요.");
    }
}

void PrototypeWorld::ResidentDefense(int id,float dt)
{
    auto& npc=m_Residents[id];
    auto& w=npc.weapons;
    if(!npc.IsAutonomous() || !w.hasGun || npc.machineRecovery>0 || npc.car>=0 ||
       npc.interior.model>=0 || npc.rest!=ResidentRest::Awake) return;
    if(w.reloading) w.FinishReload(dt);
    if(!w.ammo) {w.StartReload();return;}
    if(!w.CanFire() || m_WorldSeconds-npc.shot.start<.45f) return;
    float nearest=5.f,yaw=0.f;
    for(const auto& guard:m_Guards) {
        if(guard.disabled) continue;
        const auto p=guard.Position();
        const float dx=p[0]-npc.worldX,dy=p[1]-npc.worldY;
        if(fabsf(dx)>=nearest || fabsf(dy)>=nearest) continue;
        const float distance=hypotf(dx,dy);
        if(distance>=nearest) continue;
        nearest=distance;yaw=atan2f(dx,-dy);
    }
    if(nearest>=5.f) return;
    const auto trace=TraceAttack(npc.worldX,npc.worldY,yaw);
    if(trace.guard<0) return;
    npc.shot=trace;
    --w.ammo;
    SpatialSound(GameSound::Cue::Pulse,npc.worldX,npc.worldY,12.f);
    InterruptGuard(trace.guard,22.f,id);
    if(!w.ammo) w.StartReload();
}
