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

const PrototypeWorld::HomeRoutes& PrototypeWorld::RoutesForHome(int address)
{
    auto result=m_HomeRoutes.try_emplace(address);
    auto& paths=result.first->second;
    if(!result.second) return paths;
    const auto home=HomeEntrance(address);
    const auto* layout=BuildingInterior::Get(home.model);
    if(!layout) return paths;
    std::vector<RoomDecor> decor;
    std::vector<RoomSupply> supplies;
    std::vector<int> fixtures;
    int desk;
    BuildRoom(home,0,address*17,true,false,decor,supplies,fixtures,desk);
    bool bed=false,sofa=false;
    for(const auto& d:decor) if(SupplyMesh::isRest(d.asset)) {
        if(SupplyMesh::kind(d.asset)==SupplyMesh::Sofa) sofa=true;
        else bed=true;
    }
    // One flood from the front landing. The same path is walked in reverse
    // before handing control back to the outdoor route planner.
    constexpr int side=161, origin=side*(side/2)+side/2;
    constexpr float step=.25f;
    const auto entry=layout->entry;
    auto local=[&](int cell) {
        return CameraProjection::Point{entry.x+step*(cell%side-side/2),
            entry.y+1.60f+step*(cell/side-side/2),entry.z};
    };
    auto world=[&](CameraProjection::Point p) {
        const auto q=ModularBuildings::Rotate(p,home.facingX,home.facingY);
        return CameraProjection::Point{home.x+WorldContent::MetresToTiles(q.x),
            home.y+WorldContent::MetresToTiles(q.y),p.z};
    };
    std::vector<int> parent(side*side,-1),queue{origin};
    parent[origin]=origin;
    for(size_t head=0;head<queue.size() && (bed || sofa);++head) {
        const int cell=queue[head];
        const auto p=local(cell),at=world(p);
        for(const auto& d:decor) {
            if(!SupplyMesh::isRest(d.asset)) continue;
            const bool seat=SupplyMesh::kind(d.asset)==SupplyMesh::Sofa;
            if(!(seat?sofa:bed)) continue;
            const float x=std::abs(WorldContent::TilesToMetres(at.x-d.x))-d.w;
            const float y=std::abs(WorldContent::TilesToMetres(at.y-d.y))-d.d;
            if((std::max)(x,y)>.52f || (std::min)(x,y)>0.f || std::abs(at.z-d.z)>.3f) continue;
            auto& path=seat?paths.sofa:paths.bed;
            path.furniture=d;
            for(int k=cell;;k=parent[k]) {
                path.steps.push_back(world(local(k)));
                if(k==origin) break;
            }
            std::reverse(path.steps.begin(),path.steps.end());
            (seat?sofa:bed)=false;
        }
        if(cell%side==0 || cell%side==side-1 || cell/side==0 || cell/side==side-1) continue;
        for(int delta:{1,-1,side,-side}) {
            const int next=cell+delta;
            if(parent[next]>=0) continue;
            parent[next]=cell;
            const auto feet=local(next);
            if(feet.y<entry.y+1.55f || !layout->IsFlatInteriorSpot(feet,0)) continue;
            const auto q=world(feet);
            const bool blocked=std::any_of(decor.begin(),decor.end(),[&](const auto& d){
                return std::abs(WorldContent::TilesToMetres(q.x-d.x))<d.w+.21f &&
                       std::abs(WorldContent::TilesToMetres(q.y-d.y))<d.d+.21f;
            });
            if(!blocked) queue.push_back(next);
        }
    }
    return paths;
}

bool PrototypeWorld::FollowRestRoute(ResidentNpc& npc,const RestRoute& route,bool leaving)
{
    const auto& path=route.steps;
    if(path.empty()) return false;
    // Derive progress from the saved feet rather than persisting a grid cursor.
    int k=0;
    float best=1.e9f;
    for(int i=0;i<int(path.size());++i) {
        const float x=path[i].x-npc.worldX,y=path[i].y-npc.worldY;
        if(x*x+y*y<best) {best=x*x+y*y;k=i;}
    }
    const int last=leaving?0:int(path.size())-1;
    const int dir=leaving?-1:1;
    const float tolerance=WorldContent::MetresToTiles(.055f);
    if(k==last && best<=tolerance*tolerance) {
        npc.goalX=npc.worldX;npc.goalY=npc.worldY;
        return true;
    }
    if(k!=last && (best<=tolerance*tolerance ||
        (npc.worldX-path[k].x)*(path[k+dir].x-path[k].x)+(npc.worldY-path[k].y)*(path[k+dir].y-path[k].y)>0.f)) {
        const auto start=path[k];
        k+=dir;
        while(k!=last && (path[k+dir].x==start.x || path[k+dir].y==start.y)) k+=dir;
    }
    npc.goalX=path[k].x;npc.goalY=path[k].y;
    return false;
}

bool PrototypeWorld::UpdateResidentRest(ResidentNpc& npc)
{
    using R=ResidentRest;
    if(npc.home<0) return false;
    const auto home=ResidentHomeEntrance(npc);
    if(home.model<0) return false;
    const bool inside=HomeAddress(npc.interior)==npc.home && npc.floor==0;
    // A daytime break should not eliminate nightly sleep. Stagger bedtimes
    // using the resident's existing fatigue preference, without new RNG.
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    const float offset=(npc.restThreshold-55.f)/20.f;
    const bool night=hour>=21.5f+offset || hour<5.f+offset;
    const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2;
    const bool urgent=hungry || npc.hydration<35.f;
    const bool bedtime=night && !urgent && npc.jobSite<0 && !npc.waterToCarry;
    // A pending nighttime entry may have been interrupted before the doorstep.
    // Re-evaluate it on waking hours before moving directly toward a distant door.
    if(npc.rest==R::Entering && npc.interior.model<0 && !npc.usesBuildingSurface &&
       (urgent || (!night && npc.fatigue<npc.restThreshold))) {
        npc.rest=R::Awake;
        npc.rethinkAt=0.f;
        npc.workRoute.clear();
    }
    if(npc.rest==R::Awake) {
        if((npc.fatigue<npc.restThreshold && !bedtime) || urgent) return false;
        npc.rest=inside?R::Entering:R::Returning;
    }
    if(npc.rest==R::Returning) {
        if(urgent) {npc.rest=R::Awake;npc.rethinkAt=0.f;return false;}
        if(inside || AtWorkStation(npc,npc.home)) npc.rest=R::Entering;
        else return true;
    }
    const bool lounge=npc.rest==R::ToSofa || npc.rest==R::Sitting || npc.rest==R::LeavingSofa;
    if(npc.rest==R::Sleeping && (urgent || (!night && npc.fatigue<=0.f))) npc.rest=R::LeavingBed;
    if(lounge && npc.rest!=R::LeavingSofa) {
        const auto& shop=m_CityWorkshops[npc.village];
        const bool work=npc.crateOrderPending || (shop.worker>=0 && shop.worker<int(m_Residents.size()) && &npc==&m_Residents[shop.worker] &&
            (shop.oreOrder==OreOrder::Pending || HasResidentPowerOrder(shop.worker)));
        if(urgent || bedtime || work ||
           npc.woundAge>0.f || npc.fatigue>=npc.restThreshold ||
           (npc.rest==R::Sitting && m_WorldSeconds>=npc.rethinkAt)) npc.rest=R::LeavingSofa;
    }
    if(npc.rest==R::LeavingBed || npc.rest==R::LeavingSofa) {
        if(!inside && !npc.usesBuildingSurface) {
            npc.rest=R::Awake;npc.rethinkAt=0.f;npc.workRoute.clear();
            return false;
        }
        if(inside) {
            const auto& routes=RoutesForHome(npc.home);
            const auto& route=lounge?routes.sofa:routes.bed;
            const auto feet=InteriorLocalPosition(home,npc.worldX,npc.worldY,npc.elevation);
            const auto entry=ModularBuildings::MainEntry(home.model).position;
            if(!route.steps.empty() && (feet.y>entry.y+1.66f || std::abs(feet.x-entry.x)>.10f) &&
               !FollowRestRoute(npc,route,true)) return true;
            if(lounge && bedtime && !routes.bed.steps.empty()) {
                npc.rest=R::Entering;
                npc.goalX=npc.worldX;npc.goalY=npc.worldY;
                return true;
            }
        }
        WalkResidentThroughDoor(npc,home,false);
        return true;
    }
    if(!inside) {
        WalkResidentThroughDoor(npc,home,true);
        return true;
    }
    const auto& routes=RoutesForHome(npc.home);
    const auto& route=lounge?routes.sofa:routes.bed;
    if(route.steps.empty()) {
        npc.rest=lounge?R::LeavingSofa:R::LeavingBed;
        return true;
    }
    if(!FollowRestRoute(npc,route,false)) return true;
    if(npc.rest==R::Entering || npc.rest==R::ToSofa) {
        npc.rest=lounge?R::Sitting:R::Sleeping;
        if(lounge) npc.rethinkAt=m_WorldSeconds+45.f;
        else RecordMonitorEvent(npc.village,"resident_rest","주민이 자기 집 침대에서 잠들었습니다.",
            GetWorkSite(npc.home).district);
    }
    return true;
}

int PrototypeWorld::ResidentAffinity(int first,int second) const
{
    const auto known=m_PeerMemories.find({first,second});
    return known==m_PeerMemories.end()?0:known->second.liking;
}

bool PrototypeWorld::HasPersonalBond(const PeerMemory& memory)
{
    // Greetings build familiarity. Trust requires actual exchanges or help.
    const auto& s=memory.social;
    return memory.liking>0 && s.trust>=3 && s.trust>s.grievance &&
        (s.lastTrade>=0.f || s.lastReward>=0.f);
}

bool PrototypeWorld::CanBuyMeal(int requester,int donor) const
{
    const auto& buyer=m_Residents[requester];
    const auto& seller=m_Residents[donor];
    // Water in a distant pantry cannot pay for a meal in the street.
    return buyer.drinkingWater>=2 && buyer.hydration>=35.f &&
           seller.drinkingWater==0 && (seller.homeWater==0 || seller.hydration<35.f) && seller.waterToCarry==0 &&
           seller.hunger<ResidentNpc::MealHunger && ResidentAffinity(donor,requester)>=0 &&
           ResidentAffinity(requester,donor)>=0;
}

// Only surplus carried by two awake residents can change hands in the street.
bool PrototypeWorld::TryClaimDrop(int index)
{
    auto& npc=m_Residents[index];
    if(!CanHost(npc)) return false;
    for(auto it=m_Dropped.begin();it!=m_Dropped.end();++it) {
        const int item=it->item;
        const auto& loc=it->location;
        if(item!=ItemArt::Crop && item!=ItemArt::Ration && item!=ItemArt::Water && item!=ItemArt::Wood &&
           item!=ItemArt::MachinePart && item!=ItemArt::Scrap) continue;
        const float reach=WorldContent::MetresToTiles(1.5f);
        if(std::abs(loc.x-npc.worldX)>reach || std::abs(loc.y-npc.worldY)>reach ||
           std::hypot(loc.x-m_PlayerX,loc.y-m_PlayerY)<WorldContent::MetresToTiles(5.f) ||
           IsPlayersHome(HomeAddress(loc.interior))) continue;
        const int owner=HomeResident(HomeAddress(loc.interior));
        if(owner>=0 && owner!=index) continue;
        const float gap=std::hypot(loc.x-npc.worldX,loc.y-npc.worldY);
        if(gap>reach || !CanReachResident(loc,npc,gap) ||
           ResidentNeed(index,item==ItemArt::Ration?ItemArt::Crop:item)<3) continue;
        int& stock=item==ItemArt::Water?npc.drinkingWater:item==ItemArt::Ration?npc.meals:npc.belongings[item];
        if(stock>=kResidentStorageLimit) continue;
        ++stock;
        m_Dropped.erase(it);
        RecordMonitorEvent(npc.village,"found_supplies",std::string(ResidentGivenName(index))+"이 남겨진 "+SocialItemName(item)+"을 주웠습니다.");
        return true;
    }
    return false;
}

void PrototypeWorld::MeetNeighbor(int first,int second)
{
    for(int actor:{first,second}) {
        const int other=actor==first?second:first;
        const int old=ResidentAffinity(actor,other);
        auto& record=m_PeerMemories[{actor,other}];
        auto& s=record.social;
        if(s.lastTalk>=0.f && m_WorldSeconds-s.lastTalk<DayLighting::SecondsPerDay) continue;
        const bool firstTalk=s.lastTalk<0.f;
        s.lastTalk=m_WorldSeconds;
        auto& speaker=m_Residents[actor];
        if(!speaker.walking && (!speaker.activity || m_WorldSeconds-speaker.activityStart>=1.65f)) {
            speaker.activity=13;
            speaker.activityStart=m_WorldSeconds;
        }
        // Only the original witness can pass on news during an actual meeting.
        if(HasPersonalBond(record)) {
            auto& listener=m_Residents[actor].social;
            for(const auto& e:m_Residents[other].social.history) {
                if(e.event!=SocialEvent::Witness || !e.change || m_WorldSeconds-e.at>=DayLighting::SecondsPerDay) continue;
                const bool known=std::any_of(listener.history.begin(),listener.history.end(),[&](const Encounter& h){
                    return h.at>=e.at && (h.event==SocialEvent::Witness || h.event==SocialEvent::Rumor);
                });
                if(!known) {
                    const int delta=e.change>0?1:-1;
                    listener.reputation=SocialBound(listener.reputation+delta);
                    Remember(listener,SocialEvent::Rumor,e.item,m_WorldSeconds,delta);
                }
                break;
            }
        }
        const bool overdue=s.cropDebt && s.lastGift>=0.f &&
            m_WorldSeconds-s.lastGift>=2.f*DayLighting::SecondsPerDay &&
            m_Residents[other].belongings[ItemArt::Crop]>1;
        const bool dispute=overdue || (old< -30 && m_Residents[actor].generosity<40);
        if(overdue && !s.grievance)
            RecordMonitorEvent(m_Residents[actor].village,"unpaid_crop",
                std::string(ResidentGivenName(actor))+" · "+ResidentGivenName(other)+" 사이에 빌린 작물로 다툼이 생겼습니다.");
        const bool mediate=!overdue && !firstTalk && old<0 && m_Residents[other].generosity>=70;
        const int delta=mediate?2:dispute?-1:0;
        record.liking=SocialBound(old+delta);
        if(dispute && !mediate) s.grievance=SocialBound(s.grievance+1,0);
        else if(mediate) s.grievance=SocialBound(s.grievance-2,0);
        else s.closeness=(std::max)(s.closeness,(std::min)(6,s.closeness+1));
        Remember(s,mediate?SocialEvent::Apology:dispute?SocialEvent::Interrupted:
            firstTalk?SocialEvent::Greeting:SocialEvent::Reunion,-1,m_WorldSeconds,record.liking-old);
        if(mediate && old<0 && record.liking>=0)
            RecordMonitorEvent(m_Residents[actor].village,"neighbor_reunion",
                std::string(ResidentGivenName(actor))+" · "+ResidentGivenName(other)+" 사이의 갈등이 풀렸습니다.");
    }
}

bool PrototypeWorld::TryLocalExchange(int index)
{
    auto& a=m_Residents[index];
    // Passing neighbours only share a few seconds of walking distance.
    const bool shopping=a.market>=0 && a.workDestination==a.market;
    a.nextEncounter=m_WorldSeconds+(shopping?1.f:a.walking?2.f+float(index%3):6.f+float(index%7));
    const auto available=[&](int i) {
        const auto& p=m_Residents[i];
        return CanHost(p) && p.jobSite<0 && p.woundAge<=0.f && i!=m_ConversingResident &&
            i!=m_HomeVisitor.resident && (size_t(i)>=m_ResidentThreats.size() || m_ResidentThreats[i]<0);
    };
    if(!available(index)) return false;
    if(!m_Dropped.empty() && TryClaimDrop(index)) return true;
    const auto offered=[&](const ResidentNpc& giver,const ResidentNpc& receiver,int giverIndex) {
        using namespace ItemArt;
        if(!receiver.drinkingWater && !receiver.waterToCarry && (receiver.hydration<75.f || !receiver.homeWater) &&
           giver.drinkingWater>1 && giver.hydration>=35.f && !giver.waterToCarry) return int(Water);
        if(!receiver.meals && !receiver.belongings[Crop] && giver.hunger<ResidentNpc::MealHunger) {
            // A cooked meal and a crop are both edible reserves.
            if(giver.belongings[Crop]+giver.meals>1)
                return giver.belongings[Crop]?int(Crop):int(Ration);
        }
        for(int item:{MedicalSupplies,Wood,ItemArt::Scrap,MachinePart}) {
            if(receiver.belongings[item] || receiver.homeSupplies[item] || giver.belongings[item]<2) continue;
            if(item==Wood && (receiver.personalCrates || (giver.crateOrderPending && giver.belongings[item]<=kCrateWood))) continue;
            if((item==ItemArt::Scrap || item==MachinePart) && (receiver.personalKnowledge<=0 || HasResidentPowerOrder(giverIndex))) continue;
            return item;
        }
        return -1;
    };
    const auto stock=[](ResidentNpc& p,int item)->int& {
        return item==ItemArt::Water?p.drinkingWater:item==ItemArt::Ration?p.meals:p.belongings[item];
    };
    const float reach=WorldContent::MetresToTiles(3.f);
    for(int j=0;j<int(m_Residents.size());++j) {
        auto& b=m_Residents[j];
        if(index==j || b.village!=a.village || std::abs(a.worldX-b.worldX)>reach ||
           std::abs(a.worldY-b.worldY)>reach || !available(j)) continue;
        auto prior=m_PeerMemories.find({index,j});
        const float distance=std::hypot(a.worldX-b.worldX,a.worldY-b.worldY);
        if(distance>reach) continue;
        const bool talk=index<j && !a.running && !b.running &&
            (prior==m_PeerMemories.end() || prior->second.social.lastTalk<0.f ||
            m_WorldSeconds-prior->second.social.lastTalk>=DayLighting::SecondsPerDay);
        if(talk && CanReachResident({a.worldX,a.worldY,a.elevation,a.floor,
                a.usesBuildingSurface,a.interior},b,distance)) {
            MeetNeighbor(index,j);
            prior=m_PeerMemories.find({index,j});
        }
        const auto reverse=m_PeerMemories.find({j,index});
        // Offer only a spare that is being carried, and only within reach.
        if(m_WorldSeconds>=DayLighting::SecondsPerDay && a.generosity+ResidentAffinity(index,j)>=45 &&
           a.hydration>=50.f && a.drinkingWater>=2 && !a.waterToCarry && b.hydration<35.f &&
           !b.drinkingWater && !b.waterToCarry && !b.homeWater &&
           CanReachResident({a.worldX,a.worldY,a.elevation,a.floor,a.usesBuildingSurface,a.interior},b,distance)) {
            --a.drinkingWater;++b.drinkingWater;
            ShareAidMemory(j,index,ItemArt::Water);
            a.activity=b.activity=15;a.activityStart=b.activityStart=m_WorldSeconds;
            RecordMonitorEvent(a.village,"neighbor_aid",std::string(ResidentGivenName(index))+
                " → "+ResidentGivenName(j)+" · 비상 식수 전달");
            return true;
        }
        if((prior!=m_PeerMemories.end() && prior->second.social.cropDebt) ||
            (reverse!=m_PeerMemories.end() && reverse->second.social.cropDebt)) continue;
        int give=offered(a,b,index),receive=offered(b,a,j);
        if(m_WorldSeconds>=DayLighting::SecondsPerDay*2.f && give!=receive) {
            const auto payment=[&](const ResidentNpc& p,const ResidentNpc& to,int item) {
                if(item!=ItemArt::Water && p.drinkingWater>=2 && !p.waterToCarry &&
                   p.hydration>=50.f && to.drinkingWater==0 && !to.waterToCarry) return int(ItemArt::Water);
                // Food workers normally carry two portions. Keep one and
                // offer the spare only when the other person has fewer meals.
                const int food=p.belongings[ItemArt::Crop]+p.meals;
                const int needed=to.belongings[ItemArt::Crop]+to.meals;
                if(item!=ItemArt::Crop && item!=ItemArt::Ration && food>=2 &&
                   p.hunger<ResidentNpc::MealHunger && needed<2 && !to.pantry)
                    return p.belongings[ItemArt::Crop]?int(ItemArt::Crop):int(ItemArt::Ration);
                return -1;
            };
            if(give<0) give=payment(a,b,receive);
            else if(receive<0) receive=payment(b,a,give);
        }
        if(give<0 || receive<0 || give==receive || ResidentAffinity(index,j)<-20 || ResidentAffinity(j,index)<-20) continue;
        if(!CanReachResident({a.worldX,a.worldY,a.elevation,a.floor,
            a.usesBuildingSurface,a.interior},b,distance)) continue;
        --stock(a,give);++stock(b,give);
        --stock(b,receive);++stock(a,receive);
        RememberExchange(index,j,receive,give);
        RecordMonitorEvent(a.village,"resident_exchange",std::string(ResidentGivenName(index))+" · "+
            ResidentGivenName(j)+"  "+SocialItemName(give)+" ↔ "+SocialItemName(receive));
        return true;
    }
    return false;
}

bool PrototypeWorld::TryBarterReserve(int buyer)
{
    auto& b=m_Residents[buyer];
    // A resident returning with spare water can buy tomorrow's food before
    // becoming hungry. Keep the trip reserve and leave loan repayment first.
    if(b.drinkingWater<2 || b.waterToCarry || b.hydration<35.f || b.meals ||
       b.belongings[ItemArt::Crop] || b.pantry || b.jobSite>=0 ||
       b.machineRecovery>0.f || b.threatWait>0.f || !b.IsAutonomous() ||
       b.rest!=ResidentRest::Awake || b.nextBarterCheck>m_WorldSeconds ||
       (size_t(buyer)<m_ResidentThreats.size() && m_ResidentThreats[buyer]>=0)) return false;
    b.nextBarterCheck=m_WorldSeconds+1.f;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& s=m_Residents[i];
        if(i==buyer || s.village!=b.village || s.jobSite>=0 || s.rest!=ResidentRest::Awake ||
           s.belongings[ItemArt::Crop]<2 || !CanBuyMeal(buyer,i) || !CanShareResidentMeal(buyer,i)) continue;
        const auto past=m_PeerMemories.find({buyer,i});
        if(past!=m_PeerMemories.end() && past->second.social.cropDebt>0) continue;
        --b.drinkingWater; ++s.drinkingWater;
        --s.belongings[ItemArt::Crop]; ++b.belongings[ItemArt::Crop];
        RememberExchange(buyer,i,ItemArt::Crop,ItemArt::Water);
        RecordMonitorEvent(b.village,"resident_reserve_trade","이웃과 여분의 식수와 다음 끼니에 쓸 작물을 교환했습니다.");
        return true;
    }
    return false;
}

bool PrototypeWorld::CanShareResidentMeal(int requester,int donor) const
{
    if(requester==donor) return false;
    const auto& hungry=m_Residents[requester];
    const auto& neighbor=m_Residents[donor];
    if(!neighbor.IsAutonomous() || hungry.village!=neighbor.village || neighbor.rest==ResidentRest::Sleeping ||
       neighbor.machineRecovery>0.f || neighbor.threatWait>0.f ||
       (size_t(donor)<m_ResidentThreats.size() && m_ResidentThreats[donor]>=0) || neighbor.belongings[5]<2) return false;
    const auto lender=m_PeerMemories.find({requester,donor});
    const bool returning=lender!=m_PeerMemories.end() && lender->second.social.cropDebt>0;
    const auto limit=m_PeerMemories.find({donor,requester});
    const bool barter=!returning && CanBuyMeal(requester,donor);
    if(!barter && !returning && limit!=m_PeerMemories.end() && limit->second.social.cropDebt>=3 &&
       hungry.hungryTime<.5f*ResidentNpc::MealHunger) return false;
    const int affinity=ResidentAffinity(donor,requester)+(returning?25:0);
    if(!barter && (affinity<=-25 || affinity+neighbor.generosity<50)) return false;

    const float distance=std::hypot(neighbor.worldX-hungry.worldX,neighbor.worldY-hungry.worldY);
    return distance<=WorldContent::MetresToTiles(3.f) &&
        CanReachResident({hungry.worldX,hungry.worldY,hungry.elevation,hungry.floor,
                          hungry.usesBuildingSurface,hungry.interior},neighbor,distance);
}

bool PrototypeWorld::TryShareResidentMeal(int requester)
{
    auto& hungry=m_Residents[requester];
    if(m_WorldSeconds<hungry.nextFoodRequestAt) return false;
    hungry.nextFoodRequestAt=m_WorldSeconds+5.f;
    int donor=-1, best=-101;
    for(int i=0;i<int(m_Residents.size());++i) {
        if(!CanShareResidentMeal(requester,i)) continue;
        const auto memory=m_PeerMemories.find({requester,i});
        const bool owed=memory!=m_PeerMemories.end() && memory->second.social.cropDebt>0;
        const int affinity=ResidentAffinity(requester,i)+(owed?205:0);
        if(affinity>best) {donor=i;best=affinity;}
    }
    if(donor<0) return false;
    --m_Residents[donor].belongings[5];
    ++hungry.belongings[5];
    const auto owed=m_PeerMemories.find({requester,donor});
    if((owed==m_PeerMemories.end() || !owed->second.social.cropDebt) && CanBuyMeal(requester,donor)) {
        --hungry.drinkingWater;
        ++m_Residents[donor].drinkingWater;
        RememberExchange(requester,donor,ItemArt::Crop,ItemArt::Water);
        RecordMonitorEvent(hungry.village,"resident_meal_trade","주민끼리 식수와 작물을 하나씩 교환했습니다.");
        return true;
    }
    ShareAidMemory(requester,donor,ItemArt::Crop);
    RecordMonitorEvent(hungry.village,"resident_food_shared","주민이 여분 작물을 이웃에게 직접 건넸습니다.",
        MonitoringDistrictAt(hungry.worldX,hungry.worldY,hungry.village));
    return true;
}

void PrototypeWorld::EatResidentMeal(ResidentNpc& npc)
{
    if(npc.mealsToday>=2 || npc.hunger<ResidentNpc::MealHunger) return;
    // Carried rations and edible crops can be eaten wherever the resident is.
    const bool packaged=npc.meals>0;
    if(packaged) --npc.meals;
    else if(npc.belongings[5]>0) --npc.belongings[5];
    else return;
    npc.hunger=npc.hungryTime=0.f;
    npc.activity=14;npc.activityStart=m_WorldSeconds;
    ++npc.mealsToday;
    SpatialSound(GameSound::Cue::Chew,npc.worldX,npc.worldY,2.f);
    RecordMonitorEvent(npc.village,"meal_eaten",packaged?"주민이 휴대 간편식(통조림·빵)으로 한 끼를 먹었습니다.":
        "주민이 소지한 작물로 한 끼를 먹었습니다.",
        MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
}

bool PrototypeWorld::UpdateFoodWork(ResidentNpc& npc)
{
    const int carried=npc.meals+npc.belongings[5];
    constexpr int reserve=2;
    // A positive transfer stores surplus crops at home; a negative one refills the bag.
    const int transfer=carried<reserve ? -(std::min)(reserve-carried,npc.pantry) :
        (std::min)({carried-reserve,npc.belongings[5],npc.personalCrates*12-npc.pantry});
    if(transfer!=0) {
        if(AtWorkStation(npc,npc.home)) {
            npc.pantry+=transfer;
            npc.belongings[5]-=transfer;
        }
        return true;
    }
    if(carried>=reserve) return false;
    if(NextCropAction(npc.cropPlot)==CropAction::Harvest && UpdateResidentFarm(npc)) return true;
    int source=npc.field;
    if(npc.foodSupply>=0) {
        auto& supply=m_Facilities[npc.foodSupply];
        if(AvailableHarvest(supply.stock,ResourceFor(supply.type))>0) source=npc.foodSupply;
    }
    if(source<0 || source>=int(m_Facilities.size())) return false;
    auto& site=m_Facilities[source];
    const auto rule=ResourceFor(site.type);
    // A depleted field must not monopolize the resident's itinerary while a
    // personal plot needs watering. Re-evaluate the stock on every arrival.
    if(rule.item!=ItemArt::Crop || AvailableHarvest(site.stock,rule)<=0) return false;
    if(!AtWorkStation(npc,source)) return true;
    const int amount=AvailableHarvest(site.stock,rule);
    if(amount>0) {
        TakeHarvest(site.stock,rule,amount);
        if(source==npc.foodSupply) npc.meals+=amount; // Packaged bread and tins from the local supply shop.
        else {
            npc.belongings[ItemArt::Crop]+=amount;
            if(npc.role==0 && npc.cropPlot.stage==CropStage::Empty) npc.hasCropSeed=true;
        }
        FinishResidentWork(npc);
        npc.rethinkAt=m_WorldSeconds;
    }
    return true;
}

bool PrototypeWorld::UpdateResidentFarm(ResidentNpc& npc)
{
    if(npc.role!=0 || npc.field<0) return false;
    const auto action=NextCropAction(npc.cropPlot);
    if(action==CropAction::Wait || (action==CropAction::Plant && !npc.hasCropSeed)) return false;
    const auto& site=m_Facilities[npc.field];
    const auto rule=ResourceFor(site.type);
    const bool rainWater=action==CropAction::Water && DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds).rain>=.5f;
    // Keep a serving for the resident and leave any unavailable farm task pending.
    if(action==CropAction::Harvest) {
        if(npc.belongings[ItemArt::Crop]>kResidentStorageLimit-rule.amount) return false;
    } else if(!rainWater && npc.drinkingWater<2) {
        const int refill=(std::min)(2-npc.drinkingWater,npc.homeWater-1);
        if(refill<=0) return false;
        if(AtWorkStation(npc,npc.home)) {
            npc.homeWater-=refill;
            npc.drinkingWater+=refill;
            FinishResidentWork(npc);
        }
        return true;
    }
    if(!AtWorkStation(npc,npc.field)) return true;

    if(action==CropAction::Harvest) {
        npc.belongings[ItemArt::Crop]+=rule.amount;
        npc.hasCropSeed=true;
        npc.cropPlot={};
        RecordMonitorEvent(npc.village,"resident_harvest","주민이 직접 재배한 작물을 수확했습니다.",site.district);
    } else {
        if(action==CropAction::Plant) npc.hasCropSeed=false;
        if(!rainWater) --npc.drinkingWater;
        WaterCropPlot(npc.cropPlot,rule);
        RecordMonitorEvent(npc.village,action==CropAction::Plant?"resident_planted":"resident_watered",
            action==CropAction::Plant?"주민이 개인 종자와 물을 써서 작물을 심었습니다.":rainWater?"주민이 빗물로 밭에 물을 주었습니다.":"주민이 자기 물로 재배지에 물을 주었습니다.",site.district);
    }
    FinishResidentWork(npc);
    return true;
}

int PrototypeWorld::ResidentSupplyAvailable(int address,int item)
{
    if(auto* outlet=WaterOutletAt(address))
        return outlet->placed && item==ItemArt::RawWater?AvailableHarvest(outlet->stock,WaterOutletRule(*outlet)):0;
    if(address<0 || address>=int(m_Facilities.size()+m_Buildings.size())) return 0;
    const auto site=GetWorkSite(address);
    if(ResourceFor(site.type).item!=item) return 0;
    if(item==ItemArt::Wood && (IsPlayersHome(address) || HomeResident(address)>=0 || EstateAddress(address)))
        return 0;
    return AvailableHarvest(site.stock,ResourceFor(site.type));
}

bool PrototypeWorld::FindResidentSupplyRoute(ResidentNpc& npc,int item)
{
    const bool leavingHome=npc.interior.model>=0 || npc.usesBuildingSurface;
    const WalkTile from=leavingHome?GetWorkSite(npc.home).access:ResidentRouteStart(npc);
    std::vector<std::pair<int,int>> candidates;
    const auto consider=[&](int id) {
        if(ResidentSupplyAvailable(id,item)<=0) return;
        const auto access=WorkAccess(id);
        candidates.emplace_back(std::abs(from[0]-access[0])+std::abs(from[1]-access[1]),id);
    };
    if(item==ItemArt::RawWater && npc.waterOutlet>=0) {
        const int district=WaterOutletAt(npc.waterOutlet)->district;
        for(size_t i=0;i<m_NeighborhoodWater.size();++i) {
            if(m_NeighborhoodWater[i].district==district)
                consider(WaterOutletAddress(i));
        }
    } else {
        for(const int id:m_ResidentSupplySites[item]) consider(id);
    }
    std::sort(candidates.begin(),candidates.end());
    const auto* danger=npc.retreatGuard>=0 && !m_Guards[npc.retreatGuard].disabled?
        &m_Guards[npc.retreatGuard]:nullptr;
    std::vector<WalkTile> fallback;
    int fallbackSite=-1;
    const auto select=[&](int id,const std::vector<WalkTile>& route) {
        npc.supplyItem=item;
        npc.supplySite=id;
        if(!leavingHome) {
            npc.workDestination=id;
            npc.workRoute.assign(route.rbegin(),route.rend());
        }
    };
    for(const auto& candidate:candidates) {
        const int id=candidate.second;
        if(item==ItemArt::MedicalSupplies && (candidate.first>45 || !WorkshopSafe(id))) continue;
        const auto end=WorkAccess(id);
        auto route=ResidentWorkPath(npc,from,end);
        if(route.empty() || (item==ItemArt::MedicalSupplies && route.size()>55)) continue;
        if(danger && item==ItemArt::RawWater) {
            const auto p=danger->Position();
            // Compare reachable outlets before crossing a known hazard. Starting
            // inside the affected area should not rule out an escape route.
            const auto exposed=[&](const WalkTile& t){return std::hypot(t[0]-p[0],t[1]-p[1])<=kGuardPursuitLimit;};
            if(std::any_of(route.begin(),route.end(),exposed)) {
                if(fallbackSite<0) {fallbackSite=id;fallback=std::move(route);}
                continue;
            }
        }
        select(id,route);
        return true;
    }
    if(fallbackSite>=0) {
        select(fallbackSite,fallback);
        return true;
    }
    npc.supplyRetryAt[item]=m_WorldSeconds+30.f;
    return false;
}

bool PrototypeWorld::GatherResidentSupply(ResidentNpc& npc,int item)
{
    if(npc.supplyItem!=item || npc.supplySite<0 ||
       ResidentSupplyAvailable(npc.supplySite,item)<=0 ||
       (item==ItemArt::MedicalSupplies && !WorkshopSafe(npc.supplySite))) {
        npc.supplySite=-1;
        npc.supplyItem=-1;
        if(m_WorldSeconds<npc.supplyRetryAt[item] || !FindResidentSupplyRoute(npc,item)) return false;
    }
    const int source=npc.supplySite;
    if(!AtWorkStation(npc,source)) return true;

    int amount,district;
    if(auto* outlet=WaterOutletAt(source)) {
        amount=TakeNeighborhoodWater(*outlet,kResidentStorageLimit-npc.drinkingWater);
        if(amount<=0) return false;
        district=outlet->district;
    } else {
        const auto site=GetWorkSite(source);
        amount=ResidentSupplyAvailable(source,item);
        if(amount<=0) return false;
        TakeHarvest(site.stock,ResourceFor(site.type),amount);
        district=site.district;
    }
    if(item==ItemArt::RawWater) {
        // Both the neighborhood outlet and the treatment facility yield drinkable water.
        npc.drinkingWater+=amount;
        if(npc.hydration<35.f) {
            --npc.drinkingWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        if(npc.waterToCarry==0) {
            const auto home=GetWorkSite(npc.home).access;
            const auto access=WorkAccess(source);
            auto route=ResidentWorkPath(npc,access,home);
            const float use=float(route.size())*kHydrationLoss/kResidentWalkSpeed;
            const float travelWater=(std::max)(0.f,use-(std::max)(0.f,npc.hydration-35.f));
            // Budget water for the return trip and one serving for the home reserve.
            npc.waterToCarry=1+int(std::ceil(travelWater/kWaterRecovery));
        }
        if(npc.drinkingWater>=npc.waterToCarry || ResidentSupplyAvailable(source,item)<=0)
            npc.waterToCarry=0;
    } else {
        npc.belongings[item]+=amount;
        FinishResidentWork(npc);
    }
    RecordMonitorEvent(npc.village,"resident_supply",
        "주민이 "+std::string(item==ItemArt::RawWater?"식수":kResourceNames[item])+"를 확보했습니다.",district);
    return true;
}

// The starting tank is a finite shared source, not a new remote supply site.
bool PrototypeWorld::TryResidentPumpDrink(int index)
{
    if(m_PumpState!=PumpState::Operational || m_WaterServings<=0) return false;
    auto& npc=m_Residents[index];
    if(!npc.IsAutonomous() || npc.rest==ResidentRest::Sleeping || npc.interior.model>=0 || npc.usesBuildingSurface ||
       npc.hydration>=35.f || npc.drinkingWater>0 || npc.waterToCarry>0 ||
       std::hypot(npc.worldX-m_WaterPoint[0],npc.worldY-m_WaterPoint[1])>=1.35f) return false;
    for(int step=1;step<=12;++step) {
        const float t=step/12.f;
        if(!CanWalk(npc.worldX+(m_WaterPoint[0]-npc.worldX)*t,
                    npc.worldY+(m_WaterPoint[1]-npc.worldY)*t)) return false;
    }
    --m_WaterServings;
    npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
    m_LastPumpVisitor=index;
    if(NearWaterPoint()) m_Sounds.emit(GameSound::Cue::Splash);
    m_PumpFlowUntil=m_WorldSeconds+2.f;
    RecordMonitorEvent(npc.village,"resident_supply","주민이 복구된 급수대에서 식수를 마셨습니다.");
    return true;
}

bool PrototypeWorld::UpdateResidentWater(ResidentNpc& npc)
{
    if(npc.home<0) return false;
    if(npc.waterToCarry>0 && npc.supplySite>=0 && npc.supplyItem==ItemArt::RawWater &&
       npc.workDestination==npc.supplySite && ResidentSupplyAvailable(npc.supplySite,ItemArt::RawWater)>0)
        return GatherResidentSupply(npc,ItemArt::RawWater);
    npc.waterToCarry=0;
    if(npc.hydration>=35.f || npc.drinkingWater>0) return false;
    if(npc.homeWater>0) {
        if(AtWorkStation(npc,npc.home)) {
            --npc.homeWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        return true;
    }
    return GatherResidentSupply(npc,ItemArt::RawWater);
}

bool PrototypeWorld::ObtainResidentMaterial(ResidentNpc& npc,int item,int needed)
{
    const int missing=needed-npc.belongings[item];
    if(missing<=0) return false;
    if(TryShareWorkMaterial(int(&npc-m_Residents.data()),item)) return true;
    if(npc.homeSupplies[item]>0) {
        if(AtWorkStation(npc,npc.home)) {
            const int amount=(std::min)(missing,npc.homeSupplies[item]);
            npc.belongings[item]+=amount;
            npc.homeSupplies[item]-=amount;
        }
        return true;
    }
    return GatherResidentSupply(npc,item);
}

bool PrototypeWorld::StoreResidentSurplus(ResidentNpc& npc,bool poweredOrder)
{
    const int keepWood=npc.crateOrderPending?kCrateWood:0;
    const int keepParts=poweredOrder?1:0;
    const int items[]={ItemArt::Wood,ItemArt::Scrap,ItemArt::MachinePart};
    const int keep[]={keepWood,keepParts,keepParts};
    std::array<int,3> move{};
    for(size_t i=0;i<move.size();++i)
        move[i]=(std::min)((std::max)(0,npc.belongings[items[i]]-keep[i]),
            kResidentStorageLimit-npc.homeSupplies[items[i]]);
    const int water=(std::min)(npc.drinkingWater,kResidentStorageLimit-npc.homeWater);
    if(water==0 && std::none_of(move.begin(),move.end(),[](int amount){return amount>0;})) return false;
    if(AtWorkStation(npc,npc.home)) {
        for(size_t i=0;i<move.size();++i) {
            npc.belongings[items[i]]-=move[i];
            npc.homeSupplies[items[i]]+=move[i];
        }
        npc.drinkingWater-=water;
        npc.homeWater+=water;
    }
    return true;
}

void PrototypeWorld::UseCropCrate()
{
    const int index=CurrentWorkSite();
    if(index<0 || !GetWorkSite(index).crateCount) {
        SetDialogue("[작물 상자] 상자가 설치된 공방 입구에서 Shift+J를 누르세요."); return;
    }
    auto site=GetWorkSite(index);
    const bool deposit=m_Resources[5]>0;
    const int amount=deposit?(std::min)(m_Resources[5],site.crateCount*12-site.storedCrops):
        (std::min)(site.storedCrops,120-ResourceLoad());
    if(amount>0) {
        auto& crate=m_CrateAge[index];
        crate.Sync(ItemArt::Crop,site.storedCrops);
        m_Age.Sync(ItemArt::Crop,m_Resources[5]);
        if(deposit) m_Age.Move(ItemArt::Crop,m_Resources[5],amount,&crate);
        else crate.Move(ItemArt::Crop,site.storedCrops,amount,&m_Age);
        if(!deposit && amount==site.storedCrops) m_CrateAge.erase(index);
    }
    site.storedCrops+=deposit?amount:-amount;
    m_Resources[5]+=deposit?-amount:amount;
    SetDialogue("[작물 상자] "+std::to_string(site.crateCount)+"개 · 작물 "+std::to_string(site.storedCrops)+"/"+
        std::to_string(site.crateCount*12)+" · 이번 "+(deposit?"보관 ":"회수 ")+std::to_string(amount)+"개");
}

bool PrototypeWorld::NearWaterPoint() const
{
    if(m_Interior.model>=0) {
        if(m_PlayerFloor!=0 || m_CisternSite<0 || HomeAddress(m_Interior)!=m_CisternSite) return false;
        const auto& furniture=RoomDecorations();
        for(int i=0;i<int(furniture.size());++i)
            if(furniture[i].asset==SupplyMesh::Cistern) return CanReachFurniture(i,1.5f);
        return false;
    }
    return WorldContent::TilesToMetres(hypotf(m_PlayerX-m_WaterPoint[0],m_PlayerY-m_WaterPoint[1]))<=1.5f;
}
