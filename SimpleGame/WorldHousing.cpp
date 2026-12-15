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

void PrototypeWorld::ShowWorkshopGuide()
{
    std::string text="[생활권] 청록 수도전 "+DirectionTo(float(m_WaterPoint[0]),float(m_WaterPoint[1]))+
        " · E로 마시기";
    if(!m_FieldPath.empty()) text+="\n[재배지] "+DirectionTo(float(m_FieldPath.back()[0]),float(m_FieldPath.back()[1]))+
        " · "+std::to_string(int(WorldContent::TilesToMetres(std::hypot(m_FieldPath.back()[0]-m_PlayerX,m_FieldPath.back()[1]-m_PlayerY))))+"m";
    const int city=PlayerCity();
    if(city>=0 && m_CityWorkshops[city].site>=0) {
        const auto& shop=m_CityWorkshops[city];
        const auto site=GetWorkSite(shop.site);
        text="[현지 동력 공방] "+WorkSiteAddress(shop.site)+" · "+DirectionTo(float(site.access[0]),float(site.access[1]))+
            " · "+std::to_string(int(WorldContent::TilesToMetres(std::hypot(m_PlayerX-site.access[0],m_PlayerY-site.access[1]))))+"m · I 담당 주민 위치"+
            (shop.site>=int(m_Facilities.size())?" · 작업대는 건물 안에 있습니다.":"")+
            (city==m_StartCity?"\n"+text:"");
    }
    text+="\n[조작] WASD 이동 · Q 조사 · E 또는 클릭 행동 · 오른쪽 클릭/Tab 행동 메뉴";
    text+="\n[시야] 마우스 휠 또는 + / - 키로 거리와 출입구를 확대·축소합니다.";
    text+="\n[동력 공방] "+PoweredWorkshopNote(city)+" · 부품 V 개인 보관";
    text+="\n복구된 공방에서 광석 "+std::to_string(kOreBatchSize)+"개와 충전 셀 1개로 기계부품 1개를 가공합니다. 빈 셀은 돌려받습니다. 담당 주민과 대화 중 Shift+T로도 가공을 맡길 수 있습니다.";
    text+="\n부품 탐색 · 고철은 자원재생공장, 기계부품은 금속제련·합금공장, 전자부품은 통신교환·관제국, 에너지 셀은 생활용품점, 공동 창고, 교통 터미널, 통합전력시설에서 찾을 수 있습니다.";
    text+="\n공방 동력 단서: Q 현장 조사 · K 정비서 · E 공방 주민 전언 · J 기록 · P 연구 · U 전수";
    text+="\n이 구의 시설 접근로를 지키는 경비 로봇을 조심하세요. 공격 예고 때 왼쪽 Ctrl로 막거나 뒤로 물러나세요.";
    if(m_WaterInspected) text+="\n[급수 설비] "+PumpNote();
    text+="\n제작·정비공방에서 Q 조사·K로 상자 도면 학습. 도면과 배낭 목재 4개가 있으면 어느 제작·정비공방에서든 L로 제작합니다.";
    text+="\nO로 주민에게 도면 전수 · 주민이 작업할 마을 공방을 먼저 확인하세요. 주민에게 Y로 목재를 건네면 주민이 자신의 목재 4개로 제작합니다.";
    text+="\n재배 시설 입구에서 Enter로 종자 회수·심기·물 주기·수확을 합니다. 주민 앞에서 Enter로 작물을 여분 보존식과 교환합니다.";
    text+="\n재배 시설에서 F로 기존 작물을 채집하세요. 공방에서 Shift+L로 내 작업장을 선택하세요. Shift+J로 작물을 넣고, 배낭에 작물이 없을 때 같은 키로 회수합니다.";
    if(m_CrateWorkshop>=0) {
        const auto site=GetWorkSite(m_CrateWorkshop);
        text+="\n[내 공방] "+WorkSiteAddress(m_CrateWorkshop)+" · "+DirectionTo(float(site.x),float(site.y))+
              " · 상자 "+std::to_string(site.crateCount)+"개 · 보관 작물 "+std::to_string(site.storedCrops)+"개";
    }
    text+="\n내 거처 안 Ctrl+Enter · 보관·휴식·작업 자리 지정";
    text+="\nAlt+J 주민 수첩 · 부탁과 약속, 알려진 물자 위치 확인";
    text+="\nF5 저장 · F9 이어하기 · Space 다음 쪽";
    SetDialogue(text);
}

bool PrototypeWorld::KnowsCropCratePlan() const
{
    return std::any_of(m_Facilities.begin(),m_Facilities.end(),[](const Facility& site) {
        return site.type==TypeId(FacilityType::FabricationRepairWorkshop) && site.studied;
    }) || std::any_of(m_Buildings.begin(),m_Buildings.end(),[](const BuildingParcel& parcel) {
        return parcel.appearance==TypeId(FacilityType::FabricationRepairWorkshop) && parcel.studied;
    });
}

int PrototypeWorld::CurrentWorkSite() const
{
    if(m_Interior.model>=0 && !m_Interior.facility) return int(m_Facilities.size())+m_Interior.index;
    return FindNearbyFacility();
}

bool PrototypeWorld::IsPlayersHome(int site) const
{
    return site>=0 && PlayerHome()==site;
}

int PrototypeWorld::PlayerHome() const
{
    if(m_WorldEnded) return -1;
    return m_ControlledResident>=0?m_Residents[m_ControlledResident].home:m_StarterHome;
}

const char* PrototypeWorld::HomeUseName(HomeUse use)
{
    static const char* const names[]={"보관","휴식","작업"};
    return names[size_t(use)];
}

void PrototypeWorld::OpenHomeLayout()
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    if(!IsPlayersHome(HomeAddress(m_Interior))) {
        SetDialogue("[자리 지정] 배정받은 내 거처 안에서 사용할 수 있습니다.");return;
    }
    SetDialogue("[내 거처] 옮길 가구를 클릭하거나 현재 위치 지정\n1 보관 · 2 침대·소파 옆 휴식 · 3 작업\nShift+숫자 지정 해제 · Esc 닫기");
    m_HomeLayoutOpen=true;
}

bool PrototypeWorld::SelectHomeSite(int index,bool clear)
{
    if(!m_HomeLayoutOpen || m_DialogueRemaining<=0.f || index<0 || index>=int(HomeUse::Count)) return false;
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || !IsPlayersHome(HomeAddress(m_Interior))) {
        DismissDialogue();
        return true;
    }
    const auto use=HomeUse(index);
    const HomeSpot spot{InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation),m_PlayerFloor};
    if(!clear && !IsValidHomeSpot(m_Interior,spot)) {
        SetDialogue("[자리 지정] 집 안의 평평하고 비어 있는 바닥으로 이동하세요.");
        return true;
    }
    if(!clear && use==HomeUse::Rest && NearbyRestFurniture()<0) {
        SetDialogue("[자리 지정] 침대나 소파 옆을 지정하세요. 지정한 곳에서 자면 긴장이 더 빨리 풀립니다.");
        return true;
    }
    m_HomeSpots[index]=clear?HomeSpot{}:spot;
    SetDialogue("[내 거처] "+std::string(HomeUseName(use))+(clear?" 자리 지정 해제":" 자리 지정 완료")+
        "\nH로 지정 위치를 확인하세요.");
    return true;
}

bool PrototypeWorld::HasHomeSpot(HomeUse use) const
{
    return m_HomeSpots[size_t(use)].floor>=0;
}

bool PrototypeWorld::IsValidHomeSpot(const InteriorTarget& home,const HomeSpot& spot) const
{
    const auto& feet=spot.feet;
    if(spot.floor<0 || spot.floor>16 || !(std::abs(feet.x)<=256.f && std::abs(feet.y)<=256.f &&
        feet.z>=0.f && feet.z<=64.f)) return false;
    const auto* layout=BuildingInterior::Get(home.model);
    return layout && layout->IsFlatInteriorSpot(feet,spot.floor);
}

bool PrototypeWorld::CanUseHomeSpot(HomeUse use) const
{
    const auto& spot=m_HomeSpots[size_t(use)];
    if(!IsPlayersHome(HomeAddress(m_Interior)) || spot.floor!=m_PlayerFloor) return false;
    const auto from=InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation);
    const float dx=spot.feet.x-from.x,dy=spot.feet.y-from.y,dz=spot.feet.z-from.z;
    const float distance=std::hypot(dx,dy);
    if(distance>1.25f || std::abs(dz)>.3f) return false;
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    if(!layout) return false;
    const float door=DoorPose(m_Interior.facility,m_Interior.index);
    const int steps=(std::max)(1,int(std::ceil(distance/.10f)));
    for(int i=0;i<=steps;++i) {
        const float t=float(i)/steps;
        if(layout->BlocksConversation({from.x+dx*t,from.y+dy*t,from.z+dz*t},door)) return false;
    }
    return true;
}

std::string PrototypeWorld::HomeSpotDirections(HomeUse use) const
{
    const auto& spot=m_HomeSpots[size_t(use)];
    if(spot.floor<0) return "미지정";
    const std::string floor=std::to_string(spot.floor+1)+"층";
    if(spot.floor!=m_PlayerFloor || !IsPlayersHome(HomeAddress(m_Interior))) return floor;
    if(CanUseHomeSpot(use)) return floor+" · 사용 가능";
    const auto local=ModularBuildings::Rotate(spot.feet,m_Interior.facingX,m_Interior.facingY);
    const float x=m_Interior.x+WorldContent::MetresToTiles(local.x),y=m_Interior.y+WorldContent::MetresToTiles(local.y);
    const float distance=WorldContent::TilesToMetres(std::hypot(x-m_PlayerX,y-m_PlayerY));
    return floor+" · "+DirectionTo(x,y,.02f)+" 약 "+std::to_string((std::max)(1,int(std::lround(distance))))+"m";
}

int PrototypeWorld::InventoryLockerSite() const
{
    if(Riding()) return -1;
    const int site=CurrentWorkSite();
    if(IsPlayersHome(site) && HasHomeSpot(HomeUse::Storage) && !CanUseHomeSpot(HomeUse::Storage)) return -1;
    return site;
}

int PrototypeWorld::HomeAddress(const InteriorTarget& target) const
{
    if(target.model<0) return -1;
    return target.facility?target.index:int(m_Facilities.size())+target.index;
}

void PrototypeWorld::AssignStarterHome()
{
    m_StarterHome=-1;
    if(m_ControlledResident>=0 || m_WorldEnded) return;
    std::vector<std::pair<float,int>> candidates;
    for(int i=0;i<int(m_Buildings.size());++i) {
        const auto& building=m_Buildings[i];
        if(building.appearance!=TypeId(FacilityType::DetachedResidence) ||
           !ModularBuildings::HasOperableMainDoor(building.model) ||
           MonitoringCityForDistrict(building.district)!=m_StartCity) continue;
        const int address=int(m_Facilities.size())+i;
        if(HomeResident(address)>=0) continue;
        const auto access=WorkAccess(address);
        if(CanWalk(float(access[0]),float(access[1])))
            candidates.emplace_back(std::hypot(float(access[0]-m_StartX),float(access[1]-m_StartY)),address);
    }
    std::sort(candidates.begin(),candidates.end());
    for(const auto& candidate:candidates) {
        if(VillagePath({{m_StartX,m_StartY}},WorkAccess(candidate.second)).empty()) continue;
        m_StarterHome=candidate.second;
        break;
    }
}

int PrototypeWorld::HomeResident(int address) const
{
    if(address<0) return -1;
    for(int i=0;i<int(m_Residents.size());++i) if(m_Residents[i].home==address && m_Residents[i].health>0.f) return i;
    return -1;
}

PrototypeWorld::WorkSite PrototypeWorld::GetWorkSite(int index)
{
    if(index<int(m_Facilities.size())) {
        auto& f=m_Facilities[index];
        const auto offset=WorldContent::FacilityAccessOffset(f.type);
        return {f.x,f.y,f.type,f.district,{{f.x+offset.x,f.y+offset.y}},f.inspected,f.crateCount,f.storedCrops,f.stock};
    }
    auto& b=m_Buildings[index-m_Facilities.size()];
    const int step=WorldContent::OrdinaryAccessStep(b.model);
    return {b.x,b.y,b.appearance,b.district,{{b.x+b.facingX*step,b.y+b.facingY*step}},b.inspected,b.crateCount,b.storedCrops,b.stock};
}

std::string PrototypeWorld::WorkSiteAddress(int index) const
{
    return index<int(m_Facilities.size())?FacilityAddress(m_Facilities[index]):BuildingAddress(m_Buildings[index-m_Facilities.size()]);
}

void PrototypeWorld::CraftCropCrate()
{
    const int index=CurrentWorkSite();
    if(index<0 || GetWorkSite(index).type!=TypeId(FacilityType::FabricationRepairWorkshop)) {
        SetDialogue("[상자 제작] 제작·정비공방 입구에서 Q 조사, K 도면 학습 후 L로 제작합니다.");
        return;
    }
    auto workshop=GetWorkSite(index);
    if(!KnowsCropCratePlan()) { SetDialogue("[상자 제작] 제작·정비공방에서 Q로 조사하고 K로 도면을 학습하세요."); return; }
    if(m_Resources[0]<kCrateWood) { SetDialogue("[상자 제작] 배낭에 목재 4개가 필요합니다."); return; }
    m_Resources[0]-=kCrateWood;
    ++workshop.crateCount;
    m_CrateWorkshop=index;
    SetDialogue("[상자 제작] 공방 입구에 작물 보관 상자를 놓았습니다. Shift+J로 작물 보관/회수. 같은 마을 주민에게 O로 전수하고 Y로 그 주민에게 목재를 건네세요.");
    m_FeedbackItem=ItemArt::Crate;
    m_Sounds.emit(GameSound::Cue::Craft);
}

void PrototypeWorld::TeachCropCrate()
{
    const int index=FindResidentForAction();
    if(index<0) { SetDialogue("[도면 전수] 주민 가까이에서 O를 누르세요."); return; }
    auto& npc=m_Residents[index];
    if(!CanTalkToResident(index) || npc.social.trust< -5) {SetDialogue("[도면 전수] 지금은 전수를 받을 수 없습니다.");return;}
    if(npc.crateWorkshop>=0) {
        SetDialogue(npc.crateOrderPending?"[주민 작업] 다음 작업 시간에 주민 소지 목재 4개를 사용합니다.":"[주민 작업] 상자를 이미 제작했습니다. I로 이 주민의 개인 보관 상태를 확인하세요.");
        return;
    }
    if(!KnowsCropCratePlan()) { SetDialogue("[도면 전수] 제작·정비공방에서 상자 도면을 학습하세요."); return; }
    int workshop=CurrentWorkSite();
    if(workshop<0 || GetWorkSite(workshop).type!=TypeId(FacilityType::FabricationRepairWorkshop) || !GetWorkSite(workshop).inspected)
        workshop=m_CrateWorkshop;
    if(workshop<0 || MonitoringCityForDistrict(GetWorkSite(workshop).district)!=npc.village) {
        workshop=-1;
        float nearest=(std::numeric_limits<float>::max)();
        for(size_t i=0;i<m_Facilities.size()+m_Buildings.size();++i) {
            const auto site=GetWorkSite(int(i));
            if(site.type!=TypeId(FacilityType::FabricationRepairWorkshop) || !site.inspected ||
               MonitoringCityForDistrict(site.district)!=npc.village) continue;
            const float distance=hypotf(site.x-npc.worldX,site.y-npc.worldY);
            if(distance<nearest) { nearest=distance; workshop=int(i); }
        }
    }
    if(workshop<0) { SetDialogue("[도면 전수] 주민이 작업할 이 마을의 제작·정비공방을 조사하세요."); return; }
    npc.crateWorkshop=workshop;
    npc.crateOrderPending=true;
    RecordTeaching(index,false);
    ReconsiderResidentWork(index);
    SetDialogue("[도면 전수] 주민이 제작법을 배웠습니다. 주민 소지 목재 4개가 준비되면 다음 작업 시간에 상자 하나를 만들어 개인 보관에 사용합니다.",
        m_ConversingResident==index?index:-1);
}

void PrototypeWorld::SelectProductionCrate()
{
    const int index=CurrentWorkSite();
    if(index<0 || !GetWorkSite(index).crateCount) {
        SetDialogue("[내 작업장] 작물 상자가 설치된 공방에서 Shift+L로 지정하세요.");
        return;
    }
    m_CrateWorkshop=index;
    SetDialogue("[내 작업장] "+WorkSiteAddress(index)+" · 이 주소의 상자를 선택했습니다.");
}

void PrototypeWorld::RegisterCropBox(int index,bool select)
{
    const auto box=GetWorkSite(index);
    auto& village=m_Villages[MonitoringCityForDistrict(box.district)];
    if(village.cropBox==index || (village.cropBox>=0 && !select)) return;
    village.cropBox=index;
    village.cropField=-1;
    float nearest=(std::numeric_limits<float>::max)();
    for(int i=0;i<int(m_Facilities.size());++i) {
        const auto& site=m_Facilities[i];
        if(site.type!=TypeId(FacilityType::CropProduction) || MonitoringCityForDistrict(site.district)!=village.city) continue;
        const float distance=std::hypot(float(site.x-box.x),float(site.y-box.y));
        if(distance<nearest) { village.cropField=i; nearest=distance; }
    }
    if(village.city==m_StartCity && index==m_LocalWorkshop && m_LocalField>=0) village.cropField=m_LocalField;
}

PrototypeWorld::WalkTile PrototypeWorld::ResidentRouteStart(const ResidentNpc& npc) const
{
    WalkTile nearest={{int(std::lround(npc.worldX)),int(std::lround(npc.worldY))}};
    float best=(std::numeric_limits<float>::max)();
    const int left=int(std::floor(npc.worldX)),top=int(std::floor(npc.worldY));
    for(int y=top;y<=top+1;++y) {
        for(int x=left;x<=left+1;++x) {
            const float dx=x-npc.worldX,dy=y-npc.worldY;
            const float distance=std::hypot(dx,dy);
            if(distance>=best) continue;
            const int steps=(std::max)(1,int(std::ceil(distance/.025f)));
            bool clear=true;
            for(int step=1;step<=steps && clear;++step) {
                const float t=float(step)/steps;
                clear=CanWalk(npc.worldX+t*dx,npc.worldY+t*dy);
            }
            if(clear) {
                nearest={{x,y}};
                best=distance;
            }
        }
    }
    return nearest;
}

bool PrototypeWorld::AtWorkStation(ResidentNpc& npc,int destination)
{
    if(destination<0 || npc.threatWait>0.f || npc.machineRecovery>0.f) return false;
    if(npc.interior.model>=0) {
        const int inside=npc.interior.facility?npc.interior.index:int(m_Facilities.size())+npc.interior.index;
        if(npc.floor!=0) return false;
        if(inside!=destination) {
            if(inside==npc.home) WalkResidentThroughDoor(npc,npc.interior,false);
            return false;
        }
        if(m_WorldSeconds<npc.rethinkAt) return false;
        npc.goalX=npc.worldX;
        npc.goalY=npc.worldY;
        npc.rethinkAt=m_WorldSeconds+11.f;
        return true;
    }
    if(npc.usesBuildingSurface) {
        const auto home=ResidentHomeEntrance(npc);
        if(home.model>=0) WalkResidentThroughDoor(npc,home,false);
        npc.workRoute.clear();
        return false;
    }
    const WalkTile end=WorkAccess(destination);
    if(destination!=npc.workDestination || npc.workRoute.empty()) {
        if(m_WorldSeconds<npc.rethinkAt) return false;
        npc.workDestination=destination;
        const WalkTile start=ResidentRouteStart(npc);
        npc.workRoute=ResidentWorkPath(npc,start,end);
        std::reverse(npc.workRoute.begin(),npc.workRoute.end());
        if(npc.workRoute.empty()) {
            npc.goalX=npc.worldX; npc.goalY=npc.worldY;
            npc.rethinkAt=m_WorldSeconds+11.f;
            return false;
        }
    }
    while(!npc.workRoute.empty()) {
        const auto& waypoint=npc.workRoute.back();
        npc.goalX=float(waypoint[0]); npc.goalY=float(waypoint[1]);
        if(hypotf(npc.worldX-npc.goalX,npc.worldY-npc.goalY)>.003f) return false;
        if(npc.workRoute.size()==1) break;
        npc.workRoute.pop_back();
    }
    if(m_WorldSeconds<npc.rethinkAt) return false;
    npc.rethinkAt=m_WorldSeconds+11.f;
    return true;
}

void PrototypeWorld::InitializeResidentFood(size_t first)
{
    if(first==0) {
        for(auto& sources:m_ResidentSupplySites) sources.clear();
        m_PistolSites.clear();m_AmmoSites.clear();
        for(int i=0;i<int(m_Facilities.size()+m_Buildings.size());++i) {
            const auto t=FacilityType(i<int(m_Facilities.size())?m_Facilities[i].type:
                m_Buildings[i-int(m_Facilities.size())].appearance);
            const bool pistol=t==FacilityType::PoliceStation || t==FacilityType::PeacetimeGarrison;
            if(pistol) m_PistolSites.push_back(i);
            if(pistol || t==FacilityType::FireRescueStation || t==FacilityType::CommonStorage ||
               t==FacilityType::PublicShelter) m_AmmoSites.push_back(i);
        }
        for(int i=0;i<int(m_Facilities.size());++i) {
            const auto& site=m_Facilities[i];
            const auto rule=ResourceFor(site.type);
            if(rule.stock<=0 || rule.tool || rule.item<0) continue;
            if(rule.item==ItemArt::RawWater && site.type!=TypeId(FacilityType::IntegratedWaterFacility)) continue;
            m_ResidentSupplySites[rule.item].push_back(i);
        }
        for(int i=0;i<int(m_Buildings.size());++i) {
            const auto rule=ResourceFor(m_Buildings[i].appearance);
            if(rule.item==ItemArt::Wood && rule.stock>0 && !rule.tool)
                m_ResidentSupplySites[ItemArt::Wood].push_back(int(m_Facilities.size())+i);
        }
    }
    for(size_t i=first;i<m_Residents.size();++i) {
        auto& npc=m_Residents[i];
        npc.hunger=ResidentNpc::MealHunger*(.35f+.4f*Noise(int(i),npc.village,508));
        const auto traits=WorldContent::UrbanHash(m_WorldSeed^uint32_t(i)*0x9e3779b9u);
        npc.restThreshold=55.f+float(traits&255u)*(30.f/255.f);
        npc.generosity=int((traits>>8u)&255u)*100/255;
        if(npc.home<0) continue;
        const auto home=GetWorkSite(npc.home);
        std::vector<std::pair<int,int>> candidates;
        for(int j=0;j<int(m_Facilities.size());++j) {
            const auto& site=m_Facilities[j];
            if(site.district!=home.district || site.type!=TypeId(FacilityType::DailySupplyShop)) continue;
            candidates.emplace_back(abs(site.x-home.x)+abs(site.y-home.y),j);
        }
        std::sort(candidates.begin(),candidates.end());
        for(const auto& candidate:candidates) {
            if(VillagePath(home.access,GetWorkSite(candidate.second).access).empty()) continue;
            npc.foodSupply=candidate.second;
            break;
        }
    }
    PlaceNeighborhoodWater(first);
}

void PrototypeWorld::AssignMarketVenues()
{
    // Choose a reachable venue in the district. A household never obtains goods by
    // visiting an abstract market. Each exchange requires physical contact.
    std::map<int,std::vector<int>> venues;
    using T=WorldContent::FacilityType;
    for(int i=0;i<int(m_Facilities.size()+m_Buildings.size());++i) {
        const auto site=GetWorkSite(i);
        if(site.type==TypeId(T::TradeMarket) || site.type==TypeId(T::DailySupplyShop) ||
           site.type==TypeId(T::CommonStorage)) venues[site.district].push_back(i);
    }
    for(auto& n:m_Residents) {
        n.market=-1;
        if(n.home<0) continue;
        const auto home=GetWorkSite(n.home);
        int nearest=36;
        auto consider=[&](int site,int penalty) {
            const auto door=WorkAccess(site);
            const int d=std::abs(door[0]-home.access[0])+std::abs(door[1]-home.access[1])+penalty;
            if(d<nearest) {nearest=d;n.market=site;}
        };
        for(int site:venues[home.district]) consider(site,0);
        for(size_t j=0;j<m_NeighborhoodWater.size();++j) {
            const auto& point=m_NeighborhoodWater[j];
            if(point.district==home.district && point.placed && point.residents>=2)
                consider(WaterOutletAddress(j),6);
        }
    }
}

bool PrototypeWorld::VisitMarket(int index)
{
    auto& n=m_Residents[index];
    if(n.market<0 || m_WorldSeconds<DayLighting::SecondsPerDay*2.f ||
       n.hydration<60.f || n.fatigue>n.restThreshold*.7f || n.hunger>=ResidentNpc::MealHunger*.8f ||
       n.threatWait>0.f || n.woundAge>0.f || n.health<65.f || n.jobSite>=0 || n.crateOrderPending ||
       n.rest!=ResidentRest::Awake || n.waterToCarry || n.home<0) return false;
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    const bool workingTown=m_CityWorkshops[n.village].stage>=WorkshopStage::Powered;
    if(hour<(workingTown?9.f:10.f) || hour>=(workingTown?16.f:15.f)) return false;
    if(n.drinkingWater<2 && n.belongings[ItemArt::Crop]<2 && n.meals<2 &&
       n.belongings[ItemArt::Wood]<2 && n.belongings[ItemArt::MedicalSupplies]<2) return false;
    if(n.nextMarketCheck>m_WorldSeconds) return false;
    // Stagger optional departures. Never interrupt a trip already under way.
    if(n.workDestination!=n.market) {
        const float opening=workingTown?9.f:10.f;
        if(hour<opening+float(index%4)*.5f) return false;
        const auto weather=DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds);
        if(weather.rain>=.5f || weather.snow>=.5f) return false;
    }
    if(!WorkshopSafe(n.market)) {n.nextMarketCheck=m_WorldSeconds+20.f;return false;}
    if(n.workDestination!=n.market && n.interior.model<0 && !n.usesBuildingSurface) {
        if(m_WorldSeconds<n.rethinkAt) return false;
        const auto door=WorkAccess(n.market);
        auto route=ResidentWorkPath(n,ResidentRouteStart(n),door);
        if(route.empty() || route.size()>35) {n.nextMarketCheck=m_WorldSeconds+45.f;return false;}
        std::reverse(route.begin(),route.end());
        n.workRoute=std::move(route);n.workDestination=n.market;
    }
    n.goingToMarket=true;
    if(AtWorkStation(n,n.market)) n.lastMarketVisit=m_WorldSeconds;
    return true;
}

void PrototypeWorld::PlaceNeighborhoodWater(size_t first)
{
    if(first==0) m_NeighborhoodWater.clear();
    for(size_t i=first;i<m_Residents.size();++i) {
        auto& resident=m_Residents[i];
        resident.waterOutlet=-1;
        if(resident.home<0) continue;
        const auto home=GetWorkSite(resident.home);
        const auto from=home.access;
        const auto nearHome=[&](WalkTile access) {
            if(std::abs(from[0]-access[0])+std::abs(from[1]-access[1])>kNeighborhoodWaterRange)
                return false;
            const auto path=VillagePath(from,access);
            return !path.empty() && path.size()<=kNeighborhoodWaterRange+1;
        };
        for(size_t outlet=0;outlet<m_NeighborhoodWater.size();++outlet) {
            auto& water=m_NeighborhoodWater[outlet];
            if(water.district!=home.district || !nearHome(water.serviceAnchor)) continue;
            resident.waterOutlet=WaterOutletAddress(outlet);
            ++water.residents;
            break;
        }
        if(resident.waterOutlet>=0) continue;

        // Use public street frontage in the existing district water network.
        WalkTile access=from;
        bool found=false;
        if(resident.foodSupply>=0) {
            const auto shop=GetWorkSite(resident.foodSupply).access;
            if(shop!=from && nearHome(shop)) {
                access=shop;
                found=true;
            }
        }
        for(int radius=1;radius<=kNeighborhoodWaterRange && !found;++radius) {
            for(int dy=-radius;dy<=radius && !found;++dy) {
                const int dx=radius-std::abs(dy);
                for(int x:{from[0]-dx,from[0]+dx}) {
                    const WalkTile candidate={{x,from[1]+dy}};
                    if(GetTerrain(candidate[0],candidate[1])!=Terrain::Road ||
                       MonitoringDistrictAt(float(candidate[0]),float(candidate[1]),resident.village)!=home.district ||
                       !nearHome(candidate)) continue;
                    access=candidate;
                    found=true;
                    break;
                }
            }
        }
        if(!found) continue;
        resident.waterOutlet=WaterOutletAddress(m_NeighborhoodWater.size());
        m_NeighborhoodWater.push_back({access,home.district,1,{},access});
    }
}

PrototypeWorld::NeighborhoodWater* PrototypeWorld::WaterOutletAt(int address)
{
    const int index=address-WaterOutletAddress(0);
    return index>=0 && index<int(m_NeighborhoodWater.size())?&m_NeighborhoodWater[index]:nullptr;
}

PrototypeWorld::WalkTile PrototypeWorld::WorkAccess(int address)
{
    if(const auto* outlet=WaterOutletAt(address)) return outlet->access;
    return GetWorkSite(address).access;
}

PrototypeWorld::ResourceRule PrototypeWorld::WaterOutletRule(const NeighborhoodWater& outlet) const
{
    auto rule=ResourceFor(TypeId(FacilityType::IntegratedWaterFacility));
    // Budget two draws per resident and the same reserve for later arrivals.
    rule.stock=2*(outlet.residents+1)*rule.amount;
    return rule;
}

int PrototypeWorld::TakeNeighborhoodWater(NeighborhoodWater& outlet,int capacity)
{
    if(capacity<=0) return 0;
    const auto rule=WaterOutletRule(outlet);
    const int amount=(std::min)(capacity,AvailableHarvest(outlet.stock,rule));
    if(amount<=0) return 0;
    outlet.stock.resourceTaken+=amount;
    // Refill on the existing district feed schedule, even after a partial draw.
    if(outlet.stock.resourceReadyAt==0.f) outlet.stock.resourceReadyAt=m_WorldSeconds+rule.renewal;
    return amount;
}

bool PrototypeWorld::OutdoorOutletSpot(WalkTile p) const
{
    const int x=p[0],y=p[1];
    if(abs(x)>=kWorldExtent || abs(y)>=kWorldExtent || p==m_WaterPoint) return false;
    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
    if(m_RoadClasses[cell] || m_RailTiles[cell] || m_FacilityAccess[cell] || m_BuildingAccess[cell] ||
       m_FacilityFootprints[cell] || m_BuildingFootprints[cell] || GetTerrain(x,y)==Terrain::Bridge) return false;
    return CanWalk(float(x),float(y));
}

void PrototypeWorld::PlaceOutletFixtures()
{
    // The old road position determines who shares stock, not where water
    // can be drawn. Keep ordering independent of the current state of guards.
    std::set<WalkTile> used;
    for(int i=0;i<int(m_NeighborhoodWater.size());++i) {
        auto& outlet=m_NeighborhoodWater[i];
        const auto center=outlet.serviceAnchor;
        std::vector<WalkTile> homes;
        for(const auto& resident:m_Residents)
            if(resident.waterOutlet==WaterOutletAddress(i) && resident.home>=0)
                homes.push_back(GetWorkSite(resident.home).access);
        auto valid=[&](WalkTile p) {
            if(!OutdoorOutletSpot(p) || used.count(p)) return false;
            for(auto home:homes) {
                if(home==p || abs(home[0]-p[0])+abs(home[1]-p[1])>kNeighborhoodWaterRange) return false;
                const auto route=VillagePath(home,p);
                if(route.empty() || route.size()>kNeighborhoodWaterRange+1) return false;
            }
            return true;
        };
        // A public tap must not sit in a patrol lane. Use the fixed patrol
        // envelope, so loading after a patrol stops cannot move the fixture.
        const auto exposed=[&](WalkTile p) {
            for(const auto& guard:m_Guards) {
                const auto a=guard.home,b=guard.patrol?guard.approach:a;
                const int dx=(std::max)(0,(std::max)((std::min)(a[0],b[0])-p[0],p[0]-(std::max)(a[0],b[0])));
                const int dy=(std::max)(0,(std::max)((std::min)(a[1],b[1])-p[1],p[1]-(std::max)(a[1],b[1])));
                if(dx*dx+dy*dy<=9) return true;
            }
            return false;
        };
        outlet.placed=false;
        WalkTile fallback{};bool haveFallback=false;
        for(int radius=0;radius<=kNeighborhoodWaterRange && !outlet.placed;++radius) {
            for(int dy=-radius;dy<=radius && !outlet.placed;++dy) {
                const int dx=radius-abs(dy);
                for(int side:{1,-1}) {
                    const WalkTile p={{center[0]+side*dx,center[1]+dy}};
                    if(side<0 && !dx) continue;
                    if(!valid(p)) continue;
                    if(exposed(p)) {
                        if(!haveFallback) {fallback=p;haveFallback=true;}
                        continue;
                    }
                    outlet.access=p;outlet.placed=true;used.insert(p);
                    break;
                }
            }
        }
        if(!outlet.placed && haveFallback) {
            outlet.access=fallback;outlet.placed=true;used.insert(fallback);
        }
    }
    // The final fixture positions (including fallback locations) define safe meeting points.
    AssignMarketVenues();
}

int PrototypeWorld::ReachableOutlet(int exact) const
{
    if(m_Interior.model>=0) return -1;
    int nearest=-1;
    float reach=WorldContent::MetresToTiles(1.5f)+.00001f;
    if(exact>=int(m_NeighborhoodWater.size())) return -1;
    const int end=exact<0?int(m_NeighborhoodWater.size()):exact+1;
    for(int i=exact<0?0:exact;i<end;++i) {
        const auto& outlet=m_NeighborhoodWater[i];
        if(!outlet.placed) continue;
        if(std::abs(outlet.access[0]-m_PlayerX)>=reach || std::abs(outlet.access[1]-m_PlayerY)>=reach) continue;
        const float dx=outlet.access[0]-m_PlayerX,dy=outlet.access[1]-m_PlayerY;
        const float distance=std::hypot(dx,dy);
        if(distance>=reach) continue;
        const int steps=(std::max)(1,int(std::ceil(distance/.1f)));
        bool clear=true;
        for(int step=1;step<=steps && clear;++step) {
            const float t=float(step)/steps;
            clear=CanWalk(m_PlayerX+dx*t,m_PlayerY+dy*t);
        }
        if(!clear) continue;
        nearest=i;
        reach=distance;
    }
    return nearest;
}

bool PrototypeWorld::TryFillWaterFromOutlet(int exact)
{
    const int index=ReachableOutlet(exact);
    if(index<0) return false;
    auto* nearest=&m_NeighborhoodWater[index];

    const int capacity=120-ResourceLoad();
    if(capacity<=0) {
        SetDialogue("[급수전] 배낭이 가득 찼습니다.");
        return true;
    }
    const int amount=TakeNeighborhoodWater(*nearest,capacity);
    if(amount==0) {
        SetDialogue("[급수전] 식수가 비었습니다. 보충될 때까지 기다리세요.");
        return true;
    }
    m_Resources[ItemArt::Water]+=amount;
    SetDialogue("[급수전] 식수 "+std::to_string(amount)+"회분을 배낭에 넣었습니다.");
    m_FeedbackItem=ItemArt::Water;
    m_Sounds.emit(GameSound::Cue::Refill);
    return true;
}
