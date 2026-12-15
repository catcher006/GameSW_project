#include "stdafx.h"
#include "WorldSimulationInternal.h"

bool PrototypeWorld::CanTalkToResident(int resident) const
{
    const auto& npc=m_Residents[resident];
    return npc.car<0 && npc.IsAutonomous() && npc.relationship>-25 && npc.rest!=ResidentRest::Sleeping &&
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
    if(resident.walking) resident.gaitPhase=0.f;
    resident.running=resident.walking=false;
    resident.stepDistance=0.f;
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
    LearnAddress(owner);
    auto& resident=m_Residents[owner];
    const bool atHome=HomeAddress(resident.interior)==address;
    if(!CanHost(resident) || (!atHome && !PlayerCanReach(resident))) {
        SetDialogue("[방문] 지금은 거주자가 응답할 수 없습니다.");return false;
    }
    if(resident.relationship<0 || !TrustedForPrivacy(resident)) {
        SetDialogue("[방문] 거주자가 문 앞에서 이야기하자고 합니다.");return false;
    }
    ClearGuestAccess();
    m_GuestHome=address;
    SetDialogue("[방문] 거주자가 이번 방문을 허락했습니다.");
    return true;
}

void PrototypeWorld::RequestGuestStorage(int owner)
{
    if(!RequireBackpack()) return;
    auto& resident=m_Residents[owner];
    if(m_GuestHome!=resident.home || !CanHost(resident) || !PlayerCanReach(resident) ||
       resident.relationship<50 || !TrustedForPrivacy(resident) || resident.pantry<2) {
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
    if(resident.warnedIntruder) {
        auto& s=resident.social;
        s.caution=SocialBound(s.caution+15,0);
        s.trust=SocialBound(s.trust-16);
        s.grievance=SocialBound(s.grievance+18,0);
        s.mood=SocialBound(s.mood-8);
        RememberPlayer(owner,SocialEvent::Trespass,-1,-12);
        ObserveSocialAction(owner,-3);
    }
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
       m_HomePolicy==HomePolicy::Restricted || IsIncapacitated() || m_Sleeping || !CanUseBackpack() ||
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
        if(resident.home<0 || resident.jobSite>=0 || resident.fatigue>=resident.restThreshold ||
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
        auto route=VillagePath(ResidentRouteStart(resident),access,10,nullptr,true);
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
            SetDialogue(std::string("[방문] ")+ResidentGivenName(visit.resident)+" 님이 거래를 제안했습니다. 필요한 물건 "+SocialItemName(visit.wantedItem)+"\n"+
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

void PrototypeWorld::ContextAction()
{
    if(Riding()) {StopTransit();return;}
    if(TransitOpen()) {DismissDialogue();return;}
    if(IsIncapacitated() || BackpackBusy()) return;
    if(m_Sleeping) {ToggleSleep();return;}
    if(m_ResidentPanel) {
        if(!ExchangeOpen()) ResidentAction(0);
        return;
    }
    DismissDialogue();
    if(AtInteriorDoor()) {
        if(!HandleHomeVisitor(false)) UseDoor(m_Interior);
        return;
    }
    // Recheck range at activation. A hovered pickup never falls through to a different object.
    if(m_Renderer && m_Renderer->FocusedLoot(this,HomeAddress(m_Interior),m_PlayerFloor).kind!=Renderer::PickKind::Empty) {
        CollectFocusedLoot();return;
    }
    const int vehicle=NearbyCar();
    if(vehicle>=0) {BoardCar(vehicle);return;}
    if(BackpackWithinReach() || FindNearbyRemains().index>=0) { QuickCollect();return; }
    if(CollectDrop()) return;
    if(m_Interior.model<0) for(int i=0;i<int(m_Guards.size());++i)
        if(CanSalvage(i)) {SalvageGuard(i);return;}
    const int supply=NearbySupply();
    if(supply>=0) {CollectSupply(supply);return;}
    if(NearWaterPoint()) {
        if((m_PumpState==PumpState::Repaired && m_WaterServings<8) ||
           (m_PumpState==PumpState::Diagnosed && m_Resources[ItemArt::Wood]>=2) ||
           (m_PumpState==PumpState::Operational && m_WaterServings<8 && m_PumpReserve &&
            (!m_WaterServings || m_Thirst>=99.f))) ServiceWaterPump();
        else Interact();
        return;
    }
    const auto door=FindInteriorEntrance();
    const auto* model=BuildingDoors::Get(door.model);
    if(model && !model->leaves.empty()) {Interact();return;}
    const int rest=NearbyRestFurniture();
    if(rest>=0) {ToggleSleep(rest);return;}
    const int cabinet=NearbyContainer();
    if(cabinet>=0) {OpenContainer(cabinet);return;}
    if(NearStorage()) {OpenStorage();return;}
    const int resident=FindNearbyResident();
    if(resident>=0) {OpenResidentMenu(resident);return;}
    if(ReachableOutlet()>=0 && TryFillWaterFromOutlet()) return;
    if(StarterItemsVisible() && (IsNearEquipmentCache() || FindNearbyItem()>=0)) {QuickCollect();return;}
    if(CurrentWorkSite()>=0) {UseSite();return;}
    Interact();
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
        UseDoor(target);
        return;
    }
    const int npc=FindResidentForAction();
    if(npc<0) {
        if(conversationOnly || m_ConversingResident>=0) SetDialogue("[대화] 같은 공간의 주민에게 가까이 가세요.");
        else QuickCollect(includeNearbyLoot);
        return;
    }
    TalkToResident(npc);
}

void PrototypeWorld::UseDoor(const InteriorTarget& target)
{
    const int address=HomeAddress(target);
    bool granted=false;
    const int owner=HomeResident(address);
    if(!IsInteriorDoorOpen(target.facility,target.index) && m_Interior.model<0 &&
       !IsPlayersHome(address) && owner>=0 && m_GuestHome!=address) {
        if(!RequestHomeEntry(address,owner)) return;
        granted=true;
        if(IsInteriorDoorOpen(target.facility,target.index)) return;
    }
    const unsigned key=DoorKey(target.facility,target.index);
    const bool opening=!IsInteriorDoorOpen(target.facility,target.index);
    const float progress=DoorProgress(target.facility,target.index);
    const float direction=DoorDirection(target);
    if(DoorSweepBlocked(target,progress*direction,opening?direction:0.f)) {
        const auto feet=InteriorLocalPosition(target,m_PlayerX,m_PlayerY,m_PlayerElevation);
        SetDialogue(BuildingDoors::Sweeps(target.model,feet,progress*direction,opening?direction:0.f)?
            "[문] 문이 이쪽으로 움직입니다. 한 걸음 뒤로 물러나 E를 누르세요.":
            "[문] 주민이 문을 지나고 있습니다. 잠시 후 다시 시도하세요.");
        return;
    }
    m_InteriorDoors[key]={target,progress,opening,direction};
    const auto* assembly=BuildingDoors::Get(target.model);
    using C=GameSound::Cue;
    m_Sounds.emit(assembly && assembly->style==BuildingDoors::Style::Slide?(opening?C::Slide:C::SlideClose):
        assembly && assembly->style==BuildingDoors::Style::Shutter?C::Shutter:opening?C::Door:C::Latch);
    if(!granted) DismissDialogue();
}

void PrototypeWorld::TalkToResident(int npc)
{
    if(m_Residents[npc].machineRecovery>0.f) {
        SetDialogue("["+std::string(ResidentGivenName(npc))+"] 부상 회복 중 · Alt+클릭으로 응급 처치");
        return;
    }
    if(!CanTalkToResident(npc)) {
        m_Sounds.emit(GameSound::Cue::Refuse);
        SetDialogue(m_Residents[npc].relationship<=-25?"[대화] 주민이 대화를 거절했습니다.":
            "[대화] 주민이 지금은 대화할 수 없습니다.");
        return;
    }
    auto& resident=m_Residents[npc];
    const bool rapid=resident.social.lastTalk>=0.f && m_WorldSeconds-resident.social.lastTalk<2.f;
    RecordConversation(npc);
    const bool declined=resident.social.history[0].event==SocialEvent::Interrupted;
    if(!declined) FaceResidentTowardPlayer(resident);
    if(rapid || declined) {
        m_Sounds.emit(GameSound::Cue::Curt);
        SetDialogue("["+std::string(ResidentGivenName(npc))+"] "+
            (declined?"지금은 혼자 있고 싶어. 잠깐만 시간을 줘.":"방금 하던 얘기에 더할 말은 없어.")+
            "\n"+SocialSummary(npc,false),declined?-1:npc);
        return;
    }
    m_Sounds.emit(resident.relationship>=25?GameSound::Cue::Warm:
        resident.relationship<0?GameSound::Cue::Curt:GameSound::Cue::Talk);
    PrintGeneratedNpcDialogue(npc);
}

void PrototypeWorld::HelpResident(bool parts)
{
    if(!RequireBackpack()) return;
    const int index=FindResidentForAction();
    if(index<0) {SetDialogue("[인계] 물건을 건넬 주민에게 가까이 가세요.");return;}
    int given=0;
    std::string names;
    for(int item:{ItemArt::Wood,ItemArt::Crop,ItemArt::Scrap,ItemArt::MachinePart}) {
        if(parts!=(item==ItemArt::Scrap || item==ItemArt::MachinePart) || m_Resources[item]<=0) continue;
        if(!TransferToResident(index,item)) continue;
        if(given++) names+=" · ";
        names+=SocialItemName(item);
        if(!parts) break;
    }
    if(!given) {
        SetDialogue("[인계] 물품이 없거나 지금은 받지 않습니다. I로 필요한 물품을 확인하세요.");
        return;
    }
    SetDialogue("[인계] "+names+" 전달\n"+SocialSummary(index,false));
}

void PrototypeWorld::ExchangeCrop(bool request)
{
    if(!RequireBackpack()) return;
    const int i=FindResidentForAction();
    if(i<0) {SetDialogue("[작물 인계] 주민 가까이에서 사용하세요."); return;}
    auto& npc=m_Residents[i];
    if(request) {
        if(npc.debtOverdue || npc.social.cropDebt>=3) {SetDialogue("[작물 요청] 빌린 작물부터 돌려주세요. Ctrl+Y 반환");return;}
        if(!CanTalkToResident(i) || npc.relationship<0 || !TrustedForPrivacy(npc) || npc.belongings[5]<2 || ResourceLoad()>=120) {
            SetDialogue("[작물 요청] 주민에게 여분이 있고 관계와 배낭 공간이 충분해야 합니다."); return;
        }
        --npc.belongings[5]; ++m_Resources[5];
        if(!npc.social.cropDebt) npc.cropDue=m_WorldSeconds+2.f*DayLighting::SecondsPerDay;
        ++npc.social.cropDebt;
    } else {
        if(!m_Resources[5]) {SetDialogue("[작물 인계] 배낭에 작물이 없습니다."); return;}
        if(!TransferToResident(i,ItemArt::Crop)) {SetDialogue("[작물 인계] 지금은 더 받을 수 없습니다.");return;}
    }
    ShowVillage();
}

void PrototypeWorld::OpenResidentMenu(int resident,bool exchange)
{
    if(resident<0 || resident>=int(m_Residents.size()) || !PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[주민] 같은 층에서 가까이 다가가세요.");return;
    }
    const auto& n=m_Residents[resident];
    if(!CanTalkToResident(resident)) {TalkToResident(resident);return;}
    if(exchange && !RequireBackpack()) return;
    if(exchange && n.debtOverdue) {SetDialogue("[거래 거절] 연체된 작물부터 돌려주세요. Ctrl+Y 반환");return;}
    if(exchange && n.theftWitnessed && n.missingItem>=0) {
        SetDialogue("[거래 거절] 가져간 물건을 먼저 돌려주세요. 집 수납장 앞에서 Alt+V");return;
    }
    if(exchange && n.relationship<0) {
        SetDialogue("[거래 거절] 아직 당신을 믿기 어려워요. 먼저 지난 일을 해결해 주세요.");return;
    }
    if(exchange && !CanHost(n)) {
        SetDialogue("[거래 거절] 지금은 거래하기 어렵습니다. 주민의 상태와 관계를 확인하세요.");return;
    }
    const int wanted=CurrentRequest(resident);
    SetDialogue(std::string(ResidentGivenName(resident))+"   ·   "+ResidentTaskNote(resident)+
        (wanted<0?std::string{}:"   ·   필요  "+std::string(SocialItemName(wanted)))+
        (n.social.trust<0?"   ·   경계함":n.social.trust>=6?"   ·   신뢰함":""),resident);
    // The panel draws its own controls instead of the generic page footer.
    m_ResidentPanel=exchange?2:1;
    m_TeachOffer=false;
    m_TradeBalance.fill(0);
    m_DialogueRemaining=exchange?90.f:12.f;
    ++m_BagRevision;
}

void PrototypeWorld::ResidentAction(int choice)
{
    const int i=m_ConversingResident;
    if(!ResidentMenuOpen() || i<0 || !PlayerCanReach(m_Residents[i])) {DismissDialogue();return;}
    switch(choice) {
    case 0: TalkToResident(i);break;
    case 1: OpenResidentMenu(i,true);break;
    case 2: ShowVillage();break;
    case 3: OfferFirstAid(i);break;
    case 4: {
        if(!RequireBackpack()) return;
        const int request=CurrentRequest(i);
        if(request<0) {SetDialogue("[지원] 지금은 요청한 물품이 없습니다.");break;}
        if(!m_Resources[request]) {SetDialogue("[지원] "+std::string(SocialItemName(request))+" 1개가 필요합니다.");break;}
        if(TransferToResident(i,request))
            SetDialogue("[지원] "+std::string(SocialItemName(request))+" 1개를 전달했습니다.\n"+SocialSummary(i,false));
        else SetDialogue("[지원] 지금은 해당 물품을 받기 어렵습니다.");
        break;
    }
    default: DismissDialogue();
    }
}
