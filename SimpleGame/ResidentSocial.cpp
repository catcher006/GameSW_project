#include "stdafx.h"
#include "WorldSimulationInternal.h"

bool PrototypeWorld::CanHost(const ResidentNpc& resident) const
{
    return resident.IsAutonomous() && resident.rest==ResidentRest::Awake &&
        resident.threatWait<=0.f && resident.machineRecovery<=0.f;
}

bool PrototypeWorld::PlayerCanReach(const ResidentNpc& resident) const
{
    const float distance=std::hypot(resident.worldX-m_PlayerX,resident.worldY-m_PlayerY);
    return distance<2.6f && CanReachResident({m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,
        m_PlayerUsesBuildingSurface,m_Interior},resident,distance);
}

int PrototypeWorld::SocialBound(int value,int low)
{
    return (std::max)(low,(std::min)(100,value));
}

void PrototypeWorld::Remember(SocialMemory& s,SocialEvent event,int item,float time,int change)
{
    if(event==s.history[0].event && item==s.history[0].item && time-s.history[0].at<5.f && !change) return;
    std::move_backward(s.history.begin(),s.history.end()-1,s.history.end());
    s.history[0]={event,item,change,time};
}

const char* PrototypeWorld::SocialItemName(int item)
{
    switch(item) {
    case ItemArt::Crop: return "작물";
    case ItemArt::Water: return "식수";
    case ItemArt::Wood: return "목재";
    case ItemArt::Scrap: return "고철";
    case ItemArt::MachinePart: return "기계부품";
    case ItemArt::Ration: return "보존 식량";
    case ItemArt::MedicalSupplies: return "의료 소모품";
    case ItemArt::Fiber: return "식물 섬유";
    default: return "";
    }
}

const char* PrototypeWorld::SocialEventText(SocialEvent event)
{
    switch(event) {
    case SocialEvent::Greeting: return "처음 인사를 나눴습니다.";
    case SocialEvent::Reunion: return "오랜만에 다시 안부를 나눴습니다.";
    case SocialEvent::SmallTalk: return "안부를 나눴습니다.";
    case SocialEvent::Interrupted: return "자꾸 말을 걸어 불편해합니다.";
    case SocialEvent::Refused: return "거듭된 권유를 사양했습니다.";
    case SocialEvent::Surplus: return "여분으로 받아 두었습니다.";
    case SocialEvent::Food: return "부족한 끼니를 챙겨 주었습니다.";
    case SocialEvent::Water: return "마실 물을 구해 주었습니다.";
    case SocialEvent::Material: return "작업에 모자란 자재를 건넸습니다.";
    case SocialEvent::Trade: return "약속한 물품을 서로 교환했습니다.";
    case SocialEvent::Teaching: return "새로운 기술을 알려 주었습니다.";
    case SocialEvent::Trespass: return "경고를 무시하고 다시 집에 들어갔습니다.";
    case SocialEvent::Repaid: return "먼저 받은 몫을 돌려주었습니다.";
    case SocialEvent::Apology: return "사과를 전했습니다.";
    case SocialEvent::SharedMeal: return "이웃과 음식을 나눴습니다.";
    case SocialEvent::Rumor: return "가까운 이웃에게 당신 이야기를 들었습니다.";
    case SocialEvent::Witness: return "근처에서 있었던 일을 직접 봤습니다.";
    case SocialEvent::Request: return "이제 스스로 구할 수 있어 부탁을 거뒀습니다.";
    case SocialEvent::Promise: return "필요한 물품을 구해 주기로 했습니다.";
    case SocialEvent::Fulfilled: return "약속한 물품을 제때 구해 주었습니다.";
    case SocialEvent::Broken: return "기다리던 물품을 받지 못했습니다.";
    case SocialEvent::Cooperative: return "함께 작업을 마쳤습니다.";
    case SocialEvent::Treated: return "부상당했을 때 치료해 주었습니다.";
    case SocialEvent::Theft: return "집에서 허락 없이 물건을 가져갔습니다.";
    case SocialEvent::Restitution: return "가져간 물건을 돌려주었습니다.";
    default: return "아직 나눈 이야기가 없습니다.";
    }
}

bool PrototypeWorld::TrustedForPrivacy(const ResidentNpc& npc)
{
    return !(npc.theftWitnessed && npc.missingItem>=0) && npc.social.trust>=0 && npc.social.caution<30 && npc.social.grievance<18;
}

// The score measures a shortage before a transfer, never the price of an item.
// Active work and an actual lack of reserves matter more than a generic preference.
int PrototypeWorld::ResidentNeed(int resident,int item) const
{
    const auto& npc=m_Residents[resident];
    if(item==ItemArt::Water) {
        const bool dry=npc.role==0 && npc.field>=0 && !npc.waterToCarry &&
            NextCropAction(npc.cropPlot)==CropAction::Water &&
            npc.drinkingWater+(std::max)(0,npc.homeWater-1)<2;
        if(dry && (npc.drinkingWater || npc.homeWater || npc.hydration>=35.f)) return 4;
        if(npc.drinkingWater || npc.waterToCarry || npc.hydration>=60.f) return 0;
        if(npc.homeWater) return npc.hydration<35.f?2:0;
        return npc.hydration<15.f?10:npc.hydration<35.f?7:3;
    }
    if(item==ItemArt::Crop) {
        if(npc.meals || npc.belongings[item] || npc.mealsToday>=2) return 0;
        if(npc.pantry) return npc.hunger>=ResidentNpc::MealHunger?2:0;
        if(npc.hunger>=ResidentNpc::MealHunger) return npc.field<0?10:8;
        return npc.hunger>ResidentNpc::MealHunger*.75f?5:2;
    }
    if(item==ItemArt::Wood) {
        const int missing=kCrateWood-npc.belongings[item]-npc.homeSupplies[item];
        if(missing<=0) return 0;
        if(npc.crateOrderPending) return missing==1?7:4;
        return npc.personalCrates==0?1:0;
    }
    if(item==ItemArt::Scrap || item==ItemArt::MachinePart) {
        if(npc.belongings[item]+npc.homeSupplies[item]>=kWorkshopMaterialCost) return 0;
        if(HasResidentPowerOrder(resident)) return 7;
        return m_CityWorkshops[npc.village].worker==resident?2:0;
    }
    return 0;
}

int PrototypeWorld::CurrentRequest(int resident) const
{
    int result=-1,best=2;
    for(int item:{ItemArt::Water,ItemArt::Crop,ItemArt::Wood,ItemArt::MachinePart,ItemArt::Scrap}) {
        const int need=ResidentNeed(resident,item);
        if(m_Residents[resident].relationship<=-25 && need<8) continue;
        if(need>best) {result=item;best=need;}
    }
    return result;
}

void PrototypeWorld::RememberPlayer(int resident,SocialEvent event,int item,int change)
{
    auto& npc=m_Residents[resident];
    const int old=npc.relationship;
    npc.relationship=SocialBound(old+change);
    Remember(npc.social,event,item,m_WorldSeconds,npc.relationship-old);
}

void PrototypeWorld::ObserveSocialAction(int resident,int impact)
{
    const auto& actor=m_Residents[resident];
    if(!impact || !PlayerCanReach(actor)) return;
    for(int i=0;i<int(m_Residents.size());++i) {
        if(i==resident) continue;
        auto& witness=m_Residents[i];
        if(!CanHost(witness) || !PlayerCanReach(witness)) continue;
        const float d=std::hypot(actor.worldX-witness.worldX,actor.worldY-witness.worldY);
        if(d>WorldContent::MetresToTiles(3.f) ||
           !CanReachResident({actor.worldX,actor.worldY,actor.elevation,actor.floor,
               actor.usesBuildingSurface,actor.interior},witness,d)) continue;
        witness.social.reputation=SocialBound(witness.social.reputation+impact);
        Remember(witness.social,SocialEvent::Witness,-1,m_WorldSeconds,impact>0?1:-1);
    }
}

void PrototypeWorld::UpdateSocial(int resident)
{
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    // Mood settles within hours. Personal knowledge, respect and trust survive sleep.
    const int hours=int(std::floor(m_WorldSeconds/DayLighting::SecondsPerHour)-
                        std::floor(s.agedAt/DayLighting::SecondsPerHour));
    if(hours>0) {
        const int days=int(DayLighting::WorldDay(m_WorldSeconds)-DayLighting::WorldDay(s.agedAt));
        s.agedAt=m_WorldSeconds;
        s.mood+=s.mood<0?(std::min)(hours,-s.mood):-(std::min)(hours,s.mood);
        if(days>0) {
            s.gratitude=SocialBound(s.gratitude-days,0);
            s.dependence=SocialBound(s.dependence-days,0);
            s.caution=SocialBound(s.caution-days,0);
            if(s.grievance<18) s.grievance=SocialBound(s.grievance-days,0);
            if(s.lastTalk>=0.f && m_WorldSeconds-s.lastTalk>3.f*DayLighting::SecondsPerDay)
                s.closeness=SocialBound(s.closeness-days,0);
        }
    }
    if(s.cropDebt>0 && npc.cropDue<0.f) npc.cropDue=m_WorldSeconds+2.f*DayLighting::SecondsPerDay;
    if(s.cropDebt>0 && !npc.debtOverdue && m_WorldSeconds>=npc.cropDue) {
        npc.debtOverdue=true;
        s.trust=SocialBound(s.trust-6);s.grievance=SocialBound(s.grievance+6,0);
        RememberPlayer(resident,SocialEvent::Broken,ItemArt::Crop,-3);
        RecordMonitorEvent(npc.village,"promise_broken","빌린 작물을 돌려줄 기한이 지났습니다.");
    }
    if(s.promisedUntil<0.f) return;
    const int item=s.requestedItem;
    if(m_WorldSeconds>=s.promisedUntil) {
        const int penalty=6+(npc.generosity<40?3:1);
        s.trust=SocialBound(s.trust-penalty);
        s.grievance=SocialBound(s.grievance+penalty,0);
        s.mood=SocialBound(s.mood-4);
        RememberPlayer(resident,SocialEvent::Broken,item,-3);
        RecordMonitorEvent(npc.village,"promise_broken","주민이 기다리던 물품 전달 기한이 지났습니다.");
    } else if(ResidentNeed(resident,item)>0) return;
    else RememberPlayer(resident,SocialEvent::Request,item,0);
    s.promisedUntil=-1.f;
    s.requestedItem=-1;
}

void PrototypeWorld::RecordConversation(int resident)
{
    UpdateSocial(resident);
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    const float since=m_WorldSeconds-s.lastTalk;
    const bool first=s.lastTalk<0.f;
    // Ignore a second click, including a double tap while navigating dialogue.
    if(!first && since<2.f) return;
    s.lastTalk=m_WorldSeconds;
    const bool busy=npc.jobSite>=0 || npc.walking || npc.crateOrderPending || HasResidentPowerOrder(resident);
    const bool tired=npc.fatigue>=npc.restThreshold || npc.hydration<35.f ||
        npc.hunger>=ResidentNpc::MealHunger || npc.rest!=ResidentRest::Awake;
    const bool unwelcome=npc.relationship<0 || s.grievance>3 || s.trust<0 || s.mood< -3;
    const bool unresolved=s.grievance>=6 || s.trust<=-6 || npc.relationship<=-12;
    if(!first && (unresolved || (since<DayLighting::SecondsPerHour && (busy || tired || unwelcome)))) {
        const int penalty=1+int(tired)+int(npc.generosity<35 && unwelcome);
        s.grievance=SocialBound(s.grievance+penalty,0);
        s.mood=SocialBound(s.mood-penalty);
        s.caution=SocialBound(s.caution+int(unwelcome),0);
        RememberPlayer(resident,SocialEvent::Interrupted,-1,-penalty);
        return;
    }
    if(!unwelcome && !busy && !tired) LearnAddress(resident);
    if(first) {RememberPlayer(resident,SocialEvent::Greeting,-1,0);return;}
    if(since<DayLighting::SecondsPerHour) return;
    const bool reunion=since>=2.f*DayLighting::SecondsPerDay;
    const bool friendly=npc.relationship>=18 && s.trust>=3 && !tired && !busy && !unwelcome;
    // Chat can maintain a friendship but cannot manufacture trust or start one.
    if(friendly) {
        s.mood=SocialBound(s.mood+(reunion?3:1));
        if(s.closeness<20) ++s.closeness;
    }
    RememberPlayer(resident,reunion?SocialEvent::Reunion:SocialEvent::SmallTalk,-1,
        friendly && reunion && npc.relationship<35?1:0);
}

// Return the actual number delivered. A refusal never removes an item or
// advances a promise. The same transfer is used by shortcuts and bag actions.
int PrototypeWorld::TransferToResident(int resident,int item)
{
    if(!RequireBackpack()) return 0;
    if(resident<0 || resident>=int(m_Residents.size()) || IsIncapacitated() || m_Sleeping ||
       BackpackBusy() || !PlayerCanReach(m_Residents[resident])) return 0;
    if(item!=ItemArt::Water && item!=ItemArt::Crop && item!=ItemArt::Wood &&
       item!=ItemArt::Scrap && item!=ItemArt::MachinePart) return 0;
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    int& destination=item==ItemArt::Water?npc.drinkingWater:npc.belongings[item];
    if(m_Resources[item]<=0 || destination>=kResidentStorageLimit) return 0;
    UpdateSocial(resident);
    const int need=ResidentNeed(resident,item);
    const bool returning=item==ItemArt::Crop && s.cropDebt>0;
    const bool promised=s.requestedItem==item && s.promisedUntil>=0.f;
    if(!CanTalkToResident(resident)) {
        // Refusing conversation need not prevent a debt being repaid or urgent aid.
        if(!CanHost(npc) || (size_t(resident)<m_ResidentThreats.size() && m_ResidentThreats[resident]>=0) ||
           (!returning && !promised && need<8)) return 0;
    }
    const bool repeat=s.lastItem==item && s.lastGift>=0.f && m_WorldSeconds-s.lastGift<DayLighting::SecondsPerDay;
    // A craftsperson can take a spare pair of parts for the two existing jobs.
    // Only the actual unmet portion is socially valuable.
    const int stockLimit=(item==ItemArt::MachinePart || item==ItemArt::Scrap)?2:
        item==ItemArt::Wood?kCrateWood:1;
    if(!returning && !need && (destination>=stockLimit || (repeat && s.lastGiftCount>=stockLimit))) {
        if(s.lastRefusal<0.f || m_WorldSeconds-s.lastRefusal>=3.f) {
            const bool pressure=s.lastRefusal>=0.f && m_WorldSeconds-s.lastRefusal<DayLighting::SecondsPerHour;
            s.lastRefusal=m_WorldSeconds;
            if(pressure) {s.grievance=SocialBound(s.grievance+2,0);s.mood=SocialBound(s.mood-1);}
            RememberPlayer(resident,SocialEvent::Refused,item,pressure?-1:0);
        }
        return 0;
    }
    m_Age.Move(item,m_Resources[item],1);
    --m_Resources[item];
    ++destination;
    s.lastGiftCount=repeat?(std::min)(100,s.lastGiftCount+1):1;
    s.lastItem=item;s.lastGift=m_WorldSeconds;
    if(returning) {
        --s.cropDebt;
        if(!s.cropDebt) {npc.cropDue=-1.f;npc.debtOverdue=false;}
        // Returning borrowed food is not a new gift. Repeated withdrawals and
        // returns during the same day cannot be used to build trust.
        if(s.lastReward<0.f || m_WorldSeconds-s.lastReward>=DayLighting::SecondsPerDay) {
            s.trust=SocialBound(s.trust+1);
            s.lastReward=m_WorldSeconds;
        }
        RememberPlayer(resident,SocialEvent::Repaid,item,0);
    } else if(!need) {
        RememberPlayer(resident,SocialEvent::Surplus,item,0);
    } else {
        const bool recent=s.lastReward>=0.f && m_WorldSeconds-s.lastReward<DayLighting::SecondsPerHour;
        const bool fits=(npc.role==1 && item==ItemArt::Crop) ||
            (npc.role==2 && item==ItemArt::MachinePart) || (npc.role==0 && item==ItemArt::Wood);
        const int value=need+int(fits)+int(npc.generosity>=70)+int(s.dependence>=6);
        const int gain=(recent?0:value/(repeat?3:1));
        const bool serious=s.trust<=-6 || s.grievance>=12;
        const int warmth=serious?gain/3:npc.relationship>=60?gain/2:gain;
        s.gratitude=SocialBound(s.gratitude+gain,0);
        s.dependence=SocialBound(s.dependence+gain/3,0);
        s.mood=SocialBound(s.mood+gain/2);
        s.closeness=SocialBound(s.closeness+gain/3,0);
        if(gain>0) {
            s.lastReward=m_WorldSeconds;
            s.caution=SocialBound(s.caution-gain/3,0);
            if(!serious && need>=3) s.trust=SocialBound(s.trust+gain/3);
        }
        if(promised) {
            s.trust=SocialBound(s.trust+(recent?1:4));
            s.grievance=SocialBound(s.grievance-2,0);
        }
        const auto event=promised?SocialEvent::Fulfilled:item==ItemArt::Water?SocialEvent::Water:
            item==ItemArt::Crop?SocialEvent::Food:SocialEvent::Material;
        RememberPlayer(resident,event,item,warmth);
        if(gain>=6) ObserveSocialAction(resident,1);
    }
    if(promised) {s.requestedItem=-1;s.promisedUntil=-1.f;}
    RecordMonitorEvent(npc.village,"supplies","플레이어가 주민에게 "+std::string(SocialItemName(item))+" 1개를 전달했습니다.");
    return 1;
}

void PrototypeWorld::DealWithResident(bool apologize,bool offerWater)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_BagOpen) return;
    const int i=FindResidentForAction();
    if(i<0 || !CanHost(m_Residents[i]) || !PlayerCanReach(m_Residents[i])) {
        SetDialogue("[교류] 깨어 있는 주민에게 가까이 가세요.");return;
    }
    auto& npc=m_Residents[i];
    auto& s=npc.social;
    UpdateSocial(i);
    if(apologize) {
        if(!s.grievance || (s.lastApology>=0.f && m_WorldSeconds-s.lastApology<DayLighting::SecondsPerDay)) {
            SetDialogue("[사과] 지금은 더 할 말이 없습니다.");return;
        }
        s.lastApology=m_WorldSeconds;
        s.grievance=SocialBound(s.grievance-(npc.generosity>=50?4:2),0);
        s.mood=SocialBound(s.mood+1);
        RememberPlayer(i,SocialEvent::Apology,-1,npc.relationship<0?1:0);
        SetDialogue("[사과] "+std::string(s.grievance>0 || s.trust<0?
            "사과는 들었어. 이제 행동으로 보여 줘.":"알겠어. 다음엔 조심해 줘."));return;
    }
    if(!CanTalkToResident(i) && ((size_t(i)<m_ResidentThreats.size() && m_ResidentThreats[i]>=0) ||
       (!offerWater && s.promisedUntil<0.f && CurrentRequest(i)<0))) {
        SetDialogue("[교류] 지금은 이야기하고 싶지 않아.");return;
    }
    if(offerWater || s.promisedUntil>=0.f) {
        if(!RequireBackpack()) return;
        const int item=offerWater?ItemArt::Water:s.requestedItem;
        if(!m_Resources[item]) {SetDialogue("[인계] 배낭에 "+std::string(SocialItemName(item))+" 1개가 필요합니다.");return;}
        if(!TransferToResident(i,item)) {SetDialogue("[인계] 지금은 더 받을 수 없어.");return;}
        SetDialogue("[인계] "+std::string(SocialItemName(item))+" 1개 전달\n"+SocialSummary(i,false));
        return;
    }
    const int item=CurrentRequest(i);
    if(item<0) {SetDialogue("[부탁] 지금은 필요한 물건이 없어. 고마워.");return;}
    if(item==ItemArt::Crop && s.cropDebt>0) {
        SetDialogue("[부탁] 먼저 빌려 간 작물을 돌려줘.  Ctrl+Y");return;
    }
    s.requestedItem=item;
    s.promisedUntil=m_WorldSeconds+DayLighting::SecondsPerDay;
    RememberPlayer(i,SocialEvent::Promise,item,0);
    SetDialogue("[약속] 하루 안에 "+std::string(SocialItemName(item))+" 1개 전달 · Shift+I\n"+
        "상대가 먼저 구하면 약속이 해제됩니다. · Alt+J 주민 수첩",i);
}

void PrototypeWorld::RecordTrade(int resident,int item)
{
    UpdateSocial(resident);
    auto& s=m_Residents[resident].social;
    if(s.lastTrade<0.f || m_WorldSeconds-s.lastTrade>=DayLighting::SecondsPerDay) {
        // Simple, fair trades build limited familiarity, not intimate trust.
        if(s.trust<6) s.trust=SocialBound(s.trust+1);
        if(s.closeness<8) ++s.closeness;
        s.lastTrade=m_WorldSeconds;
        RememberPlayer(resident,SocialEvent::Trade,item,0);
    }
}

void PrototypeWorld::RecordTeaching(int resident,bool job)
{
    auto& npc=m_Residents[resident];
    auto& s=npc.social;
    const int value=job?9:4;
    s.respect=SocialBound(s.respect+value+(npc.role==2?3:0),0);
    s.trust=SocialBound(s.trust+value/2);
    s.closeness=SocialBound(s.closeness+2,0);
    RememberPlayer(resident,SocialEvent::Teaching,-1,s.grievance>=12?0:value);
}

void PrototypeWorld::ChangeSocialIdentity(int successor)
{
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& npc=m_Residents[i];
        if(i!=m_ControlledResident && npc.social.history[0].event!=SocialEvent::None)
            m_PeerMemories[{i,m_ControlledResident}]={npc.relationship,npc.social};
        auto found=m_PeerMemories.find({i,successor});
        if(found!=m_PeerMemories.end()) {
            npc.relationship=found->second.liking;
            npc.social=found->second.social;
            m_PeerMemories.erase(found);
        } else {
            npc.relationship=0;
            npc.social={};
            npc.social.agedAt=m_WorldSeconds;
        }
    }
}

void PrototypeWorld::ShareAidMemory(int requester,int donor,int item)
{
    // Debt belongs to the lender's memory of the borrower. A return is a
    // transfer of existing surplus, not another gift or a source of new food.
    if(item==ItemArt::Crop) {
        auto owed=m_PeerMemories.find({requester,donor});
        if(owed!=m_PeerMemories.end() && owed->second.social.cropDebt>0) {
            auto& lender=owed->second;
            --lender.social.cropDebt;
            lender.social.grievance=SocialBound(lender.social.grievance-2,0);
            if(!lender.social.cropDebt) lender.social.lastGift=-1.f;
            const int prior=lender.liking;
            lender.liking=SocialBound(prior+2);
            lender.social.trust=SocialBound(lender.social.trust+2);
            Remember(lender.social,SocialEvent::Repaid,item,m_WorldSeconds,lender.liking-prior);
            return;
        }
        const int opinion=ResidentAffinity(donor,requester);
        auto& creditor=m_PeerMemories[{donor,requester}];
        if(!creditor.social.cropDebt) creditor.social.lastGift=m_WorldSeconds;
        creditor.liking=opinion;
        creditor.social.cropDebt=(std::min)(3,creditor.social.cropDebt+1);
    }
    const int before=ResidentAffinity(requester,donor);
    auto& pair=m_PeerMemories[{requester,donor}];
    auto& s=pair.social;
    if(s.lastReward>=0.f && m_WorldSeconds-s.lastReward<DayLighting::SecondsPerDay) return;
    const bool meal=item==ItemArt::Crop;
    const bool emergency=item==ItemArt::Water && m_Residents[requester].hydration<25.f;
    const int gratitude=meal?(m_Residents[requester].hunger>=ResidentNpc::MealHunger?4:1):emergency?6:2;
    pair.liking=SocialBound(before+gratitude);
    s.trust=SocialBound(s.trust+gratitude/2);
    s.gratitude=SocialBound(s.gratitude+gratitude,0);
    s.closeness=SocialBound(s.closeness+1,0);
    s.lastReward=m_WorldSeconds;s.agedAt=m_WorldSeconds;
    Remember(s,meal?SocialEvent::SharedMeal:item==ItemArt::Water?SocialEvent::Water:SocialEvent::Cooperative,item,m_WorldSeconds,pair.liking-before);
}

std::string PrototypeWorld::ResidentTaskNote(int index) const
{
    const auto& npc=m_Residents[index];
    const auto& shop=m_CityWorkshops[npc.village];
    if(npc.goingToMarket && npc.workDestination==npc.market && npc.threatWait<=0.f && npc.rest==ResidentRest::Awake)
        return npc.walking?"장터로 이동 중":"장터에서 이웃을 기다리는 중";
    if(npc.theftWitnessed && npc.missingItem>=0) return "분실품 반환 요청 · "+std::string(SocialItemName(npc.missingItem));
    if(npc.woundAge>=12.f*DayLighting::SecondsPerHour) return "감염 악화 · 응급 처치 필요";
    if(npc.woundAge>0.f) return "상처 치료 요청 · 붕대 필요";
    if(npc.dryTime>0.f) return "탈수 · 식수 필요";
    if(npc.hungryTime>0.f) return "끼니를 거름 · 식량 필요";
    if(npc.machineRecovery>0.f) return "부상 회복 중";
    if(npc.threatWait>0.f) return "위험을 피해 대기 중";
    if(npc.car>=0) return "공공 자율주행차로 이동 중";
    if(npc.rest==ResidentRest::Sleeping) return "자택 침대에서 수면 중";
    if(npc.rest==ResidentRest::Sitting) return "자택 소파에서 휴식 중";
    if(npc.rest==ResidentRest::LeavingBed || npc.rest==ResidentRest::LeavingSofa) return "외출 준비 중";
    if(npc.lostFriend>=0 && npc.mournUntil>m_WorldSeconds)
        return std::string(ResidentGivenName(npc.lostFriend))+"을 추모 중";
    if(npc.rest!=ResidentRest::Awake) return "쉬기 위해 귀가 중";
    if(npc.jobSite>=0) {
        if(npc.jobTask==LeavingShop) return "공방에서 퇴근 중";
        if(npc.jobProgress<=0.f) return "실내 작업대로 이동 중";
        const char* task=npc.jobTask==MakeCrate?"보관 상자 제작":npc.jobTask==RefineOre?"광석 가공":
            npc.jobTask==MakeShaft?"구동축 조립":"착암기 제작";
        return std::string(task)+" 중 · "+std::to_string(int(100.f*npc.jobProgress/kBenchDuration))+"%";
    }
    if(npc.hydration<35.f) return "마실 물 확보 중";
    if(npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2) return "먹을 것 확보 중";
    if(npc.role==0 && npc.field>=0 && NextCropAction(npc.cropPlot)==CropAction::Water)
        return ResidentNeed(index,ItemArt::Water)>0?"재배지에 줄 물이 필요함":"재배지 물 주기 준비";
    if(npc.nextShift>m_WorldSeconds) return "공방 입구가 위험해 출근 보류";
    if(shop.worker==index && shop.oreOrder==OreOrder::Pending) return "광석 의뢰를 위해 출근 중";
    if(npc.crateOrderPending) return npc.belongings[ItemArt::Wood]<kCrateWood?"상자용 목재 준비 중":"상자 제작을 위해 출근 중";
    if(HasResidentPowerOrder(index)) {
        if(npc.belongings[ItemArt::Scrap]<kWorkshopMaterialCost) return "공방에 쓸 고철 확보 중";
        if(npc.belongings[ItemArt::MachinePart]<kWorkshopMaterialCost) return "기계부품 확보 중";
        return "공방으로 출근 중";
    }
    if(npc.walking && npc.workDestination==npc.home) return "집으로 이동 중";
    if(npc.walking && npc.field>=0 && npc.workDestination==npc.field) return "밭으로 이동 중";
    return npc.walking?"생활 물자 확보 중":"개인 정비 중";
}

std::string PrototypeWorld::SocialSummary(int resident,bool details) const
{
    const auto& npc=m_Residents[resident];
    const auto& s=npc.social;
    std::string text="[사이] ";
    if(s.grievance>=12 || s.trust< -5) text+="아직 풀리지 않은 앙금이 있습니다.";
    else if(s.caution>=10 || npc.relationship<0) text+="거리를 두고 있습니다.";
    else if(s.closeness>=8 && s.trust>=6) text+="마음을 터놓는 사이입니다.";
    else if(s.respect>=8) text+="당신의 솜씨를 인정합니다.";
    else if(s.gratitude>=4) text+="지난 도움을 고맙게 생각합니다.";
    else if(s.reputation>=2) text+="이웃을 돕는 모습을 기억합니다.";
    else if(s.history[0].event==SocialEvent::None) text+="아직 낯선 사이입니다.";
    else text+="안부를 주고받는 사이입니다.";
    if(s.promisedUntil>=0.f) {
        text+="\n[약속] "+std::string(SocialItemName(s.requestedItem))+" 1개 · Shift+I 전달 · "+
              std::to_string(int(std::ceil((std::max)(0.f,s.promisedUntil-m_WorldSeconds)/
                  DayLighting::SecondsPerHour)))+"시간 이내";
    } else if(s.cropDebt) text+="\n[반환] 빌린 작물 "+std::to_string(s.cropDebt)+"개 · Ctrl+Y";
    else {
        const int item=CurrentRequest(resident);
        if(item>=0) text+="\n[부탁] "+std::string(SocialItemName(item))+" 1개가 부족해. · Shift+I 약속";
    }
    if(s.cropDebt && npc.cropDue>=0.f) text+=npc.debtOverdue?" · 연체됨":" · 남은 시간 "+
        std::to_string(int(ceilf(fmaxf(0.f,npc.cropDue-m_WorldSeconds)/DayLighting::SecondsPerHour)))+"시간";
    if(s.grievance>0) text+="\nAlt+I  사과하기";
    if(details) {
        if(npc.home>=0 && (npc.addressKnown || SiteInspected(npc.home))) text+="\n[거처] "+WorkSiteAddress(npc.home)+" · Ctrl+M";
        text+="\n[현재 활동] "+ResidentTaskNote(resident);
        if(s.closeness>=3 || s.trust>=3) text+=npc.generosity>=70?"\n나눔을 중시함":npc.generosity<35?"\n신중한 성격":"\n실용적인 성격";
        if(s.mood<0) text+=" · 예민함";
        else if(s.mood>0) text+=" · 기분이 좋음";
        // Personal ties are directional. Show only people this resident actually trusts.
        int close=0;
        for(auto it=m_PeerMemories.lower_bound({resident,0});
            it!=m_PeerMemories.end() && it->first.first==resident;++it) {
            const int other=it->first.second;
            if(!m_Residents[other].IsAutonomous() || !HasPersonalBond(it->second)) continue;
            if(close<3) text+=(close?" · ":std::string("\n[가까운 이웃] "))+ResidentGivenName(other);
            ++close;
        }
        if(close>3) text+=" 외 "+std::to_string(close-3)+"명";
        for(const auto& entry:s.history) {
            if(entry.event==SocialEvent::None) break;
            text+="\n";
            if(entry.item>=0) text+=std::string(SocialItemName(entry.item))+" · ";
            text+=SocialEventText(entry.event);
            if(entry.change!=0) text+=entry.change>0?" (+)":" (-)";
        }
    } else if(s.history[0].event!=SocialEvent::None) {
        text+="\n";
        text+=SocialEventText(s.history[0].event);
        if(s.history[0].event==SocialEvent::Greeting || s.history[0].event==SocialEvent::SmallTalk) {
            for(const auto& e:s.history) {
                if(e.event==SocialEvent::Fulfilled || e.event==SocialEvent::Water || e.event==SocialEvent::Food) {
                    text+="\n지난번에 "+std::string(SocialItemName(e.item))+" 챙겨 줘서 고마워.";break;
                }
            }
        }
    }
    return text;
}
