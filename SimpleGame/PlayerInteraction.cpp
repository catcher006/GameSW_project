#include "stdafx.h"
#include "WorldSimulationInternal.h"

void PrototypeWorld::ToggleSleep(int furnitureIndex)
{
    if(IsIncapacitated()) return;
    if(m_Sleeping) {RestEndSound();m_Sleeping=false; m_WakeAt=0; SetDialogue("[수면] 잠에서 깼습니다.");return;}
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
    m_Sounds.emit(m_SleepOnSofa?GameSound::Cue::Sit:GameSound::Cue::Bedding);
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
    ConsumeFeedback(food);
    m_FeedbackItem=food;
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
