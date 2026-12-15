#include "stdafx.h"
#include "WorldSimulationInternal.h"

void PrototypeWorld::FinishResidentWork(ResidentNpc& npc)
{
    ++npc.workDone;
    if(npc.role==2 && npc.workDone%3==0)
    {
        ++m_Villages[npc.village].improvements;
        RecordMonitorEvent(npc.village,"development","마을 기술 개선이 진행되었습니다.",MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
    }
}

float PrototypeWorld::PhysicalEffort(float base) const
{
    return base*(m_Thirst<kLowNeed?1.5f:1.f)*(m_InjurySite==1 && m_WoundRestRemaining>0.f?1.25f:1.f);
}

void PrototypeWorld::ApplyPlayerDamage(float amount)
{
    if(IsIncapacitated()) return;
    if(amount>0) {
        if(amount>=1.f && !m_Bleeding) m_Sounds.emit(GameSound::Cue::Hurt);
        m_Stress=fminf(100.f,m_Stress+amount*.6f);
        if(amount>=1.f) CancelCrafting();
    }
    m_Health=fmaxf(0.f,m_Health-amount);
    if(!IsIncapacitated()) return;

    m_Sleeping=false;m_WakeAt=0.f;
    m_PlayerVelocity={};
}

int PrototypeWorld::FindSuccessor() const
{
    const int district=MonitoringDistrictAt(m_PlayerX,m_PlayerY);
    const int city=MonitoringCityForDistrict(district);
    int selected=-1;
    std::tuple<bool,int,float,int> best;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& npc=m_Residents[i];
        if(!npc.IsAutonomous()) continue;
        const int location=MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village);
        const int tier=location==district?0:MonitoringCityForDistrict(location)==city?1:2;
        const bool threatened=npc.threatWait>0.f || npc.machineRecovery>0.f ||
            (i<int(m_ResidentThreats.size()) && m_ResidentThreats[i]>=0);
        const auto score=std::make_tuple(threatened,tier,std::hypot(npc.worldX-m_PlayerX,npc.worldY-m_PlayerY),i);
        if(selected<0 || score<best) {selected=i;best=score;}
    }
    return selected;
}

void PrototypeWorld::MoveResidentPossessions(ResidentNpc& npc,PlayerInventory& items,PersonalLockers& lockers)
{
    std::copy(npc.belongings.begin(),npc.belongings.end(),items.begin());
    items[ItemArt::Water]=npc.drinkingWater;
    items[ItemArt::Ration]=npc.meals;
    items[ItemArt::Seed]=npc.hasCropSeed?1:0;
    npc.belongings.fill(0);
    npc.drinkingWater=npc.meals=0;
    npc.hasCropSeed=false;

    if(npc.home>=0 && (npc.homeWater || npc.pantry ||
       std::any_of(npc.homeSupplies.begin(),npc.homeSupplies.end(),[](int count){return count>0;}))) {
        auto& home=lockers[npc.home];
        std::copy(npc.homeSupplies.begin(),npc.homeSupplies.end(),home.begin());
        home[ItemArt::Crop]+=npc.pantry;
        home[ItemArt::Water]=npc.homeWater;
    }
    npc.homeSupplies.fill(0);
    npc.pantry=npc.homeWater=0;
    npc.crateOrderPending=false;
    npc.crateWorkshop=-1;
    npc.jobSite=-1; npc.jobTask=LeavingShop; npc.jobProgress=0.f;
    npc.workRoute.clear();
    npc.workDestination=-1;
    npc.rest=ResidentRest::Awake;
    npc.walking=npc.running=false;
}

void PrototypeWorld::ApplyResidentHit(int resident,float damage)
{
    auto& npc=m_Residents[resident];
    if(!npc.IsAutonomous()) return;
    const bool reportHit=npc.machineRecovery<=0.f;
    npc.health=fmaxf(0.f,npc.health-damage);
    if(npc.health>0 && damage>0) SpatialSound(GameSound::Cue::Wounded,npc.worldX,npc.worldY,4.f);
    if(npc.health>0.f) {
        npc.machineRecovery=8.f;
        if(npc.health<=76.f && npc.woundAge==0.f) npc.woundAge=.01f;
        if(reportHit) RecordMonitorEvent(npc.village,"machine_attack","경비 로봇에 맞은 주민이 잠시 쉬고 있습니다.",
            MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
        return;
    }
    FinishResidentDeath(resident,GuardInjury);
}

bool PrototypeWorld::SeekResidentAid(int resident)
{
    auto& patient=m_Residents[resident];
    if(patient.nextAidCheck>m_WorldSeconds) return false;
    patient.nextAidCheck=m_WorldSeconds+5.f;
    auto treat=[&](int& stock) {
        --stock;
        patient.woundAge=0.f;
        patient.health=fminf(100.f,patient.health+8.f);
        patient.machineRecovery=fminf(2.f,patient.machineRecovery);
    };
    if(patient.belongings[ItemArt::MedicalSupplies]>0) {
        treat(patient.belongings[ItemArt::MedicalSupplies]);
        return true;
    }
    if(patient.home>=0 && patient.homeSupplies[ItemArt::MedicalSupplies]>0 &&
       HomeAddress(patient.interior)==patient.home && patient.floor==0) {
        treat(patient.homeSupplies[ItemArt::MedicalSupplies]);
        return true;
    }
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& medic=m_Residents[i];
        if(i==resident || medic.village!=patient.village || !medic.IsAutonomous() ||
           medic.rest!=ResidentRest::Awake || medic.woundAge>0 || medic.machineRecovery>0 ||
           medic.threatWait>0 || medic.belongings[ItemArt::MedicalSupplies]<=0 ||
           (size_t(i)<m_ResidentThreats.size() && m_ResidentThreats[i]>=0)) continue;
        const float gap=std::hypot(medic.worldX-patient.worldX,medic.worldY-patient.worldY);
        if(gap>WorldContent::MetresToTiles(2.f) || ResidentAffinity(i,resident)+medic.generosity<30 ||
           !CanReachResident({medic.worldX,medic.worldY,medic.elevation,medic.floor,
                              medic.usesBuildingSurface,medic.interior},patient,gap)) continue;
        treat(medic.belongings[ItemArt::MedicalSupplies]);
        ShareAidMemory(resident,i,ItemArt::MedicalSupplies);
        RecordMonitorEvent(patient.village,"resident_aid","이웃이 의료 소모품을 사용해 다친 주민을 돌봤습니다.");
        return true;
    }
    return false;
}

void PrototypeWorld::UpdateResidentHealth(int resident,float dt)
{
    auto& npc=m_Residents[resident];
    if(!npc.IsAutonomous() || dt<=0.f) return;
    constexpr float hour=DayLighting::SecondsPerHour;
    // Integrate only the fraction of this step beyond each grace period.
    const auto excess=[dt](float elapsed,float grace) {
        return (std::min)(dt,(std::max)(0.f,elapsed-grace));
    };
    npc.dryTime=npc.hydration<=0.f && !npc.drinkingWater?npc.dryTime+dt:0.f;
    npc.hungryTime=npc.hunger>=ResidentNpc::MealHunger && !npc.meals && !npc.belongings[ItemArt::Crop]?
        npc.hungryTime+dt:0.f;
    if(npc.woundAge>0.f && !SeekResidentAid(resident)) npc.woundAge+=dt;
    const float thirst=excess(npc.dryTime,6.f*hour)*4.f/hour;
    const float hunger=excess(npc.hungryTime,24.f*hour)*1.f/hour;
    const float wound=excess(npc.woundAge,12.f*hour)*1.5f/hour;
    npc.health=fmaxf(0.f,npc.health-thirst-hunger-wound);
    if(npc.health<=0.f) {
        FinishResidentDeath(resident,thirst>=hunger && thirst>=wound?Dehydration:wound>hunger?Infection:Starvation);
        return;
    }
    if(npc.rest==ResidentRest::Sleeping && !npc.dryTime && !npc.hungryTime && !npc.woundAge)
        npc.health=fminf(100.f,npc.health+dt*kSleepHealingPerSecond);
}

void PrototypeWorld::FinishResidentDeath(int resident,DeathReason reason)
{
    auto& npc=m_Residents[resident];
    if(npc.diedAt>=0.f || npc.wasPlayer || npc.health>0.f) return;
    if(npc.car>=0) ReleaseCar(npc.car,false);
    npc.deathCause=reason;
    m_MapDirty=true;
    npc.cropDue=-1.f;npc.debtOverdue=false;
    npc.social.cropDebt=0;npc.social.requestedItem=-1;npc.social.promisedUntil=-1.f;
    npc.diedAt=m_WorldSeconds;
    SpatialSound(GameSound::Cue::LastBreath,npc.worldX,npc.worldY,4.f);
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& friendNpc=m_Residents[i];
        if(!friendNpc.IsAutonomous()) continue;
        auto found=m_PeerMemories.find({i,resident});
        if(found!=m_PeerMemories.end()) found->second.social.cropDebt=0;
        auto reverse=m_PeerMemories.find({resident,i});
        if(reverse!=m_PeerMemories.end()) reverse->second.social.cropDebt=0;
        if(found==m_PeerMemories.end() || !HasPersonalBond(found->second)) continue;
        friendNpc.lostFriend=resident;
        friendNpc.mournUntil=m_WorldSeconds+DayLighting::SecondsPerDay;
    }
    if(m_ConversingResident==resident || m_PendingBarter.resident==resident) DismissDialogue();
    if(npc.retreatGuard>=0) npc.retreatGuard=-1;
    if(m_HomeVisitor.resident==resident) FinishHomeVisit();
    if(m_GuestHome>=0 && m_GuestHome==npc.home) ClearGuestAccess();
    auto& shop=m_CityWorkshops[npc.village];
    if(shop.worker==resident && shop.oreOrder==OreOrder::Pending)
        SettleOreOrder(shop,m_PlayerLockers[shop.site]);
    Remains body;
    body.resident=resident;
    body.body=body.bag={npc.worldX,npc.worldY,npc.elevation,npc.floor,npc.usesBuildingSurface,npc.interior};
    body.hadBackpack=true;
    body.discovery=npc.personalKnowledge;
    body.weapons=npc.weapons;
    body.weapons.reloading=false;body.weapons.reloadRemaining=0.f;
    npc.weapons={};
    if(npc.cropPlot.stage!=CropStage::Empty) body.plots.emplace_back(npc.field,npc.cropPlot);
    npc.cropPlot={};
    MoveResidentPossessions(npc,body.items,body.lockers);
    m_Remains.push_back(std::move(body));
    if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[resident])) actor->SetEnabled(false);
    if(shop.worker==resident && shop.site>=0) {
        for(int i=0;i<int(m_Residents.size());++i) {
            const auto& candidate=m_Residents[i];
            if(!candidate.IsAutonomous() || candidate.village!=npc.village || candidate.personalKnowledge<=0 ||
               candidate.jobSite>=0 || candidate.crateOrderPending || candidate.home<0 ||
               VillagePath(WorkAccess(candidate.home),WorkAccess(shop.site),100).empty()) continue;
            shop.worker=i;
            ReconsiderResidentWork(i);
            RecordMonitorEvent(npc.village,"workshop_inherited","기술을 배운 이웃이 공방 담당을 이어받았습니다.");
            break;
        }
    }
    static const char* causes[]={"원인 미상","경비 로봇에 의한 부상","탈수","굶주림","상처 감염"};
    RecordMonitorEvent(npc.village,"resident_died",std::string(ResidentGivenName(resident))+" 사망 · "+causes[reason],
        MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
}

// Keep deceased IDs intact for estates, memories and succession records.
void PrototypeWorld::AppendResident(int source)
{
    auto& old=m_Residents[source];
    ResidentNpc n{};
    n.home=old.home;n.field=old.field;n.role=old.role;n.village=old.village;
    n.foodSupply=old.foodSupply;n.market=old.market;
    const auto door=WorkAccess(n.home);
    n.worldX=n.goalX=float(door[0]);n.worldY=n.goalY=float(door[1]);
    n.meals=1;n.drinkingWater=1;n.social.agedAt=m_WorldSeconds;
    const auto traits=WorldContent::UrbanHash(m_WorldSeed^uint32_t(m_Residents.size())*0x9e3779b9u);
    n.restThreshold=55.f+float(traits&255u)*(30.f/255.f);
    n.generosity=int((traits>>8u)&255u)*100/255;
    old.replaced=true;
    m_ArrivalSources.push_back(source);
    m_Residents.push_back(std::move(n));
}

bool PrototypeWorld::FillVacancy(bool advance)
{
    int selected=-1;
    float earliest=0.f;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& old=m_Residents[i];
        if(old.health>0 || old.replaced || old.home<0 || old.diedAt<0 || old.home==PlayerHome()) continue;
        const float due=old.diedAt+DayLighting::SecondsPerDay;
        if((!advance && due>m_WorldSeconds) || (selected>=0 && earliest<=due) || HomeResident(old.home)>=0) continue;
        const auto door=WorkAccess(old.home);
        if(!CanWalk(float(door[0]),float(door[1])) ||
           (!advance && hypotf(m_PlayerX-door[0],m_PlayerY-door[1])<5.f)) continue;
        selected=i;earliest=due;
    }
    if(selected<0) return false;
    if(advance) m_WorldSeconds=fmaxf(m_WorldSeconds,earliest);
    AppendResident(selected);
    const auto& npc=m_Residents.back();
    m_ResidentActors.push_back(m_SceneGraph.AddActor(ActorType::Resident,npc.worldX,npc.worldY));
    m_MapDirty=true;
    RecordMonitorEvent(npc.village,"resident_arrived",std::string(ResidentGivenName(int(m_Residents.size())-1))+" 입주");
    return true;
}

void PrototypeWorld::ResolvePlayerDeath()
{
    if(!IsIncapacitated() || m_WorldEnded) return;
    if(Riding()) ReleaseCar(m_Riding,false);
    int successor=FindSuccessor();
    if(successor<0 && FillVacancy(true)) successor=FindSuccessor();
    if(successor>=0 && m_Residents[successor].car>=0) ReleaseCar(m_Residents[successor].car,false);
    Remains body;
    body.resident=m_ControlledResident;
    body.body={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    body.bag=BackpackOnGround()?m_BackpackGround:body.body;
    body.hadBackpack=true;
    body.items=m_Resources;
    body.age=m_Age;body.storedAge=std::move(m_StoredAge);
    m_Age={};m_StoredAge.clear();
    body.lamps=RemoveLamps(m_Resources[ItemArt::Flashlight]);
    body.lockerLamps=std::move(m_LockerLamps);
    m_LockerLamps.clear();
    body.toolUses=m_ToolUses;body.drillUses=m_DrillUses;
    m_ToolUses=kPickLife;m_DrillUses=kDrillLife;
    m_Outfit=-1;m_Boots=false;m_HandTool=-1;m_GestureEnd=0.f;m_FlashlightOn=false;m_FlashlightCharge=0.f;
    m_Recipe=m_InterruptedRecipe=-1;m_CookUntil=m_InterruptedSeconds=0.f;
    for(auto& shop:m_CityWorkshops) SettleOreOrder(shop,body.items);
    body.lockers=std::move(m_PlayerLockers);
    // The former home becomes an estate. Public shelves remain in the world.
    const int home=PlayerHome();
    for(auto it=m_Containers.begin();it!=m_Containers.end();) {
        if(it->first.first/17!=home) {++it;continue;}
        auto& box=it->second;
        for(int i=0;i<ItemArt::Count;++i) if(const int count=box.items[i]) {
            auto& amount=body.lockers[home][i];
            auto& age=body.storedAge[home];
            if(ShelfDays(i)) {
                age.Sync(i,amount);
                box.age.Move(i,count,count,&age);
            } else age[i]=fmaxf(age[i],box.age[i]);
            amount+=count;
        }
        if(!box.lamps.empty()) {
            auto& lamps=body.lockerLamps[home];
            lamps.insert(lamps.end(),box.lamps.begin(),box.lamps.end());
        }
        it=m_Containers.erase(it);
    }
    m_PlayerLockers.clear();
    body.weapons=m_Weapons;
    body.weapons.reloading=false;
    body.weapons.reloadRemaining=0.f;
    body.gatheringTool=m_HasGatheringTool;
    body.drill=m_HasDrill;
    body.knowledge=m_Knowledge;
    body.discovery=m_PlayerDiscovery;
    body.morse=m_KnowsMorse;
    body.english=m_KnowsEnglish;
    for(int i=0;i<int(m_Facilities.size());++i) {
        auto& site=m_Facilities[i];
        if(site.studied) {body.studiedSites.push_back(i);site.studied=false;}
        if(site.storedCrops>0) {
            body.storedAge[i].Sync(ItemArt::Crop,body.lockers[i][ItemArt::Crop]);
            m_CrateAge[i].Move(ItemArt::Crop,site.storedCrops,site.storedCrops,&body.storedAge[i]);
            m_CrateAge.erase(i);
            body.lockers[i][ItemArt::Crop]+=site.storedCrops;
            site.storedCrops=0;
        }
        if(site.playerCropPlot.stage!=CropStage::Empty) {
            body.plots.emplace_back(i,site.playerCropPlot);
            site.playerCropPlot={};
        }
    }
    for(int i=0;i<int(m_Buildings.size());++i) {
        auto& site=m_Buildings[i];
        const int address=int(m_Facilities.size())+i;
        if(site.studied) {body.studiedSites.push_back(address);site.studied=false;}
        if(site.storedCrops>0) {
            body.storedAge[address].Sync(ItemArt::Crop,body.lockers[address][ItemArt::Crop]);
            m_CrateAge[address].Move(ItemArt::Crop,site.storedCrops,site.storedCrops,&body.storedAge[address]);
            m_CrateAge.erase(address);
            body.lockers[address][ItemArt::Crop]+=site.storedCrops;
            site.storedCrops=0;
        }
    }
    m_Remains.push_back(std::move(body));
    if(m_ControlledResident>=0) {
        m_Residents[m_ControlledResident].health=0.f;
        m_Residents[m_ControlledResident].diedAt=m_WorldSeconds;
    }
    // A successor is not liable for the previous person's unpaid restitution.
    for(auto& owner:m_Residents) {
        owner.missingItem=-1;owner.thefts=0;
        owner.cropDue=-1.f;owner.debtOverdue=false;
        owner.theftWitnessed=owner.noticedLoss=false;
    }

    m_Destination={};
    m_VitalLog.clear();
    m_FirstSteps=0;
    m_Notices.clear();
    m_MapDirty=true;
    m_Resources.fill(0);
    m_Weapons={};
    m_HasGatheringTool=m_HasDrill=false;
    m_Knowledge.fill(0);
    m_PlayerDiscovery=0;
    m_KnowsMorse=m_KnowsEnglish=false;
    m_CrateWorkshop=-1;
    m_Sleeping=m_Bleeding=m_Wrapped=false;m_InjurySite=0;m_WakeAt=0;
    m_WoundRestRemaining=0.f;
    m_PlayerVelocity={};
    m_PlayerMoving=false;
    m_PlayerMotion=PlayerMotion::Idle;
    m_PlayerPoseSpeed=m_PlayerGaitPhase=m_PlayerIdlePhase=m_PlayerEntryDistance=0.f;
    m_MoveLeft=m_MoveRight=m_MoveUp=m_MoveDown=m_RunHeld=false;
    m_BackpackState=BackpackState::Worn;
    m_BackpackAction=m_BackpackSettle=0.f;
    ClearGuestAccess();
    m_HomeSpots={};
    m_HomeLayoutOpen=false;
    m_HomePolicy=HomePolicy::ByPermission;
    if(m_HomeVisitor.resident==successor) m_HomeVisitor={};
    else FinishHomeVisit();
    m_NextHomeVisit=m_WorldSeconds+90.f;
    for(auto& guard:m_Guards) {
        if(guard.state==GuardState::Windup || guard.flash>0.f) {
            for(int& id:guard.struck) if(id==PlayerTarget) id=NoTarget;else if(id==successor) id=PlayerTarget;
            continue;
        }
        if(guard.target==PlayerTarget) {
            guard.target=NoTarget;
            if(guard.state!=GuardState::Recovering) {
                guard.state=GuardState::Idle;
                guard.timer=0.f;
            }
        } else if(successor>=0 && guard.target==successor) guard.target=PlayerTarget;
    }
    if(successor<0) {
        m_WorldEnded=true;
        SetDialogue("[생존 종료] 살아 있는 주민이 없습니다. F9 저장 불러오기 · N 새 게임");
        return;
    }
    auto& npc=m_Residents[successor];
    ChangeSocialIdentity(successor);
    m_ControlledResident=successor;
    npc.wasPlayer=true;
    m_Weapons=npc.weapons;npc.weapons={};
    if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[successor])) actor->SetEnabled(false);
    m_PlayerX=npc.worldX;
    m_PlayerY=npc.worldY;
    m_PlayerElevation=npc.elevation;
    m_PlayerFloor=npc.floor;
    m_PlayerUsesBuildingSurface=npc.usesBuildingSurface;
    m_Interior=npc.interior;
    m_PlayerFacing=npc.facing;
    m_PlayerYaw=PlayerMotion::FacingAngle(npc.facing);
    const float offset=WorldContent::ProjectedHeight(m_PlayerElevation)/(2.f*WorldContent::kTileHalfHeightPixels);
    m_CameraX=m_PlayerX+offset;
    m_CameraY=m_PlayerY+offset;
    m_Health=npc.health;
    m_Thirst=npc.hydration;
    m_Fatigue=npc.fatigue;
    m_Satiety=100.f*(1.f-npc.hunger/ResidentNpc::MealHunger);
    m_Stamina=100.f;
    m_Contamination=0.f;
    m_Stress=m_RecreationReady=m_Wetness=m_Chill=0.f;
    m_GatherReadyAt=m_WorldSeconds;
    m_PlayerDiscovery=npc.personalKnowledge;
    if(npc.field>=0) m_Facilities[npc.field].playerCropPlot=npc.cropPlot;
    npc.cropPlot={};
    MoveResidentPossessions(npc,m_Resources,m_PlayerLockers);
    RecordMonitorEvent(npc.village,"player_succeeded",std::string(ResidentGivenName(successor))+"의 삶을 이어갑니다.");
    const auto& location=m_Remains.back().body;
    SetDialogue("[주민 계승] "+std::string(ResidentGivenName(successor))+"의 삶을 이어갑니다.\n"+
        (npc.home>=0?"내 거처: "+WorkSiteAddress(npc.home)+"\n":std::string{})+
        std::string(ResidentGivenName(m_Remains.back().resident))+"의 마지막 위치 "+std::to_string(int(std::lround(location.x)))+", "+
        std::to_string(int(std::lround(location.y)))+" · 현장에서 F로 소지품 회수");
}

bool PrototypeWorld::HasResidentPowerOrder(int resident) const
{
    const auto& npc=m_Residents[resident];
    const auto& shop=m_CityWorkshops[npc.village];
    return resident==shop.worker && shop.site>=0 && npc.personalKnowledge>0 &&
        (shop.stage==WorkshopStage::ShaftOrdered || shop.stage==WorkshopStage::Powered);
}

void PrototypeWorld::RememberExchange(int first,int second,int firstReceived,int secondReceived)
{
    for(int actor:{first,second}) {
        m_Residents[actor].activity=15;m_Residents[actor].activityStart=m_WorldSeconds;
        const int peer=actor==first?second:first;
        const int prior=ResidentAffinity(actor,peer);
        auto& entry=m_PeerMemories[{actor,peer}];
        auto& memory=entry.social;
        const bool reward=memory.lastTrade<0.f ||
            m_WorldSeconds-memory.lastTrade>=DayLighting::SecondsPerDay;
        entry.liking=SocialBound(prior+int(reward));
        if(reward) {
            memory.trust=SocialBound(memory.trust+1);
            memory.lastTrade=m_WorldSeconds;
        }
        Remember(memory,SocialEvent::Trade,actor==first?firstReceived:secondReceived,
                 m_WorldSeconds,entry.liking-prior);
    }
}

bool PrototypeWorld::TryShareWorkMaterial(int requester,int item)
{
    auto& worker=m_Residents[requester];
    if(item==ItemArt::Wood) {
        if(!worker.crateOrderPending || worker.belongings[item]>=kCrateWood) return false;
    } else if((item!=ItemArt::MachinePart && item!=ItemArt::Scrap) ||
              !HasResidentPowerOrder(requester) || worker.belongings[item]>=kWorkshopMaterialCost) return false;
    if(worker.jobSite>=0 || worker.rest!=ResidentRest::Awake ||
       m_CityWorkshops[worker.village].stage<WorkshopStage::Powered ||
       worker.nextMaterialRequestAt>m_WorldSeconds || worker.homeSupplies[item]>0) return false;
    worker.nextMaterialRequestAt=m_WorldSeconds+4.f;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& donor=m_Residents[i];
        if(i==requester || !donor.IsAutonomous() || donor.village!=worker.village ||
           donor.belongings[item]<=1 || donor.rest!=ResidentRest::Awake ||
           donor.machineRecovery>0.f || donor.threatWait>0.f || donor.jobSite>=0 ||
           (size_t(i)<m_ResidentThreats.size() && m_ResidentThreats[i]>=0)) continue;
        if(item==ItemArt::Wood && donor.crateOrderPending && donor.belongings[item]<=kCrateWood) continue;
        const auto distance=std::hypot(worker.worldX-donor.worldX,worker.worldY-donor.worldY);
        if(distance>WorldContent::MetresToTiles(3.f)) continue;
        const int affinity=ResidentAffinity(i,requester);
        if(affinity<0) continue;
        if(!CanReachResident({worker.worldX,worker.worldY,worker.elevation,worker.floor,
               worker.usesBuildingSurface,worker.interior},donor,distance)) continue;
        const bool thirsty=donor.hydration<35.f;
        const bool hungry=donor.hunger>=ResidentNpc::MealHunger;
        if(thirsty || hungry) {
            // Keep the worker's last ration and let the donor consume personal supplies first.
            if(worker.hydration<35.f || worker.hunger>=ResidentNpc::MealHunger ||
               (thirsty && (donor.drinkingWater || worker.drinkingWater<2)) ||
               (!thirsty && (donor.meals || donor.belongings[ItemArt::Crop] ||
                             worker.belongings[ItemArt::Crop]<2))) continue;
            int& payment=thirsty?worker.drinkingWater:worker.belongings[ItemArt::Crop];
            int& received=thirsty?donor.drinkingWater:donor.belongings[ItemArt::Crop];
            --payment; ++received;
            --donor.belongings[item]; ++worker.belongings[item];
            RememberExchange(i,requester,thirsty?ItemArt::Water:ItemArt::Crop,item);
            RecordMonitorEvent(worker.village,"resident_work_trade",
                std::string(thirsty?"식수":"작물")+" 1개와 "+SocialItemName(item)+" 1개를 교환했습니다.");
            return true;
        }
        // Gifts depend on generosity. A fair exchange already meets a need.
        if(donor.generosity+affinity<70) continue;
        --donor.belongings[item];
        ++worker.belongings[item];
        ShareAidMemory(requester,i,item);
        RecordMonitorEvent(worker.village,"resident_work_shared","주민이 이웃에게 작업에 필요한 "+
            std::string(SocialItemName(item))+" 1개를 건넸습니다.");
        return true;
    }
    return false;
}

void PrototypeWorld::ConsiderStorageProject(int index)
{
    auto& npc=m_Residents[index];
    const auto& shop=m_CityWorkshops[npc.village];
    if(shop.stage<WorkshopStage::Powered || shop.site<0 || npc.home<0 || npc.crateOrderPending ||
       npc.jobSite>=0 || npc.rest!=ResidentRest::Awake || npc.hydration<35.f ||
       npc.fatigue>=npc.restThreshold || npc.nextMaterialRequestAt>m_WorldSeconds ||
       npc.pantry<npc.personalCrates*12 || npc.personalCrates>=2 || npc.belongings[ItemArt::Crop]<=2 ||
       HasResidentPowerOrder(index) || shop.oreOrder==OreOrder::Pending) return;
    npc.nextMaterialRequestAt=m_WorldSeconds+8.f;
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    if(hour<7.f || hour>=19.f) return;
    int workshop=npc.crateWorkshop;
    if(workshop<0) {
        // A nearby trained neighbor can demonstrate a known crate plan, not invent it.
        for(int i=0;i<int(m_Residents.size());++i) {
            const auto& tutor=m_Residents[i];
            if(i==index || !tutor.IsAutonomous() || tutor.village!=npc.village || tutor.crateWorkshop<0 ||
               tutor.personalCrates<1 || tutor.machineRecovery>0.f || tutor.threatWait>0.f ||
               tutor.rest!=ResidentRest::Awake || tutor.jobSite>=0) continue;
            const auto distance=std::hypot(npc.worldX-tutor.worldX,npc.worldY-tutor.worldY);
            if(distance>WorldContent::MetresToTiles(3.f) || ResidentAffinity(i,index)<15 ||
               !CanReachResident({npc.worldX,npc.worldY,npc.elevation,npc.floor,
                   npc.usesBuildingSurface,npc.interior},tutor,distance)) continue;
            workshop=tutor.crateWorkshop;
            break;
        }
    }
    if(workshop<0 || !WorkshopSafe(workshop)) return;
    const auto door=WorkAccess(workshop);
    if(std::hypot(npc.worldX-door[0],npc.worldY-door[1])>=35.f ||
       ResidentWorkPath(npc,ResidentRouteStart(npc),door).empty()) return;
    npc.crateOrderPending=true;
    npc.crateWorkshop=workshop;
    npc.nextMaterialRequestAt=m_WorldSeconds; // Ask while the tutor is still in reach.
    RecordMonitorEvent(npc.village,"storage_needed","남는 작물을 보관하기 위해 주민이 스스로 상자 제작을 시작했습니다.");
}

void PrototypeWorld::UpdateResidentRoutine(size_t i,float dt)
{
    auto& npc=m_Residents[i];
    npc.goingToMarket=false;
    if(npc.rest!=ResidentRest::Sleeping) {
        if(npc.hydration<35.f && npc.drinkingWater>0) {
            --npc.drinkingWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
            npc.meals==0 && npc.belongings[5]==0;
        if(hungry && npc.pantry==0) TryShareResidentMeal(int(i));
        else if(npc.drinkingWater>=2) TryBarterReserve(int(i));
        EatResidentMeal(npc);
        if(m_WorldSeconds>=npc.nextEncounter && m_WorldSeconds>10.f) TryLocalExchange(int(i));
    }
    auto& shop=m_CityWorkshops[npc.village];
    ConsiderStorageProject(int(i));
    const bool crateOrder=npc.crateOrderPending && npc.crateWorkshop>=0 &&
        size_t(npc.crateWorkshop)<m_Facilities.size()+m_Buildings.size();
    const bool crateReady=crateOrder && npc.belongings[ItemArt::Wood]>=kCrateWood;
    const bool poweredOrder=HasResidentPowerOrder(int(i));
    const bool poweredWork=poweredOrder && npc.belongings[ItemArt::Scrap]>=kWorkshopMaterialCost &&
        npc.belongings[ItemArt::MachinePart]>=kWorkshopMaterialCost;
    const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2 &&
        npc.meals==0 && npc.belongings[5]==0;
    const bool refiningOre=shop.worker==int(i) && shop.oreOrder==OreOrder::Pending && npc.personalKnowledge>0;
    if(npc.jobSite>=0) {
        const int task=refiningOre?RefineOre:crateReady?MakeCrate:
            poweredWork?(shop.stage==WorkshopStage::Powered?MakeDrill:MakeShaft):LeavingShop;
        if((task==LeavingShop || task!=npc.jobTask || npc.jobSite!=(task==MakeCrate?npc.crateWorkshop:shop.site) ||
           hungry || npc.woundAge>0.f || npc.fatigue>=npc.restThreshold || (npc.hydration<35.f && npc.drinkingWater==0) ||
           !WorkshopSafe(npc.jobSite)) && LeaveWorkshop(npc)) return;
    }
    // Complete a nearby water stop before starting another trip home to rest.
    const float drinkRange=kWaterRecovery*kResidentWalkSpeed/kHydrationLoss;
    const bool finishingWater=npc.rest==ResidentRest::Awake && npc.supplyItem==ItemArt::RawWater &&
        npc.workDestination==npc.supplySite && !npc.workRoute.empty() && npc.workRoute.size()<=drinkRange;
    const bool takingCareOfNeeds=(!finishingWater && UpdateResidentRest(npc)) ||
        (npc.hydration<15.f && UpdateResidentWater(npc)) ||
        (hungry && UpdateFoodWork(npc)) || (npc.hydration>=15.f && UpdateResidentWater(npc)) ||
        (finishingWater && UpdateResidentRest(npc));
    if(!takingCareOfNeeds && !hungry && npc.woundAge>0.f && npc.hydration>=35.f && npc.home>=0 &&
       !npc.belongings[ItemArt::MedicalSupplies]) {
        if(ObtainResidentMaterial(npc,ItemArt::MedicalSupplies,1)) return;
    }
    const bool available=!takingCareOfNeeds && !hungry && npc.hydration>=35.f &&
        npc.woundAge<=0.f && m_WorldSeconds>=npc.nextShift;
    if(available && refiningOre) {
        UpdateOreOrder(npc,shop,dt);
    } else if(available && crateReady) {
        if(AtProductionBench(npc,npc.crateWorkshop,MakeCrate,dt)) {
            npc.belongings[ItemArt::Wood]-=kCrateWood;
            ++npc.personalCrates;
            npc.crateOrderPending=false;
            RecordMonitorEvent(npc.village,"crate_produced","주민이 개인 보관 상자를 만들었습니다.",GetWorkSite(npc.crateWorkshop).district);
            FinishResidentWork(npc);
        }
    } else if(available && poweredWork) {
        // Check supplies before leaving home. An empty bottle halfway through
        // a long commute can send the worker all the way back across town.
        if(npc.jobSite<0 && npc.home>=0 && !npc.drinkingWater && npc.interior.model<0 &&
           !npc.usesBuildingSurface && npc.hydration<35.f+kWaterRecovery) {
            const auto door=WorkAccess(shop.site);
            const float travel=(fabsf(npc.worldX-door[0])+fabsf(npc.worldY-door[1]))/kResidentWalkSpeed;
            const auto home=WorkAccess(npc.home);
            const bool atHome=std::hypot(npc.worldX-home[0],npc.worldY-home[1])<2.f;
            const bool fetching=npc.supplyItem==ItemArt::RawWater && npc.supplySite>=0 &&
                npc.workDestination==npc.supplySite && !npc.workRoute.empty();
            if(fetching || (atHome && npc.hydration-travel*kHydrationLoss<35.f)) {
                if(atHome && npc.homeWater>0) {
                    --npc.homeWater;
                    ++npc.drinkingWater;
                } else if(GatherResidentSupply(npc,ItemArt::RawWater)) return;
            }
        }
        UpdatePoweredWork(npc,shop,dt);
    } else if(!takingCareOfNeeds && npc.home>=0) {
        if(available && !poweredOrder && !crateOrder && SeekResidentGear(npc)) return;
        const bool gathering=(crateOrder && ObtainResidentMaterial(npc,ItemArt::Wood,kCrateWood)) ||
            (poweredOrder && (ObtainResidentMaterial(npc,ItemArt::Scrap,kWorkshopMaterialCost) ||
                ObtainResidentMaterial(npc,ItemArt::MachinePart,kWorkshopMaterialCost)));
        const bool provision=i>=m_OriginalResidents || m_WorldSeconds>=30.f;
        if(!gathering && (!provision || !UpdateFoodWork(npc)) && !UpdateResidentFarm(npc) &&
           !VisitMarket(int(i)) && !StoreResidentSurplus(npc,poweredOrder)) {
            const int destination=npc.home;
            if(AtWorkStation(npc,destination)) {
                npc.goalX=npc.worldX;
                npc.goalY=npc.worldY;
                if(ResidentHomeEntrance(npc).model>=0 && npc.hydration>=35.f &&
                   npc.hunger<ResidentNpc::MealHunger && !npc.woundAge && !crateOrder && !poweredOrder &&
                   !refiningOre && !RoutesForHome(npc.home).sofa.steps.empty()) {
                    npc.rest=ResidentRest::ToSofa;
                    UpdateResidentRest(npc);
                }
            }
        }
    }
}
