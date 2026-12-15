#include "stdafx.h"
#include "WorldSimulationInternal.h"

// Goods in a house are accessible only to its occupant trading there.
int* PrototypeWorld::TradeStorage(ResidentNpc& n,int item)
{
    if(n.home<0 || HomeAddress(n.interior)!=n.home || n.floor!=0 || item==ItemArt::Ration) return nullptr;
    if(item==ItemArt::Water) return &n.homeWater;
    if(item==ItemArt::Crop) return &n.pantry;
    return &n.homeSupplies[item];
}

int PrototypeWorld::TradeAvailable(int resident,int item) const
{
    const auto& n=m_Residents[resident];
    const bool home=n.home>=0 && HomeAddress(n.interior)==n.home && n.floor==0;
    if(item==ItemArt::Water) return (std::max)(0,n.drinkingWater-(std::max)(1,n.waterToCarry))+
        (home?(std::max)(0,n.homeWater-1):0);
    if(item==ItemArt::Ration) return (std::max)(0,n.meals-1);
    int keep=0;
    if(item==ItemArt::Crop || item==ItemArt::MedicalSupplies) keep=1;
    if(item==ItemArt::Wood && n.crateOrderPending) keep=kCrateWood;
    if((item==ItemArt::MachinePart || item==ItemArt::Scrap) && HasResidentPowerOrder(resident))
        keep=kWorkshopMaterialCost;
    const int stored=home?(item==ItemArt::Crop?n.pantry:n.homeSupplies[item]):0;
    return (std::max)(0,n.belongings[item]-keep)+(std::max)(0,stored-keep);
}

int PrototypeWorld::TradePrice(int resident,int item) const
{
    const auto& n=m_Residents[resident];
    int consumers=0,suppliers=0;
    for(const auto& p:m_Residents) {
        if(!p.IsAutonomous() || p.village!=n.village) continue;
        ++consumers;
        if(item==ItemArt::Water) suppliers+=p.drinkingWater>1 || p.homeWater>1;
        else if(item==ItemArt::Crop || item==ItemArt::Ration)
            suppliers+=p.meals>1 || p.belongings[ItemArt::Crop]>1 || p.pantry>1;
        else suppliers+=p.belongings[item]>1 || p.homeSupplies[item]>1;
    }
    const int base=item==ItemArt::MedicalSupplies || item==ItemArt::MachinePart?4:
        item==ItemArt::Ration || item==ItemArt::Crop?3:item==ItemArt::Water?2:1;
    return base+int(suppliers*3<consumers);
}

PrototypeWorld::TradeRow PrototypeWorld::TradeLine(int row,bool take) const
{
    static_assert(sizeof(exchangeGoods)/sizeof(exchangeGoods[0])==TradeRows,"trade rows");
    if(!ExchangeOpen() || row<0 || row>=TradeRows || m_ConversingResident<0) return {-1,0,0,0};
    const int item=exchangeGoods[row],i=m_ConversingResident;
    const auto& n=m_Residents[i];
    const int need=item==ItemArt::Ration?ResidentNeed(i,ItemArt::Crop):
        item==ItemArt::MedicalSupplies && n.woundAge>0.f?9:ResidentNeed(i,item);
    return {item,take?TradeAvailable(i,item):m_Resources[item],
            (std::max)(0,take?-m_TradeBalance[row]:m_TradeBalance[row]),need};
}

void PrototypeWorld::ChangeOffer(int row,bool take,int delta)
{
    if(!ExchangeOpen() || row<0 || row>=TradeRows || !delta) return;
    const auto line=TradeLine(row,take);
    const int count=line.selected+(delta<0?-1:1);
    if(count<0 || count>line.stock || count>120) return;
    m_TradeBalance[row]=take?-count:count;
    ++m_BagRevision;
}

bool PrototypeWorld::CanOfferTeaching() const
{
    if(!ExchangeOpen() || m_ConversingResident<0) return false;
    const auto& n=m_Residents[m_ConversingResident];
    return m_PlayerDiscovery>n.personalKnowledge && n.social.trust>=0 && !n.debtOverdue;
}

void PrototypeWorld::ToggleTeachingOffer()
{
    if(!ExchangeOpen() || (!m_TeachOffer && !CanOfferTeaching())) return;
    m_TeachOffer=!m_TeachOffer;
    ++m_BagRevision;
}

std::wstring PrototypeWorld::ReviewOffer(bool& accepted) const
{
    accepted=false;
    const int i=m_ConversingResident;
    if(!ExchangeOpen() || i<0 || !CanTalkToResident(i) || !PlayerCanReach(m_Residents[i]))
        return L"같은 층에서 주민에게 가까이 다가가세요.";
    const auto& n=m_Residents[i];
    if(!CanHost(n) || n.relationship<0 || n.debtOverdue || (n.theftWitnessed && n.missingItem>=0))
        return L"지금은 거래할 수 없는 상태입니다.";
    if(!CanUseBackpack()) return L"배낭을 가까이 가져오세요.";
    if(m_TeachOffer && !CanOfferTeaching()) return L"현재 전수할 새 기술이 없습니다.";
    int give=m_TeachOffer?(n.role==2?7:5):0,take=0,load=ResourceLoad(),bestNeed=0,wanted=-1;
    for(int row=0;row<TradeRows;++row) {
        const int balance=m_TradeBalance[row];
        const auto line=TradeLine(row,balance<0);
        if(balance>=0 && line.stock && line.need>bestNeed) {wanted=line.item;bestNeed=line.need;}
        if(!balance) continue;
        if(line.stock<line.selected) return L"재고가 바뀌었습니다. 수량을 다시 선택하세요.";
        int item=line.item;
        const int held=item==ItemArt::Water?n.drinkingWater:item==ItemArt::Ration?n.meals:n.belongings[item];
        if(balance>0 && held>kResidentStorageLimit-balance) return L"주민이 더 받을 공간이 없습니다.";
        load-=balance;
        const int value=TradePrice(i,item);
        if(balance>0) give+=balance*value+(std::min)(line.need,4);
        else take-=balance*value;
    }
    if(load>120) return L"교환 후 배낭이 가득 찹니다. 받을 물품을 줄이세요.";
    const std::wstring hint=wanted<0?L"":std::wstring(L"   ·   필요한 물품  ")+ItemArt::Name(wanted);
    if(!give || !take) return L"양쪽에서 물품과 수량을 고르세요."+hint;
    const int margin=n.social.trust>=10 && n.relationship>20?take/10:0;
    const int shortfall=take-give-margin;
    if(shortfall>0) {
        int best=-1,units=121,score=-1000;
        for(int row=0;row<TradeRows;++row) {
            if(m_TradeBalance[row]<0) continue;
            const auto line=TradeLine(row,false);
            const int item=line.item;
            const int held=item==ItemArt::Water?n.drinkingWater:item==ItemArt::Ration?n.meals:n.belongings[item];
            const int price=TradePrice(i,item);
            const int bonus=line.selected?0:(std::min)(4,line.need);
            const int extra=(std::max)(1,(shortfall-bonus+price-1)/price);
            if(line.stock-line.selected<extra || kResidentStorageLimit-held-line.selected<extra) continue;
            const int preference=(int(WorldContent::UrbanHash(m_WorldSeed^uint32_t(i))%TradeRows)==row?2:0);
            const int rating=line.need*4+preference-extra;
            if(rating>score) {best=item;units=extra;score=rating;}
        }
        if(best>=0) return std::wstring(L"역제안  ·  ")+ItemArt::Name(best)+L" "+std::to_wstring(units)+L"개를 더 주면 교환할게요.";
        return L"받을 양을 줄여 주세요."+hint;
    }
    accepted=true;
    return L"교환에 동의합니다.   ·   교환 후 배낭 "+std::to_wstring(load)+L" / 120";
}

std::wstring PrototypeWorld::TradeAdvice() const
{
    bool ok=false;
    return ReviewOffer(ok);
}

bool PrototypeWorld::ConfirmOffer()
{
    bool ok=false;
    if(ExchangeOpen() && m_ConversingResident>=0) UpdateSocial(m_ConversingResident);
    ReviewOffer(ok);
    if(!ok) {m_Sounds.emit(GameSound::Cue::Refuse);++m_BagRevision;return false;}
    const int i=m_ConversingResident;
    auto& n=m_Residents[i];
    n.activity=15;n.activityStart=m_WorldSeconds;
    int offered=-1;
    bool fulfilled=false;
    std::wstring given,received;
    if(m_TeachOffer) {
        n.personalKnowledge=m_PlayerDiscovery;
        m_PublicKnowledge=(std::max)(m_PublicKnowledge,m_PlayerDiscovery);
        const bool worker=m_CityWorkshops[n.village].worker==i;
        if(worker) ReconsiderResidentWork(i);
        RecordTeaching(i,worker);
        RecordMonitorEvent(n.village,"knowledge_shared","물물교환으로 동력 기술을 전수했습니다.");
        given=L"동력 기술 전수";
    }
    for(int row=0;row<TradeRows;++row) {
        const int amount=m_TradeBalance[row],item=exchangeGoods[row];
        if(!amount) continue;
        auto& held=item==ItemArt::Water?n.drinkingWater:item==ItemArt::Ration?n.meals:n.belongings[item];
        int carried=amount;
        if(amount<0) {
            if(auto* storage=TradeStorage(n,item)) {
                const int reserve=item==ItemArt::Water || item==ItemArt::Crop || item==ItemArt::MedicalSupplies?1:
                    item==ItemArt::Wood && n.crateOrderPending?kCrateWood:
                    (item==ItemArt::Scrap || item==ItemArt::MachinePart) && HasResidentPowerOrder(i)?kWorkshopMaterialCost:0;
                const int fromHome=(std::min)(-amount,(std::max)(0,*storage-reserve));
                *storage-=fromHome;
                carried+=fromHome;
            }
        }
        held+=carried;
        m_Age.Move(item,m_Resources[item],amount);
        m_Resources[item]-=amount;
        auto& summary=amount>0?given:received;
        if(!summary.empty()) summary+=L", ";
        summary+=std::wstring(ItemArt::Name(item))+L" ×"+std::to_wstring(std::abs(amount));
        if(amount>0) {
            if(!fulfilled) offered=item;
            if(n.social.requestedItem==item && n.social.promisedUntil>=0.f) fulfilled=true;
        }
    }
    RecordTrade(i,offered);
    if(fulfilled) {
        n.social.requestedItem=-1;n.social.promisedUntil=-1.f;
        RememberPlayer(i,SocialEvent::Fulfilled,offered,0);
    }
    if(m_HomeVisitor.resident==i) FinishHomeVisit();
    m_Sounds.emit(GameSound::Cue::Exchange);
    SetDialogue(L"교환 완료\n건넨 물품   "+given+L"\n받은 물품   "+received);
    return true;
}

void PrototypeWorld::UseSite(bool chooseBarterItem)
{
    if(!RequireBackpack()) return;
    if(IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    const auto pending=m_PendingBarter;
    if(!chooseBarterItem && pending.resident>=0) {
        if(m_DialogueRemaining<=0.f) {ShowBarterOffer(pending.resident,pending.item);return;}
        if(CompleteBarter(pending.resident,pending.item) && m_HomeVisitor.resident==pending.resident)
            FinishHomeVisit();
        return;
    }
    if(m_ConversingResident>=0) {
        const int resident=FindResidentForAction();
        if(resident<0) {SetDialogue("[물물교환] 대화 상대에게 가까이 가세요.");return;}
        if(m_HomeVisitor.resident==resident && HandleHomeVisitor(true,chooseBarterItem)) return;
        if(BarterWithResident(resident,chooseBarterItem) && m_HomeVisitor.resident==resident) FinishHomeVisit();
        return;
    }
    if(HandleHomeVisitor(true,chooseBarterItem)) return;
    if(!chooseBarterItem && NearWaterPoint()) {ServiceWaterPump();return;}
    if(!chooseBarterItem && (TendPlayerCrop() || UsePowerStation() || UsePlayerWorkshop())) return;
    if(chooseBarterItem || (!NearWaterPoint() &&
       InteractionSiteType()!=WorldContent::TypeId(WorldContent::FacilityType::IntegratedWaterFacility))) {
        const int resident=FindNearbyResident();
        if(resident>=0) {BarterWithResident(resident,chooseBarterItem);return;}
    }
    if(chooseBarterItem) SetDialogue("[물물교환] 거래할 주민에게 가까이 가세요.");
    else ServiceWaterPump();
}

bool PrototypeWorld::IsBarterItem(int item)
{
    return std::find(std::begin(kBarterItems),std::end(kBarterItems),item)!=std::end(kBarterItems);
}

const char* PrototypeWorld::BarterRefusal(int resident,int item) const
{
    const auto& npc=m_Residents[resident];
    if(npc.debtOverdue) return "기한이 지난 작물을 먼저 돌려주세요.";
    if(npc.theftWitnessed && npc.missingItem>=0) return "가져간 물건을 먼저 돌려주세요.";
    if(!CanHost(npc) || npc.relationship<0 ||
       (size_t(resident)<m_ResidentThreats.size() && m_ResidentThreats[resident]>=0))
        return "주민이 지금은 교환할 수 없습니다.";
    if(!CanUseBackpack()) return "거래하려면 배낭이 가까이 있어야 합니다.";
    if(!IsBarterItem(item) || m_Resources[item]<=0)
        return "교환할 품목이 배낭에 없습니다. 작물·목재·기계부품·고철·식수를 가져오세요.";
    if(npc.meals<2) return "주민에게 교환할 여분 보존식이 없습니다.";
    if(item==ItemArt::Water) {
        if(ResidentNeed(resident,item)<3) return "주민은 지금 거래할 만큼 식수가 부족하지 않습니다.";
    } else if(npc.belongings[item]>=kResidentStorageLimit) return "주민의 소지품에 더 받을 공간이 없습니다.";
    if(item==ItemArt::Wood && ((!npc.crateOrderPending && npc.personalCrates>0) ||
       npc.homeSupplies[item]>=kCrateWood-npc.belongings[item]))
        return "주민은 보관 상자에 필요한 목재를 이미 갖췄습니다.";
    if((item==ItemArt::MachinePart || item==ItemArt::Scrap) && (!HasResidentPowerOrder(resident) ||
       npc.homeSupplies[item]>=kWorkshopMaterialCost-npc.belongings[item]))
        return "주민에게 이 자재가 필요한 공방 작업이 없습니다.";
    // One unit leaves the bag before one unit enters it.
    if(ResourceLoad()>120) return "배낭에 교환품을 받을 공간이 없습니다.";
    return nullptr;
}

int PrototypeWorld::ChooseBarterItem(int resident,int after,bool preferWorkSupplies) const
{
    int first=0;
    const int count=int(sizeof(kBarterItems)/sizeof(kBarterItems[0]));
    for(int i=0;i<count;++i) if(kBarterItems[i]==after) first=i+1;
    int selected=-1,highest=-1;
    for(int i=0;i<count;++i) {
        const int item=kBarterItems[(first+i)%count];
        if(BarterRefusal(resident,item)) continue;
        if(!preferWorkSupplies) return item;
        const int demand=ResidentNeed(resident,item);
        if(demand>highest) {selected=item;highest=demand;}
    }
    return selected;
}

bool PrototypeWorld::BarterWithResident(int resident,bool chooseItem,int visitorRequest)
{
    if(!chooseItem && visitorRequest<0) {
        OpenResidentMenu(resident,true);
        return false;
    }
    int item=visitorRequest;
    if(chooseItem) {
        const int previous=chooseItem && m_PendingBarter.resident==resident?m_PendingBarter.item:visitorRequest;
        item=ChooseBarterItem(resident,previous);
    }
    if(item<0) {
        const auto held=std::find_if(std::begin(kBarterItems),std::end(kBarterItems),
            [&](int candidate){return m_Resources[candidate]>0;});
        item=held==std::end(kBarterItems)?ItemArt::Crop:*held;
    }
    if(!chooseItem && item==ItemArt::Crop) return CompleteBarter(resident,item);
    ShowBarterOffer(resident,item);
    return false;
}

void PrototypeWorld::ShowBarterOffer(int resident,int item)
{
    if(!PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[물물교환] 거래를 제안한 주민에게 가까이 가세요.");return;
    }
    if(const char* reason=BarterRefusal(resident,item)) {
        SetDialogue("[물물교환] "+std::string(reason));return;
    }
    const auto& npc=m_Residents[resident];
    const std::string reason=npc.social.requestedItem==item?"약속한 물품":
        item==ItemArt::Water?"마실 물 부족":
        (item==ItemArt::MachinePart || item==ItemArt::Scrap)?"공방 주문에 부족한 자재":
        item==ItemArt::Wood && npc.crateOrderPending?"보관 상자에 부족한 목재":"여분 식량과 교환";
    SetDialogue("[물물교환 제안] "+std::string(SocialItemName(item))+" 1개 ↔ 보존 식량 1개\n"+
        reason+" · 교환 후 주민 보존식 "+std::to_string(npc.meals-1)+"개\nEnter 수락 · Shift+Enter 품목 선택",
        m_ConversingResident==resident?resident:-1);
    m_PendingBarter={resident,item};
}

bool PrototypeWorld::CompleteBarter(int resident,int item)
{
    if(!RequireBackpack()) return false;
    if(!PlayerCanReach(m_Residents[resident])) {
        SetDialogue("[물물교환] 거래를 제안한 주민에게 가까이 가세요.");return false;
    }
    if(const char* reason=BarterRefusal(resident,item)) {
        SetDialogue("[물물교환] "+std::string(reason));return false;
    }
    auto& npc=m_Residents[resident];
    UpdateSocial(resident);
    const bool promised=npc.social.requestedItem==item && npc.social.promisedUntil>=0.f;
    if(promised) {
        npc.social.requestedItem=-1;
        npc.social.promisedUntil=-1.f;
    }
    m_Age.Move(item,m_Resources[item],1);
    --m_Resources[item];
    ++m_Resources[ItemArt::Ration];
    --npc.meals;
    if(item==ItemArt::Water) ++npc.drinkingWater;
    else ++npc.belongings[item];
    RecordTrade(resident,item);
    if(promised) RememberPlayer(resident,SocialEvent::Fulfilled,item,0);
    SetDialogue("[물물교환] "+std::string(SocialItemName(item))+" 1개를 건네고 보존 식량 1개를 받았습니다."+
        (promised?"\n요청하던 물품이 전달되어 약속을 마쳤습니다.":""),
        m_ConversingResident==resident?resident:-1);
    m_FeedbackItem=ItemArt::Ration;
    return true;
}
