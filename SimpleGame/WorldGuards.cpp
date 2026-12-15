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

void PrototypeWorld::UpdateSupplyGuard(DistrictGuard& guard,float dt)
{
    guard.impactRemaining=fmaxf(0.f,guard.impactRemaining-dt);
    if(guard.disabled) {
        guard.collapseRemaining=fmaxf(0.f,guard.collapseRemaining-dt);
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
    // Commit the warning and strike to one target; losing sight cancels that attack.
    if(guard.state==GuardState::Windup) {
        if(guard.target==PlayerTarget && m_Interior.model<0 && !IsIncapacitated()) consider(PlayerTarget,m_PlayerX,m_PlayerY);
        if(guard.target>=0) {
            const auto& npc=m_Residents[guard.target];
            if(npc.IsAutonomous() && npc.interior.model<0) consider(guard.target,npc.worldX,npc.worldY);
        }
    } else {
        if(m_Interior.model<0 && !IsIncapacitated()) consider(PlayerTarget,m_PlayerX,m_PlayerY);
        for(int i:m_GuardCandidates[GuardStrip(guard.patrol?pos[0]:float(home[0]))]) {
            const auto& npc=m_Residents[i];
            if(npc.IsAutonomous() && npc.interior.model<0 && npc.machineRecovery<=0.f) consider(i,npc.worldX,npc.worldY);
        }
    }
    if(selected==NoTarget) {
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
    if(guard.state==GuardState::Idle) {
        guard.state=GuardState::Warning;
        guard.timer=kGuardWarningSeconds;
        if(selected==PlayerTarget) SetDialogue("[경비 로봇] 감지등이 켜지고 경고음이 울립니다.");
        return;
    }
    if(guard.timer>0.f) return;
    const float reach=.85f;
    const float distance=hypotf(dx,dy);
    if(guard.state==GuardState::Windup) {
        if(distance<=reach) {
            if(selected==PlayerTarget) {
                m_InjurySite=1+int((unsigned(guard.district)+unsigned(m_WorldSeconds))%3u);
                m_Wrapped=false;
                m_WoundRestRemaining=kWoundRestSeconds;
                m_Bleeding=true;
                m_Sleeping=false;m_WakeAt=0.f;
                ApplyPlayerDamage(8.f);
                if(!IsIncapacitated())
                    SetDialogue("[부상] 출혈이 시작됐습니다. 안전한 곳에서 의료 소모품으로 지혈하세요.");
            } else {
                ApplyResidentHit(selected);
            }
        }
        guard.state=GuardState::Recovering;
        guard.timer=2.f;
        return;
    }
    if(!guard.patrol && homeDistance>kGuardPursuitLimit) {
        guard.state=GuardState::Warning;
        guard.offset=fmaxf(0.f,guard.offset-dt*.5f);
        return;
    }
    if(distance<=reach) {
        guard.state=GuardState::Windup;
        guard.timer=1.2f;
        if(selected==PlayerTarget) SetDialogue("[경비 로봇] 작동음이 높아지고 타격 암을 듭니다. 왼쪽 Ctrl로 막거나 Shift와 이동 키로 달려서 거리를 벌리세요.");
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
        Gesture(7);
        guard.timer=5.f;
        SetDialogue("[방어] 공격을 막았습니다. 로봇이 멈춘 동안 물자를 챙기거나 물러나세요.");
    }
}
