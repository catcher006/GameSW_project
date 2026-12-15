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

PrototypeWorld::ResourceRule PrototypeWorld::ResourceFor(int type) const
{
    if(type<0 || type>=int(WorldContent::kSiteTypeCount))
        return {-1,0,0,0.f,false};
    const auto& rule=WorldContent::kSiteBalance[type];
    return {rule.ruinResource,rule.ruinStock,rule.pickupAmount,
            float(rule.renewalSeconds),rule.needsTool};
}
int PrototypeWorld::ResourceLoad() const
{
    int total=0;
    for(int count:m_Resources) total+=count;
    return total;
}
std::string PrototypeWorld::ResourceStatus(const HarvestStock& site,const ResourceRule& rule) const
{
    if(rule.item<0) return "\n[채집] 입구에서 회수 가능한 기본 자원이 없다.";
    const bool renewed=rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt;
    const int remaining=renewed?rule.stock:(std::max)(0,rule.stock-site.resourceTaken);
    std::string status="\n[자원] "+std::string(kResourceNames[rule.item])+" "+std::to_string(remaining)+"/"+std::to_string(rule.stock);
    if(remaining==0)
        return status+(rule.renewal>0?" · 재생 대기 "+std::to_string(int(std::ceil((std::max)(0.f,site.resourceReadyAt-m_WorldSeconds))))+"초":" · 고갈, 자동 재생 없음");
    return status+(rule.tool?" · 기본 채굴 도구 필요":" · 맨손 수집 가능")+" · G 채집";
}
int PrototypeWorld::AvailableHarvest(HarvestStock& site,const ResourceRule& rule)
{
    if(rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt) {
        site.resourceTaken=0; site.resourceReadyAt=0.f;site.collected.fill(0);
    }
    return (std::min)(rule.amount,rule.stock-site.resourceTaken);
}

void PrototypeWorld::TakeHarvest(HarvestStock& site,const ResourceRule& rule,int amount)
{
    site.resourceTaken+=amount;
    if(rule.renewal>0 && site.resourceTaken>=rule.stock) site.resourceReadyAt=m_WorldSeconds+rule.renewal;
}

PrototypeWorld::CropAction PrototypeWorld::NextCropAction(const CropPlot& plot) const
{
    if(plot.stage==CropStage::Empty) return CropAction::Plant;
    if(m_WorldSeconds<plot.readyAt) return CropAction::Wait;
    return plot.stage==CropStage::Sprouting?CropAction::Water:CropAction::Harvest;
}

void PrototypeWorld::WaterCropPlot(CropPlot& plot,const ResourceRule& rule)
{
    plot.stage=plot.stage==CropStage::Empty?CropStage::Sprouting:CropStage::Growing;
    // Use the existing field's renewal duration as the total watered growth time.
    plot.readyAt=m_WorldSeconds+rule.renewal*.5f;
}

std::string PrototypeWorld::CropPlotStatus(const CropPlot& plot) const
{
    switch(NextCropAction(plot)) {
    case CropAction::Plant: return "빈 구획 · 종자와 물로 심기";
    case CropAction::Water: return "물 주기 필요";
    case CropAction::Harvest: return "수확 가능";
    case CropAction::Wait:
        return "성장 중 · " + std::to_string(int(std::ceil(plot.readyAt-m_WorldSeconds))) +
            (plot.stage==CropStage::Sprouting?"초 뒤 물 주기":"초 뒤 수확");
    }
    return {};
}

bool PrototypeWorld::TendPlayerCrop()
{
    const int index=FindNearbyFacility();
    if(index<0 || m_Facilities[index].type!=TypeId(FacilityType::CropProduction)) return false;
    auto& site=m_Facilities[index];
    const auto access=WorkAccess(index);
    const float dx=access[0]-m_PlayerX,dy=access[1]-m_PlayerY;
    bool reachable=m_Interior.model<0 && !m_PlayerUsesBuildingSurface &&
        std::hypot(dx,dy)<=WorldContent::MetresToTiles(1.5f);
    for(int step=1;step<=8 && reachable;++step)
        reachable=CanWalk(m_PlayerX+dx*step/8.f,m_PlayerY+dy*step/8.f);
    if(!reachable) {SetDialogue("[개인 재배] 재배 시설 입구로 이동하세요.");return true;}
    if(!site.inspected) {SetDialogue("[개인 재배] 먼저 Q로 재배 시설을 조사하세요.");return true;}

    auto& plot=site.playerCropPlot;
    const auto action=NextCropAction(plot);
    const auto rule=ResourceFor(site.type);
    if(action==CropAction::Wait) {SetDialogue("[개인 재배] "+CropPlotStatus(plot));return true;}
    if(action==CropAction::Water && DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds).rain>=.5f) {
        WaterCropPlot(plot,rule);
        SetDialogue("[빗물 관수] 빗물을 밭으로 흘려보냈습니다. 식수는 그대로입니다. "+CropPlotStatus(plot));
        return true;
    }
    if(action==CropAction::Harvest) {
        if(120-ResourceLoad()<rule.amount+1) {
            SetDialogue("[수확] 작물과 종자를 함께 담을 배낭 공간이 필요합니다.");
            return true;
        }
        m_Resources[ItemArt::Crop]+=rule.amount;
        ++m_Resources[ItemArt::Seed];
        plot={};
        SetDialogue("[수확] 작물 "+std::to_string(rule.amount)+"개와 종자 1개를 배낭에 넣었습니다.");
        m_FeedbackItem=ItemArt::Crop;
        return true;
    }
    if(action==CropAction::Plant && !m_Resources[ItemArt::Seed]) {
        if(site.seedCacheTaken) {SetDialogue("[파종] 종자가 없습니다. 작물 한 개에서 Ctrl+B로 종자를 골라낼 수 있습니다.");return true;}
        if(ResourceLoad()>=120) {SetDialogue("[종자 회수] 배낭이 가득 찼습니다.");return true;}
        site.seedCacheTaken=true;
        ++m_Resources[ItemArt::Seed];
        SetDialogue("[종자 회수] 종자 1개를 챙겼습니다. K로 재배 기록을 학습한 뒤 물과 함께 심으세요.");
        m_FeedbackItem=ItemArt::Seed;
        return true;
    }
    if(action==CropAction::Plant && !site.studied && !m_Knowledge[kSites[site.type].domain]) {
        SetDialogue("[파종] K로 재배 기록을 학습하세요.");
        return true;
    }
    const int water=m_Resources[ItemArt::RawWater]>0?ItemArt::RawWater:ItemArt::Water;
    if(!m_Resources[water]) {SetDialogue("[개인 재배] 원수 또는 식수 1회분이 필요합니다.");return true;}
    if(action==CropAction::Plant) --m_Resources[ItemArt::Seed];
    --m_Resources[water];
    if(water==ItemArt::Water) ++m_Resources[ItemArt::EmptyBottle];
    WaterCropPlot(plot,rule);
    SetDialogue((action==CropAction::Plant?"[파종] 종자 1개를 심고 물을 주었습니다. ":"[물 주기] 물 1회분을 사용했습니다. ")+
        CropPlotStatus(plot));
    return true;
}
namespace {
constexpr int Scrap=2, Ore=3, Electronics=10, MachineParts=11, EnergyCell=16;
}

int PrototypeWorld::PlayerCity() const
{
    if(m_Interior.model>=0) {
        const int district=m_Interior.facility?m_Facilities[m_Interior.index].district:m_Buildings[m_Interior.index].district;
        return MonitoringCityForDistrict(district);
    }
    return MonitoringCityForDistrict(MonitoringDistrictAt(m_PlayerX,m_PlayerY));
}

int PrototypeWorld::WorkshopCityAt(int site) const
{
    if(site>=0)
        for(int city=0;city<int(m_CityWorkshops.size());++city)
            if(m_CityWorkshops[city].site==site) return city;
    return -1;
}

bool PrototypeWorld::HasDrill() const
{
    return m_HasDrill;
}

CameraProjection::Point PrototypeWorld::WorkshopBench(int model)
{
    // The doorstep and the production floor can have different elevations.
    // Use the same supported location for AI, visuals and item picking.
    static thread_local std::array<CameraProjection::Point,ModularBuildings::ModelCount> desks{};
    static thread_local std::array<bool,ModularBuildings::ModelCount> ready{};
    if(model<0 || model>=ModularBuildings::ModelCount) return {};
    if(ready[model]) return desks[model];
    const auto door=ModularBuildings::MainEntry(model).position;
    const auto* layout=BuildingInterior::Get(model);
    const float sign=door.x>0.f?-1.f:1.f;
    if(layout) for(float depth:{2.2f,2.6f,1.8f,3.1f,3.6f,4.2f,5.f,5.7f})
        for(float offset:{1.8f,2.15f,2.5f,2.85f,3.2f}) {
            CameraProjection::Point p={door.x+sign*offset,door.y+depth,door.z};
            float z=0;int floor=0;
            if(!layout->TryMove(p.x,p.y,p.z,z,0.f,&floor) || floor!=0) continue;
            p.z=z;
            if(!layout->IsFlatInteriorSpot(p,0)) continue;
            if(!layout->TryMove(p.x-sign*1.15f,p.y,p.z,z,0.f,&floor) ||
               floor!=0 || std::abs(p.z-z)>.18f) continue;
            ready[model]=true;
            return desks[model]=p;
        }
    return {door.x+sign*1.8f,door.y+2.2f,door.z};
}

bool PrototypeWorld::WorkshopSafe(int site)
{
    const auto access=WorkAccess(site);
    for(const auto& guard:m_Guards) {
        if(guard.disabled) continue;
        const auto p=guard.Position();
        if(std::abs(p[0]-access[0])<=kGuardPursuitLimit &&
           std::hypot(p[0]-access[0],p[1]-access[1])<=kGuardPursuitLimit) return false;
    }
    return true;
}

bool PrototypeWorld::AtProductionBench(ResidentNpc& npc,int site,int task,float dt)
{
    if(site<0 || npc.threatWait>0.f || npc.machineRecovery>0.f || m_WorldSeconds<npc.nextShift) return false;
    const auto target=HomeEntrance(site);
    if(target.model<0 || !ModularBuildings::HasOperableMainDoor(target.model)) return false;
    if(npc.jobSite<0) {
        if((npc.workRoute.empty() || npc.workDestination!=site) && !WorkshopSafe(site)) {
            npc.nextShift=m_WorldSeconds+6.f;
            npc.goalX=npc.worldX; npc.goalY=npc.worldY;
            npc.workRoute.clear();
            return false;
        }
        if(!AtWorkStation(npc,site)) return false;
        if(!WorkshopSafe(site)) {
            npc.workRoute.clear();
            npc.nextShift=m_WorldSeconds+6.f;
            return false;
        }
        if(std::any_of(m_Residents.begin(),m_Residents.end(),[&](const ResidentNpc& other) {
            return other.IsAutonomous() && other.jobSite==site;
        })) {
            npc.rethinkAt=m_WorldSeconds+1.f;
            return false;
        }
        npc.jobSite=site;
        npc.jobTask=task;
        npc.jobProgress=0.f;
        npc.workRoute.clear();
        npc.rethinkAt=m_WorldSeconds;
    }
    if(npc.jobTask!=task || npc.jobSite!=site || npc.floor!=0) return false;
    const auto& door=ModularBuildings::MainEntry(target.model);
    const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
    if(npc.interior.model<0 || local.y<door.position.y+.85f) {
        WalkResidentThroughDoor(npc,target,true);
        return false;
    }
    if(npc.interior.index!=target.index || npc.interior.facility!=target.facility) return false;
    auto bench=WorkshopBench(target.model);
    bench.x+=door.position.x>0.f?1.15f:-1.15f;
    const auto point=ModularBuildings::Rotate(bench,target.facingX,target.facingY);
    npc.goalX=target.x+WorldContent::MetresToTiles(point.x);
    npc.goalY=target.y+WorldContent::MetresToTiles(point.y);
    if(std::hypot(local.x-bench.x,local.y-bench.y)>.09f) return false;
    npc.jobProgress+=dt;
    if(npc.jobProgress<kBenchDuration) return false;
    npc.jobProgress=0.f;
    npc.jobTask=LeavingShop;
    return true;
}

bool PrototypeWorld::LeaveWorkshop(ResidentNpc& npc)
{
    const auto target=HomeEntrance(npc.jobSite);
    npc.jobTask=LeavingShop; npc.jobProgress=0.f;
    if(target.model>=0) {
        // The threshold can be level with the ground while still inside the
        // frontage. Finish the exit before choosing the next street waypoint.
        const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
        const auto door=ModularBuildings::MainEntry(target.model).position;
        const bool clearingDoor=std::abs(local.x-door.x)<1.4f &&
            local.y>door.y-2.4f && local.y<=door.y+.1f;
        if(npc.interior.model>=0 || npc.usesBuildingSurface || clearingDoor) {
            WalkResidentThroughDoor(npc,target,false);
            return true;
        }
    }
    npc.jobSite=-1;
    npc.workDestination=-1;
    npc.workRoute.clear();
    npc.rethinkAt=m_WorldSeconds;
    return false;
}

void PrototypeWorld::AssignCityWorkshops()
{
    for(int city=0;city<int(m_CityWorkshops.size());++city) {
        auto& shop=m_CityWorkshops[city];
        if(city==m_StartCity && m_LocalWorker>=0 && m_LocalWorkshop>=0) {
            shop.site=m_LocalWorkshop; shop.worker=m_LocalWorker;
            continue;
        }
        // Prefer an existing repair workshop with a short, walkable commute.
        // Reuse a local production bench or a supply shop service counter in sparse layouts.
        for(auto type:{FacilityType::FabricationRepairWorkshop,FacilityType::TextileWorkshop,FacilityType::DailySupplyShop}) {
            std::vector<std::tuple<int,int,int>> candidates;
            for(int site=0;site<int(m_Facilities.size()+m_Buildings.size());++site) {
                const auto lot=GetWorkSite(site);
                if(lot.type!=TypeId(type) || MonitoringCityForDistrict(lot.district)!=city) continue;
                for(int i=0;i<int(m_Residents.size());++i) {
                    const auto& npc=m_Residents[i];
                    if(npc.village!=city || npc.home<0) continue;
                    const auto door=GetWorkSite(npc.home).access;
                    candidates.emplace_back(abs(door[0]-lot.access[0])+abs(door[1]-lot.access[1]),site,i);
                }
            }
            std::sort(candidates.begin(),candidates.end());
            for(const auto& candidate:candidates) {
                const int site=std::get<1>(candidate), worker=std::get<2>(candidate);
                const auto home=GetWorkSite(m_Residents[worker].home).access,door=GetWorkSite(site).access;
                if(VillagePath(home,door).empty() && VillagePath(home,door,100).empty()) continue;
                shop.site=site; shop.worker=worker; break;
            }
            if(shop.site>=0) break;
        }
    }
}

std::string PrototypeWorld::PoweredWorkshopNote(int city) const
{
    if(city<0 || m_CityWorkshops[city].site<0) return "도시에서 F1로 현지 공방 주소를 확인하세요.";
    const auto& shop=m_CityWorkshops[city];
    const auto locker=m_PlayerLockers.find(shop.site);
    const int emptyCells=locker==m_PlayerLockers.end()?0:locker->second[ItemArt::EmptyCell];
    const std::string spent=emptyCells>0?" · 내 공방 보관함에 빈 셀 "+std::to_string(emptyCells)+"개":"";
    const std::string refining=shop.oreOrder==OreOrder::Ready?" · Enter 광석 가공품 수령":
        shop.oreOrder==OreOrder::Pending?" · 주민 광석 가공 대기":
        " · B 광석 직접 가공 · Shift+T 주민 가공 의뢰";
    switch(shop.stage) {
    case WorkshopStage::Idle: return "Enter 구동축 제작/장착 · Shift+T 주민에게 조립 의뢰";
    case WorkshopStage::ShaftOrdered: return "구동축 조립 대기 · 동력 지식, 고철 1·기계부품 1 · Enter 직접 제작 가능";
    case WorkshopStage::ShaftReady: return "구동축 준비 · 전자부품 1·충전된 셀 1로 Enter 또는 Shift+T 가동";
    case WorkshopStage::Powered: return "공작기계 가동 중 · Enter 착암기 직접 제작 · 지식과 고철 1·기계부품 1 필요"+refining;
    case WorkshopStage::DrillReady: return "착암기 완성 · Shift+T 착암기 수령"+refining+spent;
    case WorkshopStage::DrillCollected: return "착암기 보유 · 채굴장 Shift+G 암반 채굴"+refining+spent;
    }
    return {};
}

bool PrototypeWorld::CanOperateWorkSite(int site)
{
    if(m_PlayerFloor!=0) return false;
    if(m_Interior.model>=0) return site==HomeAddress(m_Interior);
    if(m_PlayerUsesBuildingSurface) return false;

    const auto access=WorkAccess(site);
    const float dx=access[0]-m_PlayerX,dy=access[1]-m_PlayerY;
    if(std::hypot(dx,dy)>WorldContent::MetresToTiles(1.5f)) return false;
    for(int step=1;step<=8;++step) {
        if(!CanWalk(m_PlayerX+dx*step/8.f,m_PlayerY+dy*step/8.f)) return false;
    }
    return true;
}

bool PrototypeWorld::ActivateWorkshop(CityWorkshop& shop,bool usePlayerShaft)
{
    const auto locker=m_PlayerLockers.find(shop.site);
    const auto partsAvailable=[&](int item) {
        return m_Resources[item]>0 || (locker!=m_PlayerLockers.end() && locker->second[item]>0);
    };
    if(!partsAvailable(Electronics) || !partsAvailable(EnergyCell)) {
        SetDialogue("[동력 공방] 배낭이나 이 공방의 개인 보관함에 전자부품 1개와 충전된 셀 1개가 필요합니다.");
        return false;
    }

    if(usePlayerShaft) --m_Resources[ItemArt::Shaft];
    --(m_Resources[Electronics]>0?m_Resources[Electronics]:locker->second[Electronics]);
    --(m_Resources[EnergyCell]>0?m_Resources[EnergyCell]:locker->second[EnergyCell]);
    shop.stage=WorkshopStage::Powered;
    shop.cellOwner=m_ControlledResident;
    RecordMonitorEvent(WorkshopCityAt(shop.site),"workshop_powered",
        "공방의 동력 공작기계가 가동됐습니다.",GetWorkSite(shop.site).district);
    return true;
}

void PrototypeWorld::FinishWorkshopDrill(CityWorkshop& shop,bool player)
{
    // The stage already records the one installed cell and prevents a second payout.
    shop.stage=player?WorkshopStage::DrillCollected:WorkshopStage::DrillReady;
    if(player) m_HasDrill=true;
    if(shop.cellOwner==m_ControlledResident) ++m_PlayerLockers[shop.site][ItemArt::EmptyCell];
    else {
        const auto owner=std::find_if(m_Remains.begin(),m_Remains.end(),[&](const auto& remains) {
            return remains.resident==shop.cellOwner;
        });
        if(owner!=m_Remains.end()) ++owner->lockers[shop.site][ItemArt::EmptyCell];
    }
}

bool PrototypeWorld::UsePlayerWorkshop()
{
    const int city=WorkshopCityAt(CurrentWorkSite());
    if(city<0) return false;
    auto& shop=m_CityWorkshops[city];
    if(!CanOperateWorkSite(shop.site)) {
        SetDialogue("[동력 공방] 공방 입구나 작업대 앞으로 이동하세요.");
        return true;
    }
    if(shop.oreOrder==OreOrder::Ready) {
        CollectRefinedOre(shop);
        return true;
    }
    if(shop.stage==WorkshopStage::DrillReady) {
        OperatePoweredWorkshop();
        return true;
    }
    if(shop.stage==WorkshopStage::DrillCollected) {
        if(m_Resources[ItemArt::Ore]>0) RefineOreDirectly(shop);
        else SetDialogue("[동력 공방] "+PoweredWorkshopNote(city));
        return true;
    }

    const bool shaft=shop.stage==WorkshopStage::Idle || shop.stage==WorkshopStage::ShaftOrdered;
    if(shop.stage==WorkshopStage::ShaftReady || (shaft && m_Resources[ItemArt::Shaft]>0)) {
        if(ActivateWorkshop(shop,shaft)) {
            SetDialogue("[동력 공방] 구동축과 충전된 셀로 공작기계를 가동했습니다. Enter로 착암기를 제작할 수 있습니다.");
            m_FeedbackItem=ItemArt::Shaft;
        }
        return true;
    }
    if(!shaft && HasDrill()) {
        if(m_Resources[ItemArt::Ore]>0) RefineOreDirectly(shop);
        else SetDialogue("[동력 공방] "+PoweredWorkshopNote(city));
        return true;
    }
    if(m_PlayerDiscovery<=0) {
        SetDialogue("[동력 공방] 정비서를 학습하고 P로 동력 원리를 먼저 연구하세요.");
        return true;
    }
    if(m_Resources[Scrap]<kWorkshopMaterialCost || m_Resources[MachineParts]<kWorkshopMaterialCost) {
        SetDialogue("[동력 공방] 배낭에 고철 1개와 기계부품 1개가 필요합니다.");
        return true;
    }
    m_Resources[Scrap]-=kWorkshopMaterialCost;
    m_Resources[MachineParts]-=kWorkshopMaterialCost;
    if(shaft) {
        ++m_Resources[ItemArt::Shaft];
        shop.stage=WorkshopStage::Idle;
        SetDialogue("[구동축 제작] 구동축을 배낭에 넣었습니다. Enter로 공방에 장착하세요.");
        m_FeedbackItem=ItemArt::Shaft;
    } else {
        FinishWorkshopDrill(shop,true);
        SetDialogue("[착암기 제작] 착암기를 장비했습니다. 사용한 빈 셀은 이 공방의 개인 보관함에 있습니다.");
        m_FeedbackItem=ItemArt::Drill;
    }
    RecordMonitorEvent(city,shaft?"shaft_assembled":"drill_built",
        shaft?"플레이어가 구동축을 조립했습니다.":"플레이어가 착암기를 제작했습니다.",GetWorkSite(shop.site).district);
    return true;
}

void PrototypeWorld::OperatePoweredWorkshop()
{
    if(!RequireBackpack()) return;
    const int city=WorkshopCityAt(CurrentWorkSite());
    if(city<0 && m_ConversingResident>=0) {
        const int resident=FindResidentForAction();
        if(resident<0) {SetDialogue("[가공 의뢰] 공방 주민에게 가까이 가세요.");return;}
        auto& workshop=m_CityWorkshops[m_Residents[resident].village];
        if(workshop.worker!=resident) {SetDialogue("[가공 의뢰] 이 도시의 동력 공방 담당자를 찾으세요.",resident);return;}
        OrderOreRefining(workshop,resident);
        return;
    }
    if(city<0) {
        SetDialogue("[동력 공방] 이 도시의 동력 공방에서 조작하세요. F1로 주소를 확인하세요."); return;
    }
    auto& shop=m_CityWorkshops[city];
    const auto previous=shop.stage;
    if(shop.stage==WorkshopStage::Idle) {
        if(shop.worker<0) { SetDialogue("[동력 공방] 조립을 맡을 공방 주민이 없습니다."); return; }
        shop.stage=WorkshopStage::ShaftOrdered;
    } else if(shop.stage==WorkshopStage::ShaftReady) {
        if(!ActivateWorkshop(shop,false)) return;
    } else if(shop.stage==WorkshopStage::DrillReady) {
        shop.stage=WorkshopStage::DrillCollected;
        m_HasDrill=true;
    } else if(shop.stage>=WorkshopStage::Powered) {
        if(!CanOperateWorkSite(shop.site)) {SetDialogue("[가공 의뢰] 공방 입구나 작업대 앞으로 이동하세요.");return;}
        if(shop.oreOrder==OreOrder::Ready) CollectRefinedOre(shop);
        else {
            const int speaker=m_ConversingResident>=0?FindResidentForAction():-1;
            OrderOreRefining(shop,speaker==shop.worker?speaker:-1);
        }
        return;
    }
    SetDialogue("[동력 공방] "+PoweredWorkshopNote(city)+"\n배낭의 전자부품·셀은 V로 보관하고, 고철·기계부품은 공방 주민 앞에서 Shift+Y로 건네세요.");
    if(previous==WorkshopStage::DrillReady) m_FeedbackItem=ItemArt::Drill;
    else if(previous==WorkshopStage::ShaftReady) m_FeedbackItem=ItemArt::Shaft;
}

void PrototypeWorld::RefineOreDirectly(CityWorkshop& shop)
{
    if(!CanOperateWorkSite(shop.site) || shop.stage<WorkshopStage::Powered) {
        SetDialogue("[광석 가공] 복구한 동력 공방의 작업대나 입구에서 가공하세요.");return;
    }
    if(m_PlayerDiscovery<=0) {
        SetDialogue("[광석 가공] 먼저 공방의 동력 원리를 연구하세요.");return;
    }
    if(m_Resources[ItemArt::Ore]<kOreBatchSize || m_Resources[ItemArt::Cell]<=0) {
        SetDialogue("[광석 가공] 배낭에 광석 "+std::to_string(kOreBatchSize)+"개와 충전 셀 1개가 필요합니다.");return;
    }
    m_Resources[ItemArt::Ore]-=kOreBatchSize;
    --m_Resources[ItemArt::Cell];
    ++m_Resources[ItemArt::MachinePart];
    ++m_Resources[ItemArt::EmptyCell];
    RecordMonitorEvent(WorkshopCityAt(shop.site),"ore_refined","플레이어가 광석을 기계부품으로 가공했습니다.",GetWorkSite(shop.site).district);
    SetDialogue("[광석 가공] 기계부품 1개와 빈 셀 1개를 배낭에 넣었습니다.");
    m_FeedbackItem=ItemArt::MachinePart;
}

void PrototypeWorld::OrderOreRefining(CityWorkshop& shop,int speaker)
{
    if(shop.stage<WorkshopStage::Powered) {
        SetDialogue("[가공 의뢰] 공방의 공작기계를 먼저 복구하세요.",speaker);return;
    }
    if(shop.oreOrder!=OreOrder::None) {
        SetDialogue(shop.oreOrder==OreOrder::Ready?"[가공 의뢰] 공방에서 Enter로 기계부품과 빈 셀을 받으세요.":
            "[가공 의뢰] 이미 맡긴 광석이 있습니다. 공방 담당자가 가공할 차례를 기다립니다.",speaker);
        return;
    }
    if(shop.worker<0 || !m_Residents[shop.worker].IsAutonomous() || m_Residents[shop.worker].personalKnowledge<=0) {
        SetDialogue("[가공 의뢰] 동력 원리를 배운 현지 공방 담당자가 필요합니다.",speaker);return;
    }
    if(m_Residents[shop.worker].relationship<0 || m_Residents[shop.worker].social.trust< -5) {
        SetDialogue("[가공 의뢰] 공방 담당자가 의뢰를 맡지 않겠다고 합니다.",speaker);return;
    }
    if(m_Resources[ItemArt::Ore]<kOreBatchSize || m_Resources[ItemArt::Cell]<=0) {
        SetDialogue("[가공 의뢰] 배낭에 광석 "+std::to_string(kOreBatchSize)+"개와 충전 셀 1개가 필요합니다.",speaker);return;
    }
    m_Resources[ItemArt::Ore]-=kOreBatchSize;
    --m_Resources[ItemArt::Cell];
    shop.oreOrder=OreOrder::Pending;
    ReconsiderResidentWork(shop.worker);
    SetDialogue("[가공 의뢰] 광석과 충전 셀을 맡겼습니다. 주민이 공방에서 가공을 마치면 Enter로 받으세요.",speaker);
}

// Ready orders already own their output. Rendering them never creates a
// second inventory item or a second save record.
bool PrototypeWorld::HasBenchOutput(int item) const
{
    const int city=WorkshopCityAt(HomeAddress(m_Interior));
    if(city<0 || m_PlayerFloor!=0) return false;
    const auto& shop=m_CityWorkshops[city];
    return (item==ItemArt::Shaft && shop.stage==WorkshopStage::ShaftReady) ||
           (item==ItemArt::Drill && shop.stage==WorkshopStage::DrillReady) ||
           (item==ItemArt::MachinePart && shop.oreOrder==OreOrder::Ready);
}

bool PrototypeWorld::CanCollectBenchOutput(int item) const
{
    if(!HasBenchOutput(item) || IsIncapacitated() || m_Sleeping || BackpackBusy()) return false;
    PrepareRoom();
    return m_ProductionDesk>=0 && CanReachFurniture(m_ProductionDesk,1.5f);
}

void PrototypeWorld::CollectBenchOutput(int item)
{
    if(!HasBenchOutput(item)) return;
    if(!CanCollectBenchOutput(item)) {SetDialogue("[공방] 완성품이 놓인 작업대 앞으로 이동하세요.");return;}
    if(!RequireBackpack()) return;
    auto& shop=m_CityWorkshops[WorkshopCityAt(HomeAddress(m_Interior))];
    if(item==ItemArt::MachinePart) CollectRefinedOre(shop);
    else if(item==ItemArt::Drill) OperatePoweredWorkshop();
    else SetDialogue("[공방] 조립한 구동축입니다. 전자부품 1개와 충전 셀 1개를 준비하고 Enter로 가동하세요.");
}

void PrototypeWorld::CollectRefinedOre(CityWorkshop& shop)
{
    if(120-ResourceLoad()<2) {
        SetDialogue("[가공품 수령] 기계부품과 빈 셀을 함께 담을 배낭 공간 2개가 필요합니다.");return;
    }
    SettleOreOrder(shop,m_Resources);
    SetDialogue("[가공품 수령] 기계부품 1개와 빈 셀 1개를 배낭에 넣었습니다.");
    m_FeedbackItem=ItemArt::MachinePart;
}

void PrototypeWorld::UpdateOreOrder(ResidentNpc& npc,CityWorkshop& shop,float dt)
{
    if(shop.stage<WorkshopStage::Powered || !AtProductionBench(npc,shop.site,RefineOre,dt)) return;
    shop.oreOrder=OreOrder::Ready;
    auto& social=npc.social;
    if(social.lastReward<0.f || m_WorldSeconds-social.lastReward>=DayLighting::SecondsPerDay) {
        social.lastReward=m_WorldSeconds;
        social.respect=SocialBound(social.respect+1,0);
        RememberPlayer(shop.worker,SocialEvent::Cooperative,ItemArt::MachinePart,0);
    }
    RecordMonitorEvent(npc.village,"ore_refined","공방 주민이 의뢰받은 광석을 기계부품으로 가공했습니다.",GetWorkSite(shop.site).district);
    FinishResidentWork(npc);
}

void PrototypeWorld::SettleOreOrder(CityWorkshop& shop,PlayerInventory& destination)
{
    if(shop.oreOrder==OreOrder::None) return;
    if(shop.oreOrder==OreOrder::Pending) {
        destination[ItemArt::Ore]+=kOreBatchSize;
        ++destination[ItemArt::Cell];
    } else {
        ++destination[ItemArt::MachinePart];
        ++destination[ItemArt::EmptyCell];
    }
    shop.oreOrder=OreOrder::None;
}

void PrototypeWorld::UpdatePoweredWork(ResidentNpc& npc,CityWorkshop& shop,float dt)
{
    const bool shaft=shop.stage==WorkshopStage::ShaftOrdered;
    if((!shaft && shop.stage!=WorkshopStage::Powered) || npc.personalKnowledge<=0 ||
       npc.belongings[Scrap]<kWorkshopMaterialCost || npc.belongings[MachineParts]<kWorkshopMaterialCost ||
       !AtProductionBench(npc,shop.site,shaft?MakeShaft:MakeDrill,dt)) return;
    npc.belongings[Scrap]-=kWorkshopMaterialCost;
    npc.belongings[MachineParts]-=kWorkshopMaterialCost;
    if(shaft) shop.stage=WorkshopStage::ShaftReady;
    else FinishWorkshopDrill(shop,false);
    RecordMonitorEvent(npc.village,shaft?"shaft_assembled":"drill_built",
        shaft?"주민이 구동축을 조립했습니다.":"주민이 동력 공작기계로 착암기를 제작했습니다.",GetWorkSite(shop.site).district);
    FinishResidentWork(npc);
}

int PrototypeWorld::RemainingPowerCharges(const Facility& site) const
{
    const int capacity=WorldContent::kSiteBalance[site.type].restoredPerDay;
    return capacity-(site.powerChargeDay==DayLighting::WorldDay(m_WorldSeconds)?site.powerChargesToday:0);
}

std::string PrototypeWorld::PowerStationNote(const Facility& site) const
{
    if(!site.powerRestored) return "발전 정지 · Q 조사 및 K 학습 · Enter 전자부품 1·기계부품 1로 복구";
    return "독립 발전 가동 · 오늘 충전 가능 "+std::to_string(RemainingPowerCharges(site))+"회 · Enter 빈 셀 충전";
}

bool PrototypeWorld::UsePowerStation(bool allowRepair)
{
    const int index=FindNearbyFacility();
    if(index<0 || m_Facilities[index].type!=TypeId(FacilityType::IntegratedPowerFacility)) return false;
    auto& site=m_Facilities[index];
    if(!CanOperateWorkSite(index)) {
        SetDialogue("[전력시설] 전력시설 입구나 제어 설비 앞으로 이동하세요.");
        return true;
    }
    if(!site.powerRestored) {
        if(!allowRepair) {
            SetDialogue("[충전] Enter로 독립 발전기를 먼저 복구하세요.");
            return true;
        }
        if(!site.inspected || !site.studied) {
            SetDialogue("[전력시설] Q로 조사하고 K로 운전 자료를 학습하세요.");
            return true;
        }
        if(m_Resources[Electronics]<1 || m_Resources[MachineParts]<1) {
            SetDialogue("[전력시설] 발전기 복구에 전자부품 1개와 기계부품 1개가 필요합니다.");
            return true;
        }
        --m_Resources[Electronics];
        --m_Resources[MachineParts];
        site.powerRestored=true;
        RecordMonitorEvent(MonitoringCityForDistrict(site.district),"power_restored",
            "통합전력시설의 독립 발전기가 복구됐습니다.",site.district);
        SetDialogue("[전력시설] "+PowerStationNote(site));
        return true;
    }
    if(m_Resources[ItemArt::EmptyCell]<=0) {
        SetDialogue("[충전] 배낭에 빈 에너지 셀이 필요합니다.");
        return true;
    }
    if(RemainingPowerCharges(site)<=0) {
        SetDialogue("[충전] 오늘 발전량을 모두 썼습니다. 다음 날 충전할 수 있습니다.");
        return true;
    }
    const float day=DayLighting::WorldDay(m_WorldSeconds);
    if(site.powerChargeDay!=day) {
        site.powerChargeDay=day;
        site.powerChargesToday=0;
    }
    --m_Resources[ItemArt::EmptyCell];
    ++m_Resources[EnergyCell];
    ++site.powerChargesToday;
    SetDialogue("[충전] 에너지 셀 1개를 충전했습니다. 오늘 남은 충전 "+std::to_string(RemainingPowerCharges(site))+"회.");
    m_FeedbackItem=EnergyCell;
    return true;
}

void PrototypeWorld::DrillBedrock()
{
    if(!RequireBackpack()) return;
    const int index=FindNearbyFacility();
    if(index<0 || m_Facilities[index].type!=TypeId(FacilityType::MineralExtractionSorting)) {
        SetDialogue("[암반 채굴] 채굴·광물선별장 입구에서 암반을 찾으세요."); return;
    }
    auto& site=m_Facilities[index];
    if(!site.inspected) { SetDialogue("[암반 채굴] Q로 광맥을 조사하세요."); return; }
    if(site.bedrockMined) { SetDialogue("[암반 채굴] 이 암반 광맥의 광석은 모두 회수했습니다."); return; }
    if(HasDrill() && !m_DrillUses) {SetDialogue("착암기가 마모되었습니다. 작업대에서 기계부품 1개로 수리하세요. (B → 착암기)");return;}
    if(!HasDrill()) {
        SetDialogue("[암반 채굴] 휴대용 착암기가 필요합니다. 표층 광석은 기본 채굴 도구로 G 채집."); return;
    }
    const int amount=ResourceFor(site.type).amount;
    if(120-ResourceLoad()<amount) { SetDialogue("[암반 채굴] 광석을 담을 배낭 공간이 부족합니다."); return; }
    if(m_WorldSeconds<m_GatherReadyAt) return;
    const float effort=PhysicalEffort(2.f);
    if(m_Stamina<effort) { SetDialogue("[암반 채굴] 기력이 부족합니다. 잠시 쉬고 다시 시도하세요."); return; }
    m_Resources[Ore]+=amount;
    site.bedrockMined=true;
    Gesture(6);
    --m_DrillUses;
    m_Contamination=fminf(100.f,m_Contamination+(m_Outfit==ItemArt::Workwear?2.f:4.f));
    m_Stamina-=effort;
    m_GatherReadyAt=m_WorldSeconds+1.f;
    SetDialogue("[암반 채굴] 착암기로 단단한 암반을 뚫어 광석 "+std::to_string(amount)+"개를 회수했습니다.");
}

// Derive the optional guide from world state, including earlier saves and
// supplies gathered before the player learned about the pump.
std::string PrototypeWorld::PumpNote() const
{
    switch(m_PumpState) {
    case PumpState::Broken:
        if(m_LocalWorkshop>=0 && m_Facilities[m_LocalWorkshop].studied)
            return "공방 기록 확보 · 급수대에서 Enter로 펌프 손잡이를 점검하세요.";
        return "보충 펌프 고장 · F1로 정비공방 위치 확인 후 Q 조사 · K 정비 기록 읽기";
    case PumpState::Diagnosed:
        if(m_Resources[ItemArt::Wood]>=2) return "손잡이 균열 확인 · Enter로 목재 2개를 사용해 교체하세요.";
        return "손잡이 균열 확인 · 공방에서 G로 목재를 모아 배낭에 2개를 넣고 급수대에서 Enter로 교체하세요.";
    case PumpState::Repaired:
        return "손잡이 교체 완료 · 탱크에 빈자리가 있을 때 Enter로 시험 가동하세요.";
    case PumpState::Operational:
        if(!m_PumpReserve) return "비축조가 비었습니다. 탱크에 남은 식수만 이용할 수 있습니다.";
        if(m_WaterServings==8) return "탱크가 가득 찼습니다. 비축조 잔량 "+std::to_string(m_PumpReserve)+"회분.";
        return "보충 펌프 정상 · Enter로 비축 식수를 옮깁니다. 비축조 잔량 "+std::to_string(m_PumpReserve)+"회분.";
    }
    return {};
}

void PrototypeWorld::ServiceWaterPump()
{
    if(!NearWaterPoint() && InteractionSiteType()==TypeId(FacilityType::IntegratedWaterFacility)) {
        if(!m_Resources[4]) {SetDialogue("[정수] 시설에서 F로 원수를 확보하세요.");return;}
        if(m_Thirst>=99.f) {SetDialogue("[정수] 지금은 물이 충분합니다.");return;}
        --m_Resources[4];
        m_Thirst=fminf(100.f,m_Thirst+kWaterRecovery);
        SetDialogue("[정수] 수자원시설에서 내 원수 한 개를 정수해 마셨습니다.");return;
    }
    if(!NearWaterPoint()) { SetDialogue("[급수 설비] 시작 마을의 청록 수도전 곁에서 점검합니다."); return; }
    if(!m_WaterInspected) { SetDialogue("[급수 설비] Q로 설비 표지를 조사하세요."); return; }
    if(m_PumpState==PumpState::Broken) {
        if(m_LocalWorkshop>=0 && m_Facilities[m_LocalWorkshop].studied) m_PumpState=PumpState::Diagnosed;
        SetDialogue(PumpNote()); return;
    }
    if(m_PumpState==PumpState::Diagnosed) {
        if(m_Resources[0]<2) { SetDialogue(PumpNote()); return; }
        m_Resources[0]-=2;
        m_PumpState=PumpState::Repaired;
        m_Sounds.emit(GameSound::Cue::Repair);
        SetDialogue(PumpNote()); return;
    }
    const int amount=(std::min)(2,(std::min)(8-m_WaterServings,m_PumpReserve));
    if(amount==0) {
        SetDialogue(m_PumpReserve==0?"[급수 설비] 비축조가 비었습니다.":"[급수 설비] 탱크가 가득 찼습니다. 식수 사용 후 가동하세요.");
        return;
    }
    const int before=m_WaterServings;
    m_WaterServings+=amount;
    m_PumpReserve-=amount;
    const bool first=m_PumpState==PumpState::Repaired;
    m_PumpState=PumpState::Operational;
    m_Sounds.emit(GameSound::Cue::Pump);
    if(first) m_Sounds.emit(GameSound::Cue::Restored);
    m_PumpFlowUntil=m_WorldSeconds+4.f;
    m_LastPumpVisitor=-1;
    if(first) RecordMonitorEvent(m_StartCity,"pump_restored","급수 펌프 시험 가동 완료");
    SetDialogue(std::string(first?"[복구 완료] 급수 펌프가 작동합니다. 주민도 식수를 이용합니다.\n":"[급수 설비 가동] ")+
                "탱크 "+std::to_string(before)+" → "+
                std::to_string(m_WaterServings)+"회분. "+PumpNote());
}
