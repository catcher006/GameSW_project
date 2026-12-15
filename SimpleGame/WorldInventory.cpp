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

int PrototypeWorld::WorkshopDistrict() const
{
    return m_LocalWorkshop>=0?m_Facilities[m_LocalWorkshop].district:m_Cities[m_StartCity].firstDistrict;
}

namespace {
enum class CraftSite { Hand, Stove, Bench, WaterPoint };
struct HouseholdRecipe {
    int result, first, quantity, second=-1, third=-1, tool=-1;
    CraftSite site=CraftSite::Hand;
    int seconds=2;
};
constexpr HouseholdRecipe recipes[]={
    {ItemArt::ClothWrap,ItemArt::CleanCloth,1},
    {ItemArt::Bandage,ItemArt::CleanCloth,1,ItemArt::Thread,-1,ItemArt::Needle},
    {ItemArt::Thread,ItemArt::Fiber,2},
    {ItemArt::CleanCloth,ItemArt::Fiber,2,ItemArt::Water},
    {ItemArt::Needle,ItemArt::Scrap,1,-1,-1,-1,CraftSite::Bench},
    {ItemArt::Wire,ItemArt::Scrap,1,ItemArt::Electronics,-1,-1,CraftSite::Bench},
    {ItemArt::Battery,ItemArt::Cell,1,ItemArt::Wire,-1,-1,CraftSite::Bench},
    {ItemArt::Flashlight,ItemArt::Electronics,1,ItemArt::Wire,ItemArt::Glass,-1,CraftSite::Bench,4},
    {ItemArt::Battery,ItemArt::SpentBattery,1,ItemArt::Cell,-1,-1,CraftSite::Bench},
    {ItemArt::Jacket,ItemArt::CleanCloth,2,ItemArt::Thread,-1,ItemArt::Needle},
    {ItemArt::Workwear,ItemArt::CleanCloth,2,ItemArt::Thread,ItemArt::Fiber,ItemArt::Needle},
    {ItemArt::Boots,ItemArt::CleanCloth,1,ItemArt::Thread,ItemArt::Fiber,ItemArt::Needle},
    {ItemArt::Flour,ItemArt::Grain,1,-1,-1,-1,CraftSite::Stove},
    {ItemArt::Dough,ItemArt::Flour,1,ItemArt::Water},
    {ItemArt::Bread,ItemArt::Dough,1,-1,-1,-1,CraftSite::Stove,5},
    {ItemArt::Pot,ItemArt::Scrap,2,-1,-1,-1,CraftSite::Bench},
    {ItemArt::Soup,ItemArt::Potato,1,ItemArt::Carrot,ItemArt::Water,ItemArt::Pot,CraftSite::Stove,4},
    {ItemArt::Soup,ItemArt::Crop,1,ItemArt::Fish,ItemArt::Water,ItemArt::Pot,CraftSite::Stove,4},
    {ItemArt::Water,ItemArt::EmptyBottle,1,-1,-1,-1,CraftSite::WaterPoint},
    {ItemArt::Glass,ItemArt::EmptyBottle,1,-1,-1,-1,CraftSite::Bench},
    {ItemArt::CleanCloth,ItemArt::Jacket,1,ItemArt::Water},
    // Crop stacks represent harvested produce. Sorting uses up the whole
    // unit, so it cannot also be eaten, traded or handed over to a resident.
    {ItemArt::Seed,ItemArt::Crop,1},
    {ItemArt::Grain,ItemArt::Crop,1},
    {ItemArt::Soup,ItemArt::Crop,2,ItemArt::Water,-1,ItemArt::Pot,CraftSite::Stove,4},
    {ItemArt::Water,ItemArt::RawWater,1,ItemArt::EmptyBottle,-1,ItemArt::Pot,CraftSite::Stove,4},
    {ItemArt::CleanCloth,ItemArt::Workwear,1,ItemArt::Water},
    {ItemArt::Thread,ItemArt::CleanCloth,1,-1,-1,ItemArt::Needle},
    {ItemArt::MedicalSupplies,ItemArt::Herb,2,ItemArt::CleanCloth,ItemArt::Water,-1,CraftSite::Bench,4},
    {ItemArt::Electronics,ItemArt::Upgrade,1,-1,-1,-1,CraftSite::Bench,3},
    {ItemArt::Ration,ItemArt::Fish,1,ItemArt::Grain,-1,ItemArt::Pot,CraftSite::Stove,6},
};
const wchar_t* StationName(CraftSite site) {
    switch(site) {
    case CraftSite::Bench: return L"작업대";
    case CraftSite::Stove: return L"주방";
    case CraftSite::WaterPoint: return L"공동 급수대";
    default: return L"손";
    }
}
}

int PrototypeWorld::HouseholdRecipeCount() { return int(sizeof(recipes)/sizeof(*recipes)); }

std::wstring PrototypeWorld::RecipeError(int index) const
{
    const auto& r=recipes[index];
    if(r.result==ItemArt::MedicalSupplies && m_Knowledge[3]<1)
        return L"생물 기초 지식이 필요합니다. 농사 안내 칩 또는 관련 시설 자료를 확인하세요.";
    if(r.site==CraftSite::WaterPoint && (!NearWaterPoint() || !m_WaterServings))
        return L"물이 남아 있는 공동 급수대로 이동하세요.";
    if(r.site==CraftSite::Stove || r.site==CraftSite::Bench) {
        const int address=HomeAddress(m_Interior);
        if(address>=0 && !CanShareFurniture(address)) return L"주인의 허락이 필요합니다.";
        const bool cooking=r.site==CraftSite::Stove;
        bool allowed=!cooking && IsPlayersHome(address) && CanUseHomeSpot(HomeUse::Work);
        const auto& decor=RoomDecorations();
        for(int i=0;!allowed && i<int(decor.size());++i) {
            const int kind=SupplyMesh::kind(decor[i].asset);
            if(cooking?kind==SupplyMesh::Kitchen:(kind==SupplyMesh::ToolDesk || kind==SupplyMesh::ToolRack))
                allowed=CanReachFurniture(i,1.8f);
        }
        if(!allowed) return cooking?L"주택 주방 앞으로 이동하세요.":L"공방 작업대 또는 내 집 작업 자리로 이동하세요.";
    }
    for(int item:{r.first,r.second,r.third,r.tool}) if(item>=0) {
        const int amount=item==r.first?r.quantity:1;
        if(m_Resources[item]<amount) {
            auto message=std::wstring(ItemArt::Name(item))+L" "+std::to_wstring(amount-m_Resources[item])+L"개 부족";
            if(r.result==ItemArt::Bandage && m_Resources[ItemArt::CleanCloth]) message+=L" · 옷감만으로 임시 붕대 제작 가능";
            if(r.result==ItemArt::Soup && m_Resources[ItemArt::Crop]>=2) message+=L" · 작물 2개를 쓰는 수프 조리법도 있습니다.";
            if(item==ItemArt::Water) message+=L" · 공동 급수대에서 빈 물병을 채우세요.";
            return message;
        }
    }
    return {};
}
int PrototypeWorld::FavoriteCraftItem() const
{
    return m_FavoriteRecipe<0 || m_FavoriteRecipe>=HouseholdRecipeCount()?-1:recipes[m_FavoriteRecipe].result;
}

std::wstring PrototypeWorld::CraftProgress() const
{
    const float remaining=fmaxf(0.f,m_CookUntil-m_WorldSeconds);
    const int percent=(std::max)(0,100-int(ceilf(100.f*remaining/recipes[m_Recipe].seconds)));
    return std::wstring(L"[제작 중] ")+ItemArt::Name(recipes[m_Recipe].result)+L" · "+
        std::to_wstring(percent/5*5)+L"% · "+std::to_wstring(int(ceilf(remaining)))+L"초 · 이동 또는 Esc로 중단";
}

void PrototypeWorld::ConsumeFeedback(int item)
{
    using namespace ItemArt;
    const bool crunchy=item==Carrot || item==Potato || item==Crop;
    Gesture(item==Water?PlayerMotion::Sip:item==Soup?PlayerMotion::Bowl:crunchy?PlayerMotion::Bite:14);
    m_Sounds.emit(item==Water?GameSound::Cue::Drink:item==Soup?GameSound::Cue::Soup:
        crunchy?GameSound::Cue::Crunch:GameSound::Cue::Meal);
}

void PrototypeWorld::OpenCrafting()
{
    if(Riding()) return;
    if(!RequireBackpack()) return;
    if(IsIncapacitated() || BackpackBusy() || m_Sleeping) return;
    if(m_Recipe>=0) {
        SetDialogue(CraftProgress());
        return;
    }
    m_RecipeRows={};
    std::wstring panel=L"제작 "+std::to_wstring(m_CraftPage+1)+L"/"+std::to_wstring((HouseholdRecipeCount()+2)/3)+
        L" · 1~3 제작 · Space 다음 · Shift+번호★ · 4★";
    for(int slot=0;slot<3;++slot) {
        const int index=m_CraftPage*3+slot;
        if(index>=HouseholdRecipeCount()) break;
        const auto& r=recipes[index];
        const size_t start=panel.size()+1;
        panel+=L"\n"+std::to_wstring(slot+1)+(m_FavoriteRecipe==index?L"★ ":L" ")+ItemArt::Name(r.result)+L" ["+StationName(r.site)+L"]";
        if(index==m_InterruptedRecipe) panel+=L" 이어서";
        for(int item:{r.first,r.second,r.third,r.tool}) if(item>=0) {
            const int needed=item==r.first?r.quantity:1;
            panel+=m_Resources[item]<needed?L" !":L" ";
            panel+=ItemArt::Name(item);
            if(item==r.tool) panel+=L"◇";
            else panel+=std::to_wstring((std::min)(m_Resources[item],needed))+L"/"+std::to_wstring(needed);
        }
        m_RecipeRows[slot]={r.result,RecipeError(index).empty(),m_FavoriteRecipe==index,panel.substr(start)};
    }
    SetDialogue(panel);
    m_CraftingOpen=true;
}
void PrototypeWorld::CycleCrafting()
{
    m_CraftPage=(m_CraftPage+1)%((HouseholdRecipeCount()+2)/3);
    OpenCrafting();
}
void PrototypeWorld::SelectRecipe(int index,bool favorite)
{
    if(!m_CraftingOpen || m_Recipe>=0 || index<0 || index>3 || IsIncapacitated() || BackpackBusy() || m_Sleeping) return;
    index=index==3?m_FavoriteRecipe:m_CraftPage*3+index;
    if(index<0 || index>=HouseholdRecipeCount()) return;
    if(favorite) {m_FavoriteRecipe=m_FavoriteRecipe==index?-1:index;OpenCrafting();return;}
    auto error=RecipeError(index);
    if(!error.empty()) {SetDialogue(L"[제작] "+error);return;}
    m_Recipe=index;
    m_CookUntil=m_WorldSeconds+(m_InterruptedRecipe==index?m_InterruptedSeconds:float(recipes[index].seconds));
    m_InterruptedRecipe=-1;m_InterruptedSeconds=0.f;
    Gesture(4);
    OpenCrafting();
}
void PrototypeWorld::CancelCrafting()
{
    if(m_Recipe<0) return;
    m_InterruptedRecipe=m_Recipe;
    m_InterruptedSeconds=fminf(float(recipes[m_Recipe].seconds),fmaxf(.05f,m_CookUntil-m_WorldSeconds));
    m_Recipe=-1;m_CookUntil=0.f;
    SetDialogue("[제작 중단] 같은 조리법을 고르면 이어서 만듭니다. 다른 제작을 시작하면 진행도가 사라집니다.");
}
void PrototypeWorld::UpdateExposure(float dt,float rain)
{
    const float hours=dt/DayLighting::SecondsPerHour;
    const bool sheltered=m_Interior.model>=0;
    const bool coat=m_Outfit==ItemArt::Jacket;
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    const auto calendar=DayLighting::CalendarAt(m_WorldSeconds);
    const bool night=hour<calendar.sunrise || hour>=calendar.sunset;
    const float soak=sheltered?0.f:rain*(coat?22.f:85.f);
    const float dry=sheltered?(m_Sleeping?60.f:40.f):night?7.f:18.f;
    m_Wetness=fminf(100.f,fmaxf(0.f,m_Wetness+hours*(soak-dry*(1.f-rain))));
    const float loss=(night?8.f:0.f)+calendar.winter*12.f+m_Wetness*.26f+(m_Satiety<kLowNeed?5.f:0.f);
    const float heat=(coat?20.f:m_Outfit==ItemArt::Workwear?9.f:5.f)+(m_PlayerMoving?6.f:0.f);
    const float previous=m_Chill;
    m_Chill=fminf(100.f,fmaxf(0.f,m_Chill+hours*(sheltered?-36.f:loss-heat)));
    if(previous<45.f && m_Chill>=45.f && m_DialogueRemaining<=0.f)
        SetDialogue("[추위] 기력 회복이 느려집니다. 외투를 입거나 실내에서 몸을 말리세요.");
}

float PrototypeWorld::ShelfDays(int item)
{
    using namespace ItemArt;
    switch(item) {
    case Fish:case Dough: return 1.f;
    case Soup:return 1.5f;
    case Bread:return 3.f;
    case Crop:case Carrot:case Potato:return 5.f;
    default:return 0.f;
    }
}

float PrototypeWorld::SleepEfficiency() const
{
    float quality=m_SleepOnSofa?.65f:1.f;
    if(m_Chill>=35.f || m_Wetness>=55.f) quality*=.80f;
    if(m_Contamination>=65.f || m_WoundRestRemaining>0.f) quality*=.90f;
    if(m_Interior.model>=0 && DoorProgress(m_Interior.facility,m_Interior.index)>.5f) quality*=.90f;
    return quality;
}

void PrototypeWorld::Condition::Add(int item,int count,float age)
{
    if(count<=0 || !ShelfDays(item)) return;
    auto& rows=lots[item];
    auto at=std::lower_bound(rows.begin(),rows.end(),age,[](const Lot& lot,float t){return lot.age>t;});
    if(at!=rows.end() && at->age==age) at->count+=count;
    else rows.insert(at,{age,count});
    (*this)[item]=rows.front().age;
}

void PrototypeWorld::Condition::Sync(int item,int count)
{
    if(!ShelfDays(item)) return;
    auto it=lots.find(item);
    if(!count) {
        if(it!=lots.end()) lots.erase(it);
        (*this)[item]=0.f;
        return;
    }
    // Saves through v54 recorded only one age for the existing stack.
    if(it==lots.end()) { Add(item,count,(*this)[item]);return; }
    int known=0;
    for(const auto& row:it->second) known+=row.count;
    if(count>known) Add(item,count-known,0.f);
    else if(count<known) Move(item,known,known-count);
}

void PrototypeWorld::Condition::Move(int item,int count,int amount,Condition* to)
{
    if(amount<=0 || !ShelfDays(item)) return;
    Sync(item,count);
    auto& rows=lots[item];
    size_t used=0;
    while(amount && used<rows.size()) {
        auto& first=rows[used];
        const int n=(std::min)(first.count,amount);
        if(to) to->Add(item,n,first.age);
        amount-=n;first.count-=n;
        if(!first.count) ++used;
    }
    rows.erase(rows.begin(),rows.begin()+used);
    (*this)[item]=rows.empty()?0.f:rows.front().age;
    if(rows.empty()) lots.erase(item);
}

void PrototypeWorld::Condition::Advance(int item,int& count,float elapsed)
{
    Sync(item,count);
    if(!count) return;
    auto& rows=lots.at(item);
    for(auto& row:rows) row.age+=elapsed;
    auto fresh=rows.begin();
    while(fresh!=rows.end() && fresh->age>=1.f) {count-=fresh->count;++fresh;}
    rows.erase(rows.begin(),fresh);
    (*this)[item]=rows.empty()?0.f:rows.front().age;
    if(rows.empty()) lots.erase(item);
}

void PrototypeWorld::TransferAge(int site,int item,bool deposit,int amount)
{
    if(amount<=0) return;
    TransferCondition(m_StoredAge[site],m_PlayerLockers[site][item],item,deposit,amount);
}

void PrototypeWorld::TransferCondition(Condition& stored,int home,int item,bool deposit,int amount)
{
    if(ShelfDays(item)) {
        m_Age.Sync(item,m_Resources[item]);stored.Sync(item,home);
        if(deposit) m_Age.Move(item,m_Resources[item],amount,&stored);
        else stored.Move(item,home,amount,&m_Age);
        return;
    }
    auto& age=stored[item];
    auto& from=deposit?m_Age[item]:age;
    auto& to=deposit?age:m_Age[item];
    const int count=deposit?m_Resources[item]:home;
    to=fmaxf(to,from);
    if(amount==count || !ShelfDays(item)) from=0;
}

void PrototypeWorld::AgeSupplies(float dt)
{
    using namespace ItemArt;
    bool refresh=false;
    const auto wear=[&](int item) {
        if(item<0 || m_Resources[item]<=0 || m_Sleeping) return;
        const float activity=m_PlayerMoving?1.f:0.16f;
        const int old=int(m_Age[item]*100.f);
        m_Age[item]+=activity*(1.f+.006f*m_Wetness)*dt/(DayLighting::SecondsPerDay*(item==Boots?6.f:8.f));
        if(int(m_Age[item]*100.f)!=old) refresh=true;
        if(m_Age[item]>=1.f) {
            m_Age[item]=0;--m_Resources[item];
            if(item==Boots) m_Boots=false;else m_Outfit=-1;
            if(m_DialogueText.empty()) SetDialogue(std::wstring(Name(item))+L" · 낡아서 더 착용할 수 없습니다.");
        }
    };
    wear(m_Outfit);
    if(m_Boots) wear(Boots);
    const float elapsed=m_WorldSeconds-m_LastAging;
    if(elapsed<1.f) {
        if(refresh && m_BagOpen) RefreshBag(m_BagFilter);
        return;
    }
    m_LastAging=m_WorldSeconds;
    const float days=elapsed/DayLighting::SecondsPerDay;
    int spoiled=-1;
    auto ageStack=[&](PlayerInventory& items,Condition& age,float rate,bool bag) {
        for(int i:{Fish,Dough,Soup,Bread,Crop,Carrot,Potato}) {
            const int before=items[i];
            const float old=age[i];
            age.Advance(i,items[i],rate*days/ShelfDays(i));
            if(bag && (before!=items[i] || int(age[i]*100)!=int(old*100))) refresh=true;
            if(before!=items[i] && &items==&m_Resources) spoiled=i;
        }
        for(int i:{Jacket,Workwear,Boots}) if(!items[i]) age[i]=0;
    };
    ageStack(m_Resources,m_Age,1.f,true);
    auto stored=[&](PersonalLockers& lockers,LockerCondition& ages) {
        for(auto& entry:lockers) ageStack(entry.second,ages[entry.first],.55f,
            &lockers==&m_PlayerLockers && entry.first==m_BagSite);
    };
    stored(m_PlayerLockers,m_StoredAge);
    const bool power=!m_Containers.empty() && FridgePowered();
    for(auto& entry:m_Containers) {
        auto& box=entry.second;
        const bool fridge=box.asset==SupplyMesh::Fridge;
        ageStack(box.items,box.age,fridge?(power?.15f:1.f):.55f,StorageOpen() && entry.first==m_OpenBox);
    }
    for(auto it=m_CrateAge.begin();it!=m_CrateAge.end();) {
        auto site=GetWorkSite(it->first);
        it->second.Advance(Crop,site.storedCrops,.55f*days/ShelfDays(Crop));
        if(!site.storedCrops) it=m_CrateAge.erase(it);
        else ++it;
    }
    for(auto& body:m_Remains) {
        ageStack(body.items,body.age,1.f,false);
        stored(body.lockers,body.storedAge);
    }
    m_Dropped.erase(std::remove_if(m_Dropped.begin(),m_Dropped.end(),[&](DroppedObject& drop) {
        const float life=ShelfDays(drop.item);
        if(!life) return false;
        drop.age+=days/life;
        return drop.age>=1.f;
    }),m_Dropped.end());
    if(refresh && m_BagOpen) RefreshBag(m_BagFilter);
    if(spoiled>=0 && !m_Sleeping) {
        const std::wstring message=std::wstring(Name(spoiled))+L" · 상해서 버렸습니다.";
        if(m_BagOpen) m_BagResult=message;
        else if(m_DialogueText.empty()) SetDialogue(message);
    }
}

void PrototypeWorld::RepairBagSlot(int slot)
{
    const int row=m_BagPage*4+slot;
    if(!m_BagOpen || slot<0 || slot>=4 || row<0 || row>=int(m_BagItems.size()) ||
       m_Sleeping || IsIncapacitated() || !CanUseBackpack()) return;
    using namespace ItemArt;
    const int i=m_BagItems[row].item;
    if((i!=Jacket && i!=Workwear && i!=Boots) || !m_Resources[i]) return;
    ++m_BagRevision;
    if(m_Age[i]<.01f) {m_BagResult=L"수선할 곳이 없습니다.";return;}
    if(!m_Resources[Needle] || !m_Resources[Thread] || !m_Resources[CleanCloth]) {
        m_BagResult=L"수선에 바늘, 실 1개와 깨끗한 옷감 1개가 필요합니다.";return;
    }
    --m_Resources[Thread];--m_Resources[CleanCloth];
    m_Age[i]=0;
    RefreshBag(m_BagFilter);
    m_BagResult=std::wstring(Name(i))+L" 수선 완료";
    m_Sounds.emit(GameSound::Cue::Sew);
}

void PrototypeWorld::StepHousehold(float dt)
{
    using namespace ItemArt;
    if(IsIncapacitated()) { m_Recipe=-1;m_CookUntil=0.f;m_Outfit=-1;m_Boots=false;m_HandTool=-1; }
    if(!IsIncapacitated() && dt>0.f) {
        // Existing contamination is the inverse of cleanliness. These are
        // per-game-day rates so time advancement is consistent with sleep.
        const float day=dt/DayLighting::SecondsPerDay;
        const float rain=m_Interior.model<0?DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds).rain:0.f;
        AgeSupplies(dt);
        UpdateExposure(dt,rain);
        const float grime=m_PlayerMoving?(m_Outfit==Workwear?18.f:30.f)+(m_Boots?2.f:14.f)*rain:8.f;
        m_Contamination=fminf(100.f,m_Contamination+day*grime);
        float strain=m_Sleeping?(m_SleepOnSofa?-60.f:-90.f):0.f;
        if(m_Sleeping && m_Stress>0.f && HasHomeSpot(HomeUse::Rest) && CanUseHomeSpot(HomeUse::Rest)) strain-=20.f;
        if(!m_Sleeping) {
            if(m_Contamination>=55.f) strain+=25.f;
            if(m_Outfit!=ItemArt::Jacket) strain+=12.f*rain;
            if(m_Satiety<kLowNeed || m_Thirst<kLowNeed) strain+=25.f;
            if(m_Bleeding || m_WoundRestRemaining>0) strain+=16.f;
        }
        const float before=m_Stress;
        m_Stress=fminf(100.f,fmaxf(0.f,m_Stress+day*strain));
        if(before<60.f && m_Stress>=60.f && m_DialogueRemaining<=0.f && !m_Sleeping)
            SetDialogue("[스트레스] 기력 회복이 느려집니다. 독서나 충분한 수면으로 쉬세요. H 생활 상태");
    }
    if(m_Outfit>=0 && !m_Resources[m_Outfit]) m_Outfit=-1;
    if(!m_Resources[ItemArt::Boots]) m_Boots=false;
    if(!m_Resources[Flashlight] || m_Sleeping || IsIncapacitated() || !BackpackEquipped()) m_FlashlightOn=false;
    if(m_FlashlightOn) {
        m_FlashlightCharge=fmaxf(0.f,m_FlashlightCharge-dt*.5f);
        if(m_FlashlightCharge<=0.f) {
            m_FlashlightOn=false;
            const bool spare=std::any_of(m_SpareLamps.begin(),m_SpareLamps.end(),[](float value){return value>0.f;});
            SetDialogue(spare?"[손전등] 방전되었습니다. 배낭에서 예비 손전등을 켜세요.":
                "[손전등] 방전되었습니다. 배낭에서 건전지를 교체하세요.");
        }
    }
    if(m_Recipe<0) return;
    if(m_MoveLeft || m_MoveRight || m_MoveUp || m_MoveDown) {CancelCrafting();return;}
    if(m_Sleeping || !CanUseBackpack()) {CancelCrafting();return;}
    if(m_WorldSeconds<m_CookUntil) {
        if(!m_BagOpen && m_DialogueText.compare(0,6,L"[제작 중]")==0)
            m_DialogueText=CraftProgress();
        return;
    }
    const int index=m_Recipe;
    m_Recipe=-1;m_CookUntil=0.f;
    const auto error=RecipeError(index);
    if(!error.empty()) {SetDialogue(L"[제작 취소] "+error);return;}
    const auto& r=recipes[index];
    m_Age.Move(r.first,m_Resources[r.first],r.quantity);
    if(r.second>=0) m_Age.Move(r.second,m_Resources[r.second],1);
    if(r.third>=0) m_Age.Move(r.third,m_Resources[r.third],1);
    m_Resources[r.first]-=r.quantity;
    if(r.second>=0) --m_Resources[r.second];
    if(r.third>=0) --m_Resources[r.third];
    if(r.site==CraftSite::WaterPoint) --m_WaterServings;
    if(r.second==ItemArt::Water || r.third==ItemArt::Water) ++m_Resources[EmptyBottle];
    if(r.result==Battery) ++m_Resources[EmptyCell];
    m_Age.Sync(r.result,m_Resources[r.result]);
    m_Age.Add(r.result,1,0.f);
    ++m_Resources[r.result];
    if(m_Outfit>=0 && !m_Resources[m_Outfit]) m_Outfit=-1;
    if(!m_Resources[ItemArt::Boots]) m_Boots=false;
    m_Sounds.emit(r.site==CraftSite::Stove?GameSound::Cue::Cook:r.tool==ItemArt::Needle?GameSound::Cue::Sew:
        r.result==ItemArt::ClothWrap || r.result==ItemArt::Thread?GameSound::Cue::Cut:GameSound::Cue::Craft);
    SetDialogue(std::wstring(L"[제작 완료] ")+Name(r.result)+L" +1");
    m_FeedbackItem=r.result;
}
void PrototypeWorld::ToggleFlashlight()
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    if(!m_Resources[ItemArt::Flashlight]) {
        SetDialogue("[조명] 손전등이 없습니다. 생활물자 공급점이나 소방서에서 찾아보세요.");
        return;
    }
    TryHouseholdItem(ItemArt::Flashlight);
}

void PrototypeWorld::TryHouseholdItem(int item)
{
    using namespace ItemArt;
    if(m_Resources[item]<=0) return;
    switch(item) {
    case ClothWrap: case Bandage:
        if(ApplyBandage(item==ClothWrap)) --m_Resources[item];
        break;
    case Boots:
        m_Boots=!m_Boots;
        SetDialogue(std::wstring(m_Boots?L"[착용] ":L"[벗기] ")+Name(item));
        break;
    case Jacket: case Workwear:
        m_Outfit=m_Outfit==item?-1:item;
        SetDialogue(std::wstring(m_Outfit<0?L"[벗기] ":L"[착용] ")+Name(item));
        break;
    case Flashlight: case Battery:
        if(!m_Resources[Flashlight]) {SetDialogue("손전등이 필요합니다.");return;}
        if(!BackpackEquipped()) {SetDialogue("손전등을 사용하려면 배낭을 먼저 메세요.");return;}
        if(item==Flashlight && m_FlashlightCharge<=0.f) {
            const auto spare=std::max_element(m_SpareLamps.begin(),m_SpareLamps.end());
            if(spare!=m_SpareLamps.end() && *spare>0.f) {
                std::swap(m_FlashlightCharge,*spare);
                m_FlashlightOn=false;
            }
        }
        if(item==Battery || m_FlashlightCharge<=0.f) {
            if(m_FlashlightCharge>0.f) {SetDialogue("아직 건전지가 남았습니다.");return;}
            if(!m_Resources[Battery]) {SetDialogue("새 건전지가 필요합니다.");return;}
            --m_Resources[Battery];++m_Resources[SpentBattery];
            m_Sounds.emit(GameSound::Cue::Battery);
            m_FlashlightCharge=100.f;m_FlashlightOn=false;
        }
        m_FlashlightOn=!m_FlashlightOn;
        m_Sounds.emit(GameSound::Cue::Switch);
        SetDialogue(std::wstring(m_FlashlightOn?L"[손전등 켜기] ":L"[손전등 끄기] ")+std::to_wstring(int(ceilf(m_FlashlightCharge)))+L"%");
        break;
    case Bread: case Soup: case Potato: case Carrot:
        if(m_Satiety>=100.f && (item!=Soup || m_Thirst>=100.f)) {SetDialogue("배가 부릅니다.");return;}
        m_Age.Move(item,m_Resources[item],1);
        --m_Resources[item];
        m_Satiety=fminf(100.f,m_Satiety+(item==Soup?45.f:item==Bread?32.f:9.f));
        if(item==Soup) m_Thirst=fminf(100.f,m_Thirst+20.f);
        ConsumeFeedback(item);
        SetDialogue(std::wstring(L"[식사] ")+Name(item));
        break;
    default:
        // Prefer a recipe the player can actually make at this location.
        int firstMatch=-1;
        for(int i=0;i<HouseholdRecipeCount();++i) {
            const auto& r=recipes[i];
            if(r.first!=item && r.second!=item && r.third!=item && r.tool!=item) continue;
            if(firstMatch<0) firstMatch=i;
            if(RecipeError(i).empty()) {firstMatch=i;break;}
        }
        m_CraftPage=firstMatch<0?0:firstMatch/3;
        OpenCrafting();return;
    }
    m_FeedbackItem=item;
}

// Primary charge belongs to the first carried light. Pending charges form a
// stack in reverse transfer order. Untracked lamps from older saves start empty.
std::vector<float> PrototypeWorld::RemoveLamps(int count)
{
    std::vector<float> moved;
    int available=m_Resources[ItemArt::Flashlight];
    while(count-->0 && available>0) {
        moved.push_back(m_FlashlightCharge);
        --available;
        m_FlashlightCharge=0.f;
        if(!m_SpareLamps.empty()) {
            m_FlashlightCharge=m_SpareLamps.back();
            m_SpareLamps.pop_back();
        }
    }
    m_FlashlightOn=false;
    std::reverse(moved.begin(),moved.end());
    return moved;
}
void PrototypeWorld::ReceiveLamps(std::vector<float>& source,int count)
{
    int owned=m_Resources[ItemArt::Flashlight];
    while(count-->0) {
        const float charge=source.empty()?0.f:source.back();
        if(!source.empty()) source.pop_back();
        if(!owned++) m_FlashlightCharge=charge;
        else m_SpareLamps.push_back(charge);
    }
}
float PrototypeWorld::LoadFactor(float* kg,float* litres) const
{
    float mass=0.f,volume=0.f;
    for(int i=0;i<ItemArt::Count;++i) if(m_Resources[i]) {
        float weight=.25f,space=.4f;
        switch(i) {
        case ItemArt::Ore: case ItemArt::Stone: case ItemArt::MachinePart: weight=1.4f;space=.7f;break;
        case ItemArt::Wood: case ItemArt::BuildingMaterial: weight=.8f;space=2.f;break;
        case ItemArt::Water: case ItemArt::RawWater: case ItemArt::Fuel: weight=1.f;space=1.f;break;
        case ItemArt::EmptyBottle: weight=.05f;space=1.f;break;
        case ItemArt::Thread: case ItemArt::Needle: case ItemArt::Seed: case ItemArt::Herb: weight=.02f;space=.04f;break;
        case ItemArt::Jacket: case ItemArt::Workwear: case ItemArt::Boots: weight=1.f;space=3.f;break;
        case ItemArt::Pot: case ItemArt::Shaft: weight=1.7f;space=2.f;break;
        }
        mass+=weight*m_Resources[i];volume+=space*m_Resources[i];
    }
    if(kg) *kg=mass;
    if(litres) *litres=volume;
    return (std::max)(mass/35.f,volume/55.f);
}

void PrototypeWorld::HoldBagSlot(int slot)
{
    const int row=m_BagPage*4+slot;
    if(!m_BagOpen || !RequireBackpack() || IsIncapacitated() || m_Sleeping || BackpackBusy() ||
       slot<0 || slot>=4 || row<0 || row>=int(m_BagItems.size())) return;
    const int item=m_BagItems[row].item;
    if(item==ItemArt::Flashlight && m_Resources[item]) {TryHouseholdItem(item);return;}
    if((item!=ItemArt::Pick || !m_HasGatheringTool) && (item!=ItemArt::Drill || !HasDrill())) {
        SetDialogue("[손에 들기] 왼손은 손전등, 오른손은 채집 도구나 착암기를 들 수 있습니다.");
        return;
    }
    m_HandTool=m_HandTool==item?-1:item;
    SetDialogue(std::wstring(m_HandTool<0?L"[도구 넣기] ":L"[오른손] ")+ItemArt::Name(item));
}
void PrototypeWorld::DragBagSlot(int slot,int destination)
{
    const int row=m_BagPage*4+slot;
    if(!m_BagOpen || slot<0 || slot>=4 || row<0 || row>=int(m_BagItems.size()) ||
       IsIncapacitated() || m_Sleeping || BackpackBusy() || !RequireBackpack()) return;
    if(m_BagSite!=InventoryLockerSite()) {ShowResources();return;}
    const auto entry=m_BagItems[row];
    const int item=entry.item;
    if(destination==0) {
        if(!entry.count) {UseBagSlot(slot);return;}
        if(item==ItemArt::Jacket || item==ItemArt::Workwear || item==ItemArt::Boots) UseBagSlot(slot);
        else HoldBagSlot(slot);
        return;
    }
    if(destination==2) {DropBagSlot(slot);return;}
    if(destination!=1 || item<0 || item>=int(m_Resources.size()) ||
       (item>ItemArt::Chip && item<ItemArt::Shaft)) return;
    const int site=m_BagSite;
    if(!CanStoreAt(site)) {
        m_BagResult=L"거처의 보관 자리, 공방 또는 물류창고에서 보관할 수 있습니다.";
        ++m_BagRevision;return;
    }
    if(!m_Resources[item]) {UseBagSlot(slot);return;}
    if(!MoveStock(site,item,true,1)) {m_BagResult=L"보관할 공간이 없습니다."; ++m_BagRevision;return;}
    ShowResources();
    m_BagResult=std::wstring(ItemArt::Name(item))+L" 1개 보관";
}

void PrototypeWorld::DropBagSlot(int slot)
{
    if(Riding()) return;
    if(!RequireBackpack()) return;
    const int row=m_BagPage*4+slot;
    if(!m_BagOpen || IsIncapacitated() || m_Sleeping || BackpackBusy() || slot<0 || slot>=4 ||
       row<0 || row>=int(m_BagItems.size())) return;
    const int item=m_BagItems[row].item;
    if(!m_Resources[item] || (item>ItemArt::Chip && item<ItemArt::Shaft)) return;
    if(m_Dropped.size()>=kDropLimit || m_NextDrop==(std::numeric_limits<int>::max)()) {
        SetDialogue("내려놓은 물건을 먼저 회수하세요.");return;
    }
    DroppedObject drop;
    int facing=0;
    if(!FindGroundPlacement(drop.location,facing,true)) {
        SetDialogue("물건을 내려놓을 평평한 자리가 없습니다.");return;
    }
    PutDown(item,drop.location);
    ShowResources();
    m_BagResult=std::wstring(ItemArt::Name(item))+L" 내려놓음 · 근처에서 F로 회수";
}

void PrototypeWorld::PutDown(int item,const MovementLocation& location)
{
    DroppedObject drop;
    drop.location=location;
    drop.id=m_NextDrop++;drop.item=item;
    if(item==ItemArt::Flashlight) drop.charge=RemoveLamps(1).front();
    m_Age.Sync(item,m_Resources[item]);
    drop.age=m_Age[item];
    if(ShelfDays(item)) m_Age.Move(item,m_Resources[item],1);
    else m_Age[item]=0;
    m_Dropped.push_back(drop);
    m_Sounds.emit(GameSound::Cue::Drop);ItemSound(item);
    --m_Resources[item];
    if(m_Outfit==item && !m_Resources[item]) m_Outfit=-1;
    if(item==ItemArt::Boots && !m_Resources[item]) m_Boots=false;
}
bool PrototypeWorld::CanCollectDrop(const DroppedObject& drop) const
{
    const auto& loc=drop.location;
    const float dx=loc.x-m_PlayerX,dy=loc.y-m_PlayerY,reach=WorldContent::MetresToTiles(1.5f);
    if(dx*dx+dy*dy>reach*reach || IsIncapacitated() || m_Sleeping || !CanUseBackpack() || ResourceLoad()>=120)
        return false;
    const MovementLocation player={m_PlayerX,m_PlayerY,m_PlayerElevation,m_PlayerFloor,m_PlayerUsesBuildingSurface,m_Interior};
    MovementLocation reached{};
    return BackpackSurfaceMatches(player,loc) && TraceBackpackPath(loc.x,loc.y,reached);
}
bool PrototypeWorld::CollectDrop(int id)
{
    for(auto it=m_Dropped.begin();it!=m_Dropped.end();++it) {
        if((id!=-1 && it->id!=id) || !CanCollectDrop(*it)) continue;
        const int item=it->item;
        if(item==ItemArt::Flashlight) {
            std::vector<float> lamp{it->charge};
            ReceiveLamps(lamp,1);
        }
        if(ShelfDays(item)) {m_Age.Sync(item,m_Resources[item]);m_Age.Add(item,1,it->age);}
        else m_Age[item]=fmaxf(m_Age[item],it->age);
        ++m_Resources[item];
        m_Dropped.erase(it);
        Gesture(4);
        ItemSound(item);
        NotifyPickup(item);
        return true;
    }
    return false;
}

int PrototypeWorld::ItemGroup(int item)
{
    using namespace ItemArt;
    switch(item) {
    case Water: case Ration: case Fish: case Crop: case Grain: case Flour: case Dough:
    case Bread: case Potato: case Carrot: case Soup: return FoodGroup;
    case Herb: case MedicalSupplies: case Medkit: case Bandage: case ClothWrap: case CleanCloth: return CareGroup;
    case Boots: case Jacket: case Workwear: return ClothesGroup;
    case Pick: case Drill: case Flashlight: case Battery: case SpentBattery: case Pistol:
    case Ammo: case Pot: case Needle: return GearGroup;
    default: return MaterialGroup;
    }
}

const wchar_t* PrototypeWorld::BagFilterName() const
{
    static constexpr const wchar_t* names[]={L"전체",L"식량",L"의료",L"의류",L"장비",L"재료"};
    static_assert(sizeof(names)/sizeof(*names)==GroupCount,"Bag filter labels");
    return names[m_BagFilter];
}

void PrototypeWorld::CycleBagFilter()
{
    if(!m_BagOpen || BackpackBusy()) return;
    m_BagPage=0;
    m_BagFilter=(m_BagFilter+1)%GroupCount;
    ShowResources();
}

void PrototypeWorld::OpenWardrobe()
{
    m_StorageOpen=false;
    if(!RequireBackpack()) return;
    m_BagPage=0;
    RefreshBag(ClothesGroup);
    m_BagResult=L"의류를 선택해 입거나 벗으세요. 장화와 상의는 함께 착용할 수 있습니다.";
}

namespace {
bool UsableInTransit(int item)
{
    using namespace ItemArt;
    switch(item) {
        case Water: case Ration: case Crop: case Fish: case Medkit:
        case MedicalSupplies: case Herb: case ClothWrap: case Bandage:
        case Jacket: case Workwear: case Boots: case Flashlight: case Battery:
        case Bread: case Soup: case Potato: case Carrot: return true;
        default:return false;
    }
}
}

void PrototypeWorld::ShowResources()
{
    m_StorageOpen=false;
    if(!RequireBackpack()) return;
    RefreshBag(m_BagOpen?m_BagFilter:AllItems);
}

void PrototypeWorld::RefreshBag(int group)
{
    m_Investigating=false;
    m_PlaceItem=m_MoveDecor=m_PlaceRoom=-1;
    if(StorageOpen() && StorageAccessible()) {
        RefreshStorage();
        return;
    }
    m_StorageOpen=false;
    m_BagFilter=group;
    m_CraftingOpen=false;
    if(!m_BagOpen) m_Sounds.emit(GameSound::Cue::Zip);
    m_ConversingResident=-1;m_ResidentPanel=0;
    m_PendingBarter={};
    m_HomeLayoutOpen=false;
    const int site=CurrentWorkSite();
    m_BagSite=InventoryLockerSite();
    const auto locker=m_PlayerLockers.find(m_BagSite);
    const int workshop=WorkshopCityAt(site);
    const bool canRefine=workshop>=0 && m_CityWorkshops[workshop].stage>=WorkshopStage::Powered;
    m_BagItems.clear();
    m_DialoguePages.clear();
    for(int i=0;i<int(m_Resources.size());++i) {
        const int stored=locker==m_PlayerLockers.end()?0:locker->second[i];
        if(!m_Resources[i] && !stored) continue;
        const wchar_t* action=i>=ItemArt::CleanCloth?L"제작 (Ctrl+B)":L"공방·창고에 보관";
        if(!m_Resources[i]) action=L"보관함에서 꺼내기";
        else switch(i) {
        case ItemArt::Crop: case ItemArt::Fish: case ItemArt::Ration: action=L"먹기";break;
        case ItemArt::Water: action=L"마시기 · 수분 회복";break;
        case ItemArt::ClothWrap: case ItemArt::Bandage: action=L"붕대 감기";break;
        case ItemArt::Battery: action=L"건전지 교체";break;
        case ItemArt::Flashlight: action=m_FlashlightOn?L"끄기":L"켜기";break;
        case ItemArt::Boots: action=m_Boots?L"벗기":L"신기";break;
        case ItemArt::Jacket: case ItemArt::Workwear: action=m_Outfit==i?L"벗기":L"입기";break;
        case ItemArt::Bread: case ItemArt::Soup: case ItemArt::Potato: case ItemArt::Carrot: action=L"먹기";break;
        case ItemArt::Medkit: action=L"체력 +42 · 상처 치료";break;
        case ItemArt::Upgrade: action=L"분해 → 기계부품";break;
        case ItemArt::Chip: action=m_Knowledge[3]?L"생물 기초 · 학습 완료":L"생물 기초 배우기";break;
        case ItemArt::Shaft: action=L"동력 공방에서 장착";break;
        case ItemArt::Seed: action=L"재배 시설 입구 Enter";break;
        case ItemArt::EmptyCell: action=L"전력시설에서 충전";break;
        case ItemArt::Herb: action=L"치료";break;
        case ItemArt::MedicalSupplies: action=m_Bleeding?L"지혈":L"치료";break;
        case ItemArt::RawWater: action=L"시설 정수 · 주방에서 끓이기";break;
        case ItemArt::Wood: action=L"공방에서 상자 제작";break;
        case ItemArt::Stone: action=L"채굴 도구 제작";break;
        case ItemArt::Ore: if(canRefine) action=L"광석을 기계부품으로 가공";break;
        case ItemArt::Scrap: case ItemArt::MachinePart: action=L"주민에게 건네기";break;
        }
        m_BagItems.push_back({i,m_Resources[i],stored,action});
        if(ShelfDays(i)>0 || i==ItemArt::Jacket || i==ItemArt::Workwear || i==ItemArt::Boots) {
            const auto storedAge=m_StoredAge.find(m_BagSite);
            const float age=m_Resources[i]?m_Age[i]:storedAge==m_StoredAge.end()?0.f:storedAge->second[i];
            const int percent=int(ceilf(100.f*(1.f-age)));
            m_BagItems.back().lowCondition=percent<=20;
            m_BagItems.back().action+=(ShelfDays(i)>0?L" · 신선도 ":L" · 내구 ")+std::to_wstring(percent)+L"%";
            if(ShelfDays(i)>0 && m_Resources[i]>1) {
                m_Age.Sync(i,m_Resources[i]);
                const auto& rows=m_Age.lots.at(i);
                if(rows.size()>1) m_BagItems.back().action+=L"~"+std::to_wstring(int(ceilf(100.f*(1.f-rows.back().age))))+L"% · 오래된 순";
            }
            if(!ShelfDays(i) && m_Resources[i]) m_BagItems.back().action+=L" · 우클릭 수선";
        }
        if(i==ItemArt::Flashlight && m_Resources[i]) m_BagItems.back().action+=L" "+std::to_wstring(int(ceilf(m_FlashlightCharge)))+L"%";
    }
    if(m_Weapons.hasGun) {
        m_BagItems.push_back({ItemArt::Pistol,m_Weapons.ammo,0,L"장비 선택"});
        m_BagItems.push_back({ItemArt::Ammo,m_Weapons.reserve,0,L"장전"});
    } else if(m_Weapons.reserve>0) {
        m_BagItems.push_back({ItemArt::Ammo,m_Weapons.reserve,0,L"보유 탄약"});
    }
    if(m_HasGatheringTool) m_BagItems.push_back({ItemArt::Pick,1,0,std::wstring(m_HandTool==ItemArt::Pick?L"오른손 · 내구 ":L"채집 · 내구 ")+std::to_wstring(m_ToolUses)});
    if(HasDrill()) m_BagItems.push_back({ItemArt::Drill,1,0,std::wstring(m_HandTool==ItemArt::Drill?L"오른손 · 내구 ":L"착암 · 내구 ")+std::to_wstring(m_DrillUses)});
    if(Riding()) for(auto& row:m_BagItems)
        if(!UsableInTransit(row.item)) row.action=L"하차 후 사용";
    if(m_BagFilter!=AllItems) {
        m_BagItems.erase(std::remove_if(m_BagItems.begin(),m_BagItems.end(),[&](const BagEntry& row) {
            return ItemGroup(row.item)!=m_BagFilter;
        }),m_BagItems.end());
    }
    const int pages=(std::max)(1,(int(m_BagItems.size())+3)/4);
    m_BagPage=(std::min)(m_BagOpen?m_BagPage:0,pages-1);
    ++m_BagRevision;
    m_BagResult.clear();
    m_PickupNotice=false;
    m_BagOpen=true;m_MapOpen=false;m_VitalsOpen=false;m_InspectionPanel=false;m_FeedbackItem=-1;
    m_DialogueRemaining=1.f;
    float kg,litres;
    const bool heavy=LoadFactor(&kg,&litres)>1.f;
    m_DialogueText=std::wstring(heavy?L"과적 ":L"")+std::to_wstring(ResourceLoad())+L"/120 "+
        std::to_wstring(int(ceilf(kg)))+L"kg "+std::to_wstring(int(ceilf(litres)))+L"L  "+
        std::to_wstring(m_BagPage+1)+L"/"+std::to_wstring(pages);
}

void PrototypeWorld::UseLootSupply(int item)
{
    if((item==ItemArt::Water && m_Thirst>=99.f) ||
       (item==ItemArt::Ration && m_Satiety>=99.f && m_Stamina>=100.f) ||
       (item==ItemArt::Medkit && m_Health>=100.f && !m_Bleeding && m_WoundRestRemaining<=0.f)) {
        m_FeedbackItem=-1;
        m_BagResult.clear();
        ++m_BagRevision;
        m_DialogueText=L"지금은 충분히 회복했습니다.";
        return;
    }
    if(item==ItemArt::Chip && m_Knowledge[3]>0) {
        m_FeedbackItem=-1;
        m_BagResult=L"이미 아는 농사 기초입니다. 칩을 보관합니다.";
        ++m_BagRevision;
        return;
    }
    const int water=int(m_Thirst),food=int(m_Satiety),stamina=int(m_Stamina),health=int(m_Health);
    m_Age.Move(item,m_Resources[item],1);
    --m_Resources[item];
    switch(item) {
    case ItemArt::Water:
        ConsumeFeedback(item);
        ++m_Resources[ItemArt::EmptyBottle];
        m_Thirst=fminf(100.f,m_Thirst+kWaterRecovery);
        break;
    case ItemArt::Ration:
        ConsumeFeedback(item);
        m_Stamina=fminf(100.f,m_Stamina+38.f);
        m_Satiety=fminf(100.f,m_Satiety+24.f);
        break;
    case ItemArt::Medkit:
        m_Health=fminf(100.f,m_Health+42.f);
        Gesture(5);
        m_Bleeding=false;m_Wrapped=false;m_WoundRestRemaining=0.f;m_InjurySite=0;
        break;
    case ItemArt::Upgrade:
        ++m_Resources[ItemArt::MachinePart];
        break;
    case ItemArt::Chip:
        m_Knowledge[3]=1;
        break;
    }
    m_BagOpen=true;
    ShowResources();
    m_FeedbackItem=item;
    if(item==ItemArt::Upgrade || item==ItemArt::Chip) m_Sounds.emit(GameSound::Cue::Use);
    m_BagResult=std::wstring(ItemArt::Name(item))+L"  −1     ";
    const auto gain=[&](const wchar_t* label,int delta) {
        if(delta>0) m_BagResult+=std::wstring(label)+L" +"+std::to_wstring(delta)+L"   ";
    };
    gain(L"수분",int(m_Thirst)-water);
    gain(L"포만",int(m_Satiety)-food);
    gain(L"기력",int(m_Stamina)-stamina);
    gain(L"체력",int(m_Health)-health);
    if(item==ItemArt::Medkit && int(m_Health)==health) m_BagResult+=L"상처 치료   ";
    if(item==ItemArt::Chip) m_BagResult+=L"생물 기초 습득 · 파종 가능   ";
    if(item==ItemArt::Upgrade) m_BagResult+=L"기계 부품 +1   ";
    m_BagResult+=L"·   남은 수량 "+std::to_wstring(m_Resources[item]);
}

void PrototypeWorld::UseBagSlot(int slot)
{
    if(!RequireBackpack()) return;
    if(IsIncapacitated() || !m_BagOpen || BackpackBusy() || m_Sleeping || slot<0 || slot>=4 || m_BagPage*4+slot>=int(m_BagItems.size())) return;
    if(InventoryLockerSite()!=m_BagSite) {ShowResources();return;}
    const auto entry=m_BagItems[m_BagPage*4+slot];
    const int i=entry.item;
    if(Riding() && !UsableInTransit(i)) {
        m_BagResult=L"하차 후 사용할 수 있습니다.";
        ++m_BagRevision;return;
    }
    const bool inInventory=i<=ItemArt::Chip || i==ItemArt::Shaft || i==ItemArt::Seed || (i>=ItemArt::EmptyCell && i<ItemArt::Count);
    if(inInventory && !entry.count) {
        auto locker=m_PlayerLockers.find(m_BagSite);
        if(locker==m_PlayerLockers.end() || !locker->second[i]) {SetDialogue("해당 보관함에 가까이 가세요.");return;}
        const int amount=(std::min)(120-ResourceLoad(),locker->second[i]);
        if(amount<=0) {SetDialogue("배낭이 가득 찼습니다.");return;}
        if(!MoveStock(m_BagSite,i,false,amount)) {SetDialogue("해당 보관함에 가까이 가세요.");return;}
        ShowResources();return;
    }
    if(inInventory && !m_Resources[i]) {ShowResources();return;}
    if(i>=ItemArt::CleanCloth && i<ItemArt::Count) {
        const bool wardrobe=m_BagFilter==ClothesGroup;
        TryHouseholdItem(i);
        if(wardrobe) {
            const auto feedback=m_DialogueText;
            OpenWardrobe();
            if(m_BagOpen) {m_BagResult=feedback;m_FeedbackItem=i;}
        }
        return;
    }
    switch(i) {
    case ItemArt::Crop: case ItemArt::Fish: EatCrop(i);return;
    case ItemArt::Water: case ItemArt::Ration: case ItemArt::Medkit: case ItemArt::Upgrade: case ItemArt::Chip:
        UseLootSupply(i);return;
    case ItemArt::MedicalSupplies:
        if(m_Bleeding) {
            --m_Resources[i];
            Gesture(5);
            m_Bleeding=false;m_Wrapped=true;
            SetDialogue("[지혈] 의료 소모품 1개를 사용했습니다. 실내에서 쉬면 상처가 회복됩니다.");
            m_FeedbackItem=i;
            return;
        }
        // When the player is not bleeding, medical supplies retain their basic healing use.
        // Fall through to basic treatment.
    case ItemArt::Herb:
        if(m_Health>=100.f) {SetDialogue("체력이 충분합니다.");return;}
        Gesture(5);
        --m_Resources[i];m_Health=fminf(100.f,m_Health+(i==ItemArt::Herb?10.f:25.f));
        SetDialogue("[치료] "+std::string(kResourceNames[i])+" 1개를 사용했습니다.");m_FeedbackItem=i;return;
    case ItemArt::RawWater:
        if(InteractionSiteType()!=TypeId(FacilityType::IntegratedWaterFacility)) {SetDialogue("원수는 수자원시설에서 정수해 마십니다.");return;}
        ServiceWaterPump();return;
    case ItemArt::Shaft: {
        const int city=WorkshopCityAt(CurrentWorkSite());
        if(city>=0) {
            const auto stage=m_CityWorkshops[city].stage;
            if(stage==WorkshopStage::Idle || stage==WorkshopStage::ShaftOrdered) {
                UsePlayerWorkshop();
                return;
            }
        }
        SetDialogue("구동축이 필요한 동력 공방에서 장착하세요.");
        return;
    }
    case ItemArt::EmptyCell:
        if(!UsePowerStation(false)) SetDialogue("복구한 통합전력시설에서 빈 셀을 충전하세요.");
        return;
    case ItemArt::Wood: CraftCropCrate();return;
    case ItemArt::Stone: CraftGatheringTool();return;
    case ItemArt::Scrap: case ItemArt::MachinePart: {
        const int who=FindResidentForAction();
        if(who<0) {SetDialogue("부품을 받을 주민에게 가까이 가세요.");return;}
        if(!TransferToResident(who,i)) {SetDialogue("[인계] 지금은 부품을 더 받을 수 없습니다.");return;}
        SetDialogue(std::string(kResourceNames[i])+" 1개를 건넸습니다.\n"+SocialSummary(who,false));
        m_FeedbackItem=i;return;
    }
    case ItemArt::Pistol: DismissDialogue();SelectCombat();return;
    case ItemArt::Ammo: Reload();return;
    case ItemArt::Pick: case ItemArt::Drill: {
        const bool drill=i==ItemArt::Drill;
        auto& life=drill?m_DrillUses:m_ToolUses;
        if(life>0) {if(drill) DrillBedrock();else GatherResource();return;}
        const int part=drill?ItemArt::MachinePart:ItemArt::Scrap;
        if(InteractionSiteType()!=TypeId(FacilityType::FabricationRepairWorkshop) &&
           !(IsPlayersHome(HomeAddress(m_Interior)) && CanUseHomeSpot(HomeUse::Work))) {
            SetDialogue("공방 또는 거처 작업 자리에서 수리할 수 있습니다.");return;
        }
        if(!m_Resources[part]) {SetDialogue(std::wstring(ItemArt::Name(part))+L" 1개가 필요합니다.");return;}
        --m_Resources[part];
        life=drill?kDrillLife:kPickLife;
        SetDialogue("도구를 수리했습니다.");return;
    }
    case ItemArt::Ore: {
        const int city=WorkshopCityAt(CurrentWorkSite());
        if(city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered) {
            RefineOreDirectly(m_CityWorkshops[city]);
            return;
        }
        // Ore is stored like other raw materials where there is no restored machine.
    }
    default: {
        const int site=InventoryLockerSite();
        if(site<0 && IsPlayersHome(HomeAddress(m_Interior))) {
            SetDialogue("[보관] 지정한 보관 자리로 이동하세요. "+HomeSpotDirections(HomeUse::Storage));return;
        }
        if(!CanStoreAt(site)) {
            SetDialogue("공방이나 물류창고에 가면 이 물품을 개인 보관함에 넣을 수 있습니다.");return;
        }
        MoveStock(site,i,true,m_Resources[i]);ShowResources();return;
    }
    }
}

std::array<std::wstring,3> PrototypeWorld::PumpGuide() const
{
    if(IsIncapacitated() || m_WorldEnded) return {};
    const bool live=m_PumpState==PumpState::Operational;
    const bool fixed=m_PumpState==PumpState::Repaired;
    const bool diagnosed=m_PumpState==PumpState::Diagnosed;
    const bool shop=m_LocalWorkshop>=0 && !m_WorkshopPath.empty();
    const bool studied=shop && m_Facilities[m_LocalWorkshop].studied;
    const int wood=m_Resources[ItemArt::Wood];
    const bool needDrink=m_WaterServings==8 && m_Thirst<99.f;
    const bool waterFirst=!m_WaterInspected || (needDrink && !studied && !diagnosed);
    const bool needShop=!live && !fixed && !waterFirst && ((!diagnosed && !studied) || wood<2);
    const auto supplies=L"탱크 "+std::to_wstring(m_WaterServings)+L"/8   ·   비축 "+std::to_wstring(m_PumpReserve)+L"/8";
    // Keep the current goal in the world when an urgent need takes precedence.
    if(m_Sleeping) {
        const int minutes=int(DayLighting::WorldHour(m_WorldSeconds)*60.f);
        const int elapsed=int((m_WorldSeconds-m_SleepStart)*60.f/DayLighting::SecondsPerHour);
        return {std::wstring(m_SleepOnSofa?L"소파에서 휴식":L"침대에서 수면"),
            std::to_wstring(minutes/60)+L":"+(minutes%60<10?L"0":L"")+std::to_wstring(minutes%60)+L"  ·  피로 "+std::to_wstring(int(m_Fatigue)),
            std::to_wstring(elapsed/60)+L"시간 "+std::to_wstring(elapsed%60)+L"분 경과"};
    }
    if(m_Bleeding) {
        if(!CanUseBackpack()) return {L"출혈 중",L"배낭 옆에서 F로 회수",L"안전한 곳으로 이동하세요"};
        if(m_Resources[ItemArt::Bandage] || m_Resources[ItemArt::ClothWrap] || m_Resources[ItemArt::MedicalSupplies] || m_Resources[ItemArt::Medkit])
            return {L"출혈 중",L"B  붕대 또는 구급품 사용",L"지혈 후 침대에서 회복하세요"};
        if(m_Resources[ItemArt::CleanCloth])
            return {L"출혈 중",L"Ctrl+B  임시 붕대 만들기",L"깨끗한 옷감 사용  ·  B  처치"};
        return {L"출혈 중",L"의료시설에서 붕대 찾기",L"깨끗한 옷감으로 임시 붕대 제작"};
    }
    if(m_Recipe>=0 && m_Recipe<HouseholdRecipeCount()) {
        const int left=int(ceilf(fmaxf(0.f,m_CookUntil-m_WorldSeconds)));
        return {L"제작 중",std::wstring(ItemArt::Name(recipes[m_Recipe].result))+L"  ·  "+std::to_wstring(left)+L"초",L"이동 또는 Esc로 취소"};
    }
    const auto direction=[](float dx,float dy) {
        const float distance=std::hypot(dx,dy);
        const float sx=dx-dy,sy=dx+dy;
        const wchar_t* arrow=std::abs(sx)<std::abs(sy)*.42f?(sy>0?L"↑":L"↓"):
            std::abs(sy)<std::abs(sx)*.42f?(sx>0?L"→":L"←"):
            sy>0?(sx>0?L"↗":L"↖"):(sx>0?L"↘":L"↙");
        return std::wstring(arrow)+L" "+std::to_wstring(int(std::ceil(WorldContent::TilesToMetres(distance))))+L" m";
    };
    if(m_Thirst<kLowNeed) {
        if(m_WaterServings>0 && NearWaterPoint())
            return {L"수분 부족",L"E  급수 설비에서 바로 마시기",supplies};
        if(CanUseBackpack() && m_Resources[ItemArt::Water]>0)
            return {L"수분 부족",L"B  배낭에서 정수된 물 마시기",L"남은 식수 "+std::to_wstring(m_Resources[ItemArt::Water])+L"회분"};
        if(StarterItemsVisible() && CanUseBackpack() && !m_Loot[0].collected)
            return {L"수분 부족",L"선반에서 물병 줍기",L"B  배낭에서 마시기"};
        const auto distanceTo=[&](WalkTile p) {return std::hypot(p[0]-m_PlayerX,p[1]-m_PlayerY);};
        const WalkTile* target=m_WaterServings>0?&m_WaterPoint:nullptr;
        float best=target?distanceTo(*target):1e6f;
        if(CanUseBackpack() && ResourceLoad()<120) for(const auto& outlet:m_NeighborhoodWater) {
            if(!outlet.placed || (outlet.stock.resourceTaken>=WaterOutletRule(outlet).stock &&
               outlet.stock.resourceReadyAt>m_WorldSeconds)) continue;
            const float d=distanceTo(outlet.access);
            if(d<best) {target=&outlet.access;best=d;}
        }
        if(target) {
            const bool pump=target==&m_WaterPoint;
            return {L"수분 부족",std::wstring(pump?L"청록 수도전  ":L"파란 급수전  ")+
                direction((*target)[0]-m_PlayerX,(*target)[1]-m_PlayerY),
                m_Interior.model>=0?L"현관을 통해 밖으로 이동하세요":pump?L"E  수도전에서 마시기":L"F  식수 받기  ·  B  마시기"};
        }
        if(!CanUseBackpack()) return {L"수분 부족",L"F  내려둔 배낭 회수",L"급수전에서 식수를 담으세요"};
        return {L"수분 부족",ResourceLoad()>=120?L"배낭에 한 칸을 비우세요":L"급수전 보충을 기다리세요",L"물병이나 수프를 찾아보세요"};
    }
    if(m_Satiety<kLowNeed && m_Thirst>=kLowNeed) {
        const bool carried=CanUseBackpack() && (m_Resources[ItemArt::Ration] || m_Resources[ItemArt::Crop] ||
            m_Resources[ItemArt::Fish] || m_Resources[ItemArt::Bread] || m_Resources[ItemArt::Soup]);
        if(carried || m_LocalField>=0)
            return {L"포만 부족",carried?L"B  배낭에서 식량 먹기":L"F1 재배지 방향 확인",
                carried?L"식량을 선택하면 먹습니다":L"Q  조사  ·  G  수확  ·  B  먹기"};
    }
    if(!m_Destination.name.empty()) {
        const float dx=m_Destination.x-m_PlayerX,dy=m_Destination.y-m_PlayerY;
        const bool here=WorldContent::TilesToMetres(std::hypot(dx,dy))<2.5f;
        return {m_Destination.name,here?(m_Destination.kind==Shuttle?L"차량 가까이에서 E 탑승":L"입구 근처  ·  Q 조사"):direction(dx,dy)+L"  "+m_Destination.address,
            L"Ctrl+M  목적지 변경 · 안내 해제"};
    }
    if(m_Interior.model>=0 && !m_WaterInspected && StarterItemsVisible()) {
        const bool spare=std::any_of(m_Loot.begin(),m_Loot.end(),[](const auto& item){return !item.collected;});
        if(m_Fatigue>=kHighFatigue || m_Wrapped)
            return {L"내 거처  ·  회복",L"침대 옆에서 Shift+R",L"침대나 소파에서 쉴 수 있습니다"};
        if(!m_Resources[ItemArt::Water] && !m_Loot[0].collected)
            return {L"내 거처  ·  외출 준비",L"선반에서 물병을 챙기세요",L"F 줍기  ·  H 내 위치"};
        const bool packMeal=!m_Resources[ItemArt::Ration] && !m_Loot[1].collected;
        const bool packKit=!m_Resources[ItemArt::Medkit] && !m_Loot[2].collected;
        if(CanUseBackpack() && (packMeal || packKit))
            return {L"내 거처  ·  외출 준비",packMeal && packKit?L"선반에서 식량과 의료 키트 챙기기":
                packMeal?L"긴 이동에 대비해 식량 챙기기":L"부상에 대비해 의료 키트 챙기기",
                L"F 줍기  ·  B 배낭  ·  E 현관 열기"};
        return {L"내 거처  ·  외출 준비",L"출입문 앞에서 E로 열기",
            spare?L"B 배낭  ·  Ctrl+B 제작  ·  H 주소":L"밖으로 나가 청록 수도전 찾기"};
    }
    if(live && !NearWaterPoint() && m_WorldSeconds>m_PumpFlowUntil+5.f) {
        const int city=PlayerCity();
        if(city>=0 && city<int(m_CityWorkshops.size()) && m_CityWorkshops[city].site>=0) {
            const auto& local=m_CityWorkshops[city];
            if(local.oreOrder==OreOrder::Ready)
                return {L"가공 완료",L"공방에서 Enter로 부품 수령",L"F1 공방 위치  ·  Alt+J 주민 수첩"};
            if(local.stage==WorkshopStage::Idle && m_PlayerDiscovery<=0)
                return {L"생활권  ·  동력 연구",L"공방에서 Q 조사 · K 학습 · P 연구",L"F1 공방 위치  ·  Alt+J 주민 수첩"};
            if(local.stage==WorkshopStage::Idle && m_Resources[ItemArt::Shaft])
                return {L"생활권  ·  공방 복구",L"공방에서 Enter로 구동축 장착",L"전자부품 1  ·  충전 셀 1 준비"};
            if(local.stage==WorkshopStage::Idle)
                return {L"생활권  ·  공방 복구",L"구동축 제작  ·  고철 1, 기계부품 1",L"Enter 직접 제작  ·  Shift+T 의뢰"};
            if(local.stage==WorkshopStage::ShaftOrdered)
                return {L"공방  ·  조립 의뢰",L"I 담당 주민의 작업 상태 확인",L"U 지식 전수  ·  Shift+Y 부품 전달"};
            if(local.stage==WorkshopStage::ShaftReady)
                return {L"공방  ·  가동 준비",L"전자부품 1  ·  충전 셀 1 필요",L"Enter 가동  ·  F1 공방 위치"};
            if(local.stage==WorkshopStage::DrillReady)
                return {L"공방  ·  제작 완료",L"Shift+T 착암기 수령",L"채굴장에서 Shift+G 암반 채굴"};
            return {L"생활권  ·  공방 가동",L"Alt+J 주민 부탁과 약속 확인",L"I 작업 현황  ·  F1 생산 안내"};
        }
    }
    if(live) {
        const wchar_t* hint=m_LastPumpVisitor>=0 && m_PumpFlowUntil>m_WorldSeconds?L"주민이 식수를 마셨습니다  ·  −1":
            m_WaterServings==8?L"탱크가 가득 찼습니다":
            m_PumpReserve>0?L"급수대에서 Enter  식수 보충":
            m_WaterServings>0?L"비축 소진  ·  탱크 잔량 이용 가능":L"식수 소진  ·  다른 급수전 이용";
        return {L"급수 펌프  ·  복구 완료",supplies,hint};
    }
    if(needShop && !shop) return {L"생활권 탐험",L"연결된 정비공방이 없습니다",L"F1  현지 공방 안내"};
    const auto goal=needShop?m_WorkshopPath.back():m_WaterPoint;
    const float dx=goal[0]-m_PlayerX,dy=goal[1]-m_PlayerY;
    const float distance=std::hypot(dx,dy);
    const bool here=needShop?(m_Interior.model>=0?(m_Interior.facility && m_Interior.index==m_LocalWorkshop):
        distance<3.5f && FindNearbyFacility()==m_LocalWorkshop):NearWaterPoint();
    std::wstring route=here?L"현장":direction(dx,dy);
    if(!here && m_Interior.model>=0) route=L"건물 밖으로";
    std::wstring title,action,detail;
    if(waterFirst) {
        title=L"1/5  식수 확보";
        action=here?(needDrink?L"E  물 마시기":L"Q  탱크 조사"):L"청록색 수도전 찾기";
        detail=m_NpcConversationCount?L"F  물품 줍기  ·  B  배낭":L"주변 주민에게 Shift+E로 길 묻기";
    } else if(needShop) {
        const bool inspect=!m_Facilities[m_LocalWorkshop].inspected;
        title=(inspect || (!studied && !diagnosed))?L"2/5  정비 기록":L"3/5  수리 준비";
        action=inspect?L"Q  공방 입구 조사":(!studied && !diagnosed)?L"K  정비 기록 읽기":L"G  공방에서 목재 채집";
        detail=!here?L"F1  정비공방 주소 및 거리":
            ResourceLoad()>=120 && wood<2?L"V  물품을 보관해 공간 확보":
            L"목재 "+std::to_wstring(wood)+L"/2   ·   Shift+E  주민 대화";
    } else {
        title=fixed?L"5/5  시험 가동":L"4/5  펌프 정비";
        action=!here?L"청록색 수도전으로 돌아가기":fixed?
            (m_WaterServings<8?L"Enter  시험 가동":needDrink?L"E  한 모금 마시기":L"수분이 줄면 E로 마시기"):
            diagnosed?L"Enter  손잡이 교체":L"Enter  고장 진단";
        detail=fixed?supplies:L"목재 "+std::to_wstring(wood)+L"/2   ·   급수대에서 정비";
    }
    return {title,action+L"   "+route,detail};
}
