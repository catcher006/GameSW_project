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

namespace
{
	const char* kDomains[]={"건축","기계","전기","생물","컴퓨터"};
	const char* kLevels[]={"미이해","기초 이해","구조 식별"};
	const int kPrerequisites[]={-1,0,1,0,2};
	std::string Morse(const std::string& text)
	{
		const char* letters[]={".-","-...","-.-.","-..",".","..-.","--.","....","..",".---","-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-","..-","...-",".--","-..-","-.--","--.."};
		const char* numbers[]={"-----",".----","..---","...--","....-",".....","-....","--...","---..","----."};
		std::string result;
		for(char c:text)
		{
			if(c==' ') result+="/ ";
			else if(c>='A' && c<='Z') result+=std::string(letters[c-'A'])+" ";
			else if(c>='0' && c<='9') result+=std::string(numbers[c-'0'])+" ";
		}
		return result;
	}
}

std::string PrototypeWorld::DistrictName(int district)
{
	return std::string(kDistricts[district].stem)+"구";
}

std::string PrototypeWorld::MonitoringCityName(int firstDistrict) {
    const auto& d=kDistricts[firstDistrict];
    return *d.city?std::string(d.province)+" "+d.city:d.province;
}

int PrototypeWorld::MonitoringCityForDistrict(int district) const {
    return MonitoringCityForDistrict(m_Cities,district);
}

int PrototypeWorld::MonitoringCityForDistrict(const std::array<City,10>& cities,int district) {
    for(int i=0;i<int(cities.size());++i) {
        const auto& c=cities[i];
        if(district>=c.firstDistrict && district<c.firstDistrict+c.districtCount) return i;
    }
    return -1;
}

int PrototypeWorld::MonitoringDistrictAt(float x,float y,int city) const {
    return MonitoringDistrictAt(m_Cities,m_Layout,x,y,city);
}

int PrototypeWorld::MonitoringDistrictAt(const std::array<City,10>& cities,WorldContent::LayoutVersion m_Layout,float x,float y,int city) {
    if(city<0) {
        for(int i=0;i<int(cities.size());++i)
            if(WorldContent::CityContains(i,x,y,m_Layout)) {city=i;break;}
    }
    if(city<0 || city>=int(cities.size())) return -1;
    return cities[city].firstDistrict+WorldContent::DistrictLocalAt(city,x,y,m_Layout);
}

std::string PrototypeWorld::FacilityAddress(const Facility& site) const
{
    return FacilityAddress(site,m_RoadClasses);
}

std::string PrototypeWorld::FacilityAddress(const Facility& site,const std::vector<unsigned char>& roads)
{
	const DistrictDef& place=kDistricts[site.district];
	static const char* endings[]={"길","길","로","대로"};
    unsigned variant=1; int nearest=100000;
    const int search=WorldContent::FacilityParcelRadius(site.type)+20;
    int bestX=0,bestY=0;
    auto consider=[&](int dx,int dy) {
        const int x=site.x+dx,y=site.y+dy;
        if(std::abs(x)>kExtent || std::abs(y)>kExtent) return;
        const int distance=dx*dx+dy*dy;
        // Preserve the original row-major choice among equidistant road cells.
        if(distance>nearest || (distance==nearest && (dy>bestY || (dy==bestY && dx>=bestX)))) return;
        const int cls=roads[(y+kExtent)*kSide+x+kExtent];
        if(cls>0) {nearest=distance;bestX=dx;bestY=dy;variant=unsigned(cls);}
    };
    consider(0,0);
    for(int ring=1;ring<=search && ring*ring<=nearest;++ring) {
        for(int dx=-ring;dx<=ring;++dx) {consider(dx,-ring);consider(dx,ring);}
        for(int dy=1-ring;dy<ring;++dy) {consider(-ring,dy);consider(ring,dy);}
    }
	std::string address=std::string(place.province)+" ";
	if(*place.city) address+=std::string(place.city)+" ";
	return address+DistrictName(site.district)+" "+place.stem+endings[variant]+" "+std::to_string(site.number);
}

std::string PrototypeWorld::BuildingAddress(const BuildingParcel& parcel) const {
    return BuildingAddress(parcel,m_RoadClasses);
}

std::string PrototypeWorld::BuildingAddress(const BuildingParcel& parcel,const std::vector<unsigned char>& roads) {
    Facility address={parcel.x+parcel.facingX*parcel.roadDistance,
        parcel.y+parcel.facingY*parcel.roadDistance,parcel.district,parcel.number,parcel.appearance};
    return FacilityAddress(address,roads);
}
int PrototypeWorld::FindNearbyBuilding() const {
    if(m_Interior.model>=0) return -1;
    int nearest=-1;float best=2.5f;
    for(size_t i=0;i<m_Buildings.size();++i) {
        const auto& b=m_Buildings[i];
        const int step=WorldContent::OrdinaryAccessStep(b.model);
        const float distance=hypotf(m_PlayerX-b.x-b.facingX*step,m_PlayerY-b.y-b.facingY*step);
        if(distance<best) {best=distance;nearest=int(i);}
    }
    return nearest;
}
std::string PrototypeWorld::FacilityName(const Facility& site) const
{
    return FacilityName(site,m_WorldSeed);
}

std::string PrototypeWorld::FacilityName(const Facility& site,uint32_t seed)
{
    // A readable exterior sign is independent of the player's technical knowledge.
    const DistrictDef& place=kDistricts[site.district];
    const char* typeName=kSites[site.type].name;
    static const char* brands[]={"한빛","새길","가온","미래","서림","동원","푸른","대성","삼우","나래","한결","정원"};
    const unsigned variant=WorldContent::UrbanHash(seed^unsigned(site.district*701+site.number*37+site.type*109));
    if(site.type>=TypeId(FacilityType::CityAdministrationHall) && site.type<=TypeId(FacilityType::PeacetimeGarrison))
        return std::string(*place.city?place.city:place.province)+" "+typeName;
    std::string result=std::string(place.stem)+" "+brands[variant%12]+" "+typeName;
    if(site.formerMarket) result+=" (옛 장터)";
    if(site.type==TypeId(FacilityType::DetachedResidence) || site.type==TypeId(FacilityType::SharedResidence))
        result+=" "+std::to_string(site.number/2)+"동";
    return result;
}

std::string PrototypeWorld::FacilitySignText(const Facility& site) const
{
    if(site.signCondition==SignCondition::Missing) return "간판 없음";
    if(site.signCondition==SignCondition::Damaged) return "훼손되어 읽을 수 없음";
    return FacilityName(site);
}

std::string PrototypeWorld::FacilityTypeName(const Facility& site) const
{
    if(!site.exteriorObserved && !site.signRead && !site.inspected) return "유형 미확인";
    const bool readable=site.signCondition==SignCondition::Readable;
    if(!readable && !site.exteriorClues && !site.studied) return "용도 미상";
    const std::string basic=WorldContent::kSiteBalance[site.type].basicType;
    if(!site.inspected) return basic+(readable?" (간판 추정)":" (주변 단서 추정)");
    const int level=m_Knowledge[kSites[site.type].domain];
    if(level<=0) return basic+" (관찰 추정)";
    if(level==1) return basic;
    return kSites[site.type].name;
}

int PrototypeWorld::UrbanZoneAt(int x,int y,int city) const
{
    const auto& c=m_Cities[city];
    return WorldContent::UrbanZone(x,y,c.x,c.y,c.radius,m_WorldSeed,
        fabsf(float(y)-RiverCenterAt(x))-RiverHalfWidthAt(x));
}

int PrototypeWorld::FacilityAt(int x,int y) const
{
	if(std::abs(x)>kExtent || std::abs(y)>kExtent) return -1;
	return m_FacilityCenters[(y+kExtent)*kSide+x+kExtent];
}

int PrototypeWorld::FindNearbyFacility() const
{
	if(m_Interior.model>=0) return m_Interior.facility?m_Interior.index:-1;
	int nearest=-1; float best=3.5f;
	const int px=int(std::floor(m_PlayerX)),py=int(std::floor(m_PlayerY));
	for(int y=py-22;y<=py+22;++y) for(int x=px-22;x<=px+22;++x)
	{
		const int i=FacilityAt(x,y);
		if(i<0) continue;
		const Facility& site=m_Facilities[i];
		const float distance=hypotf(m_PlayerX-site.x-WorldContent::FacilityAccessOffset(site.type).x,m_PlayerY-site.y-WorldContent::FacilityAccessOffset(site.type).y);
		if(distance<best) { best=distance; nearest=i; }
	}
	return nearest;
}

int PrototypeWorld::InteractionSiteType() const
{
    if(m_Interior.model>=0 && !m_Interior.facility) return m_Buildings[m_Interior.index].appearance;
    const int i=FindNearbyFacility();
    return i>=0?m_Facilities[i].type:-1;
}

std::string PrototypeWorld::DirectionTo(float x,float y,float nearby) const
{
	const float sx=(x-m_PlayerX)-(y-m_PlayerY),sy=(x-m_PlayerX)+(y-m_PlayerY);
	if(fabsf(sx)<nearby && fabsf(sy)<nearby) return "바로 근처";
	if(fabsf(sx)<fabsf(sy)*0.42f) return sy>0?"화면 위쪽":"화면 아래쪽";
	if(fabsf(sy)<fabsf(sx)*0.42f) return sx>0?"화면 오른쪽":"화면 왼쪽";
	return sy>0?(sx>0?"화면 오른쪽 위":"화면 왼쪽 위"):(sx>0?"화면 오른쪽 아래":"화면 왼쪽 아래");
}

std::string PrototypeWorld::InspectionText(const Facility& site) const
{
    const int level=m_Knowledge[kSites[site.type].domain];
    const auto rule=ResourceFor(site.type);
    const bool renewed=rule.renewal>0 && site.stock.resourceReadyAt>0 && m_WorldSeconds>=site.stock.resourceReadyAt;
    const int remaining=renewed?rule.stock:(std::max)(0,rule.stock-site.stock.resourceTaken);
    // Keep the first inspection page focused on identity, confidence and actions.
    std::string resource=ResourceStatus(site.stock,rule);
    const size_t action=resource.find(" · ");
    if(action!=std::string::npos) resource.resize(action);
    if(rule.item>=0 && remaining==0) resource+=rule.renewal>0?" · 재생 대기":" · 고갈";
    else if(rule.tool) resource+=" · 도구 필요";
    std::string actions="G 채집 · J 기록 · H 가까운 주소";
    const int city=MonitoringCityForDistrict(site.district);
    const int workshop=m_CityWorkshops[city].site;
    if(workshop>=0 && workshop<int(m_Facilities.size()) && &site==&m_Facilities[workshop])
        actions=(m_CityWorkshops[city].stage<WorkshopStage::Powered?"빈 구동축 결합부 · ":"")+PoweredWorkshopNote(city);
    if(site.type==TypeId(FacilityType::MineralExtractionSorting))
        actions=site.bedrockMined?"암반 광맥 소진 · G 표층 채집":"단단한 암반 발견 · Shift+G 착암기 · G 표층 채집";
    if(site.type==TypeId(FacilityType::CropProduction))
        actions="G 기존 작물 회수 · 입구에서 Enter 개인 재배 · "+CropPlotStatus(site.playerCropPlot);
    if(site.type==TypeId(FacilityType::IntegratedPowerFacility))
        actions=PowerStationNote(site);
    return "[건물] "+FacilitySignText(site)+"\n[유형] "+FacilityTypeName(site)+
        "\n[위치] "+FacilityAddress(site)+resource+
        "\n[지식] "+kDomains[kSites[site.type].domain]+" · "+kLevels[level]+
        "\n[자료] "+((site.formerMarket || site.annexRecord)?std::string(site.ResearchMaterial())+" · ":"")+(site.studied?"학습 완료":"미학습 · K 학습")+
        "\n[행동] "+actions;
}

void PrototypeWorld::InspectFacility()
{
    if(NearWaterPoint() && (!m_WaterInspected || FindNearbyFacility()<0)) {
        m_WaterInspected=true;
        m_Sounds.emit(GameSound::Cue::Inspect);
        SetDialogue("[식수 탱크] 폐허에 남은 식수 탱크입니다. 원수와 따로 보관합니다. 남은 식수 "+
                    std::to_string(m_WaterServings)+"회분 · F 마시기\n"+PumpNote());
        return;
    }
	if(m_Interior.model>=0 && !m_Interior.facility) {
        auto& parcel=m_Buildings[m_Interior.index];
        parcel.inspected=true;
        m_MapDirty=true;
        const auto& info=kSites[parcel.appearance];
        const auto resource=ResourceStatus(parcel.stock,ResourceFor(parcel.appearance));
        const int owner=HomeResident(CurrentWorkSite());
        LearnAddress(owner);
        const int workshopCity=WorkshopCityAt(CurrentWorkSite());
        const bool mine=IsPlayersHome(CurrentWorkSite());
        const std::string actions=mine?"내 집 · 침대 곁에서 Shift+R 휴식 · V 보관 · H 위치":workshopCity>=0?PoweredWorkshopNote(workshopCity):owner>=0?std::string(ResidentGivenName(owner))+"의 집 · 주민과 대화해 물건 인계":parcel.appearance==TypeId(FacilityType::FabricationRepairWorkshop)?
            "L 상자 제작 · Shift+L 내 작업장 지정 · Shift+J 작물 보관 · V 자재":"G 채집 · H 주소";
        OpenInspectionText("[건물] "+std::string(info.name)+"\n[유형] "+info.name+"\n[위치] "+BuildingAddress(parcel)+
            (mine || owner>=0?"\n[소유] 개인 주택":resource.substr(0,resource.find(" · ")))+(RoomSupplies().empty()?"":"\n"+SupplyStatus())+"\n[지식] "+kDomains[info.domain]+" · "+kLevels[m_Knowledge[info.domain]]+
            "\n[자료] "+(parcel.studied?"학습 완료":"미학습 · K 학습")+"\n[행동] "+actions+
            (TraceType(parcel.appearance)<0?"":"\n[현장 단서] "+TraceNote(HomeAddress(m_Interior),parcel.appearance)));
        return;
    }
    const int index=FindNearbyFacility();
	if(index<0)
	{
        const int building=FindNearbyBuilding();
        if(building>=0) {
            const auto& parcel=m_Buildings[building];
            const std::string typeName=kSites[parcel.appearance].name;
            OpenInspectionText("[건물] "+typeName+"\n[유형] "+typeName+"\n[위치] "+BuildingAddress(parcel)+
                "\n[자원] 미조사\n[지식] 외형만 확인\n[자료] 쪽길 연결 · 입구 접근 가능\n[행동] 실내 Q 조사 · H 주소");
            return;
        }
        SetDialogue("[시설 조사] 입구가 가깝지 않습니다. 조금 더 다가가세요.");
		return;
	}
	Facility& site=m_Facilities[index];
	site.exteriorObserved=true;
	site.signRead=site.signCondition==SignCondition::Readable;
	site.inspected=true;
    m_MapDirty=true;
	++site.inspections;
    const auto clue=TraceNote(index,site.type);
    const std::string text=InspectionText(site)+(RoomSupplies().empty()?"":"\n"+SupplyStatus())+
        (clue.empty()?"":"\n[현장 단서] "+clue);
    OpenInspectionText(text);
}

void PrototypeWorld::OpenInspectionText(const std::string& text)
{
    m_Sounds.emit(GameSound::Cue::Inspect);
    SetDialogue(text);
    const int length=MultiByteToWideChar(CP_UTF8,0,text.c_str(),int(text.size()),nullptr,0);
    m_DialogueText.resize(length);
    if(length>0) MultiByteToWideChar(CP_UTF8,0,text.c_str(),int(text.size()),&m_DialogueText[0],length);
    m_DialoguePages={m_DialogueText};
    m_DialoguePage=0;
    m_DialogueRemaining=6.f;
    m_InspectionPanel=true;
}

void PrototypeWorld::StudyFacility()
{
	const int index=FindNearbyFacility();
	auto* parcel=m_Interior.model>=0 && !m_Interior.facility?&m_Buildings[m_Interior.index]:nullptr;
    const bool local=WorkshopCityAt(CurrentWorkSite())>=0;
    if(parcel?(!local && !parcel->inspected):(index<0 || (!local && !m_Facilities[index].inspected)))
	{
		SetDialogue("[자료 학습] 먼저 시설 입구에서 Q로 조사하여 자료를 찾아야 한다.");
		return;
	}
	const int type=parcel?parcel->appearance:m_Facilities[index].type;
    bool& studied=parcel?parcel->studied:m_Facilities[index].studied;
	const SiteInfo& info=kSites[type];
    const char* material=parcel?info.material:m_Facilities[index].ResearchMaterial();
	const std::string serviceLog=local?
        "\n[공방 정비서] 동력은 축의 결합부를 통해 전달된다. 구동축 조립도와 착암기 가공 도면이 붙어 있다. J 단서 기록.":"";
    const std::string pumpLog=index>=0 && index==m_LocalWorkshop?"\n[급수대 정비 기록] 밀폐 식수 비축조와 탱크 사이의 수동 펌프. 나무 손잡이가 갈라지면 목재 2개로 교체한다. 급수대에서 Enter로 상태를 대조한다.":"";
    if(studied) { SetDialogue("[자료 학습] 이미 학습한 자료입니다."+serviceLog+pumpLog); return; }
	const int prerequisite=kPrerequisites[info.domain];
	if(prerequisite>=0 && m_Knowledge[prerequisite]==0)
	{
		SetDialogue("[자료 학습] "+std::string(material)+"\n선행 지식 필요: "+kDomains[prerequisite]+" 기초");
		return;
	}
	studied=true;
    const int source=parcel?HomeAddress(m_Interior):index;
    const int kind=TraceType(type);
    if(kind>=0 && m_Transcripts[kind]<0 && SiteInspected(source)) m_Transcripts[kind]=source;
    if(!parcel) m_Facilities[index].exteriorObserved=true;
	m_Knowledge[info.domain]=(std::min)(2,m_Knowledge[info.domain]+1);
	const bool morse=type==TypeId(FacilityType::TelecomExchangeControlStation) ||
        type==TypeId(FacilityType::PublicBroadcastWarningStation);
    const bool english=type==TypeId(FacilityType::EducationArchive) ||
        type==TypeId(FacilityType::NationalArchive);
	if(morse) m_KnowsMorse=true;
	if(english) m_KnowsEnglish=true;
	SetDialogue("[자료 학습] "+std::string(material)+"\n"+kDomains[info.domain]+" 지식: "+kLevels[m_Knowledge[info.domain]]+
		(morse?" · 모스 해독 가능":"")+(english?" · 기초 영어 해석 가능":"")+
        (type==TypeId(FacilityType::FabricationRepairWorkshop)?"\n작물 보관 상자 도면 · 목재 4개로 L 제작":"")+serviceLog+pumpLog+
		"\nQ 시설 정보 확인");
}

std::string PrototypeWorld::WorkshopResearchNote(int city) const
{
    if(city<0 || m_CityWorkshops[city].site<0) return {};
    const auto& shop=m_CityWorkshops[city];
    const bool facility=shop.site<int(m_Facilities.size());
    const bool inspected=facility?m_Facilities[shop.site].inspected:m_Buildings[shop.site-m_Facilities.size()].inspected;
    const bool studied=facility?m_Facilities[shop.site].studied:m_Buildings[shop.site-m_Facilities.size()].studied;
    if(!inspected && !studied && !shop.heard) return {};
    std::string note="\n[공방 동력 단서] "+WorkSiteAddress(shop.site);
    if(inspected) note+="\n현장 · 구동축 결합부가 비어 있다.";
    if(studied) note+="\n정비서 · 축의 결합부가 동력을 전달한다.";
    if(shop.heard) note+="\n주민 전언 · 축이 빠지면 작업대가 멈춘다고 한다.";
    if(m_PlayerDiscovery>0) note+=m_PublicKnowledge>0?"\n연구 완료 · 개인 전수 기록 있음":"\n연구 완료 · U로 주민에게 전수";
    else if(studied && (inspected || shop.heard))
        note+="\n단서 일치 · 공방에서 P로 동력 연구";
    else note+=studied?"\n현장(Q)이나 공방 주민(E)에게서 확인하세요.":"\n공방 입구의 정비서(K)와 대조하세요.";
    return note;
}

std::string PrototypeWorld::RequestSourceHint(int item)
{
    if(m_Resources[item]>0) return "[배낭] "+std::string(SocialItemName(item))+" "+std::to_string(m_Resources[item])+
        (CanUseBackpack()?"개 보유":"개 · 내려둔 배낭부터 회수하세요");
    const auto describe=[&](int site) {
        const auto gate=GetWorkSite(site).access;
        return WorkSiteAddress(site)+" · "+DirectionTo(float(gate[0]),float(gate[1]))+" "+
            std::to_string(int(std::round(WorldContent::TilesToMetres(std::hypot(m_PlayerX-gate[0],m_PlayerY-gate[1])))))+"m";
    };
    float nearest=(std::numeric_limits<float>::max)();
    int best=-1;
    auto consider=[&](int site) {
        const auto gate=GetWorkSite(site).access;
        const auto distance=std::hypot(m_PlayerX-gate[0],m_PlayerY-gate[1]);
        if(distance<nearest) {nearest=distance;best=site;}
    };
    for(const auto& locker:m_PlayerLockers)
        if(locker.first>=0 && locker.first<int(m_Facilities.size()+m_Buildings.size()) && locker.second[item]>0)
            consider(locker.first);
    if(best>=0) return "[내 보관함] "+describe(best)+" · V 회수";
    if(item==ItemArt::Water && m_WaterInspected && m_WaterServings>0)
        return "[급수] 청록색 수도전 "+DirectionTo(float(m_WaterPoint[0]),float(m_WaterPoint[1]))+
            " · 빈 병을 가지고 탱크 옆에서 Ctrl+B";
    // The journal filters the player's own observations and reports. It must not
    // inspect a building, reveal unknown addresses or renew shared stock on read.
    for(int address=0;address<int(m_Facilities.size()+m_Buildings.size());++address) {
        if(address<int(m_Facilities.size())) {
            const auto& f=m_Facilities[address];
            if(!(f.inspected || f.reported || f.exteriorObserved || f.signRead)) continue;
        } else {
            const auto& b=m_Buildings[address-m_Facilities.size()];
            if(!(b.inspected || b.studied) || IsPlayersHome(address) || HomeResident(address)>=0) continue;
        }
        const auto site=GetWorkSite(address);
        const auto rule=ResourceFor(site.type);
        if(rule.item!=item || rule.amount<=0) continue;
        auto stock=site.stock;
        if(AvailableHarvest(stock,rule)>0) consider(address);
    }
    if(best>=0) {
        const auto site=GetWorkSite(best);
        const auto rule=ResourceFor(site.type);
        return "[채집 후보] "+describe(best)+(site.inspected?" · G 채집":" · Q 조사 후 G 채집")+
            (rule.tool && (!m_HasGatheringTool || !m_ToolUses)?" · 채굴 도구 필요":"");
    }
    const char* lead=item==ItemArt::Water?"급수전이나 통합수자원시설":item==ItemArt::Crop?"작물재배시설":
        item==ItemArt::MachinePart?"금속제련·합금공장":item==ItemArt::Scrap?"자원재생공장":"목재 가공 시설";
    return "[탐색] "+std::string(lead)+" · 알려진 재고 없음 · Q로 현장 확인";
}
int PrototypeWorld::TraceType(int type)
{
    using T=WorldContent::FacilityType;
    switch(T(type)) {
    case T::PublicShelter: case T::HealthCenter:return 0;
    case T::IntegratedWaterFacility: case T::PublicWash:return 1;
    case T::IntegratedPowerFacility: case T::FabricationRepairWorkshop:return 2;
    case T::TelecomExchangeControlStation: case T::PublicBroadcastWarningStation:return 3;
    case T::NationalArchive: case T::EducationArchive:return 4;
    default:return -1;
    }
}

std::string PrototypeWorld::TraceNote(int site,int type) const
{
    const int kind=TraceType(type);
    if(kind<0 || !SiteInspected(site)) return {};
    static const char* notes[]={
        "대피 명부 끝에는 퇴소 날짜가 없다.",
        "수도 밸브에 수동 전환 자국이 있다.",
        "전력계가 멎은 뒤에도 점검 서명이 남았다.",
        "마지막 송신 묶음에 수신 확인이 없다.",
        "같은 상자의 반출일과 입고일이 맞지 않는다."
    };
    return notes[kind];
}

void PrototypeWorld::ShowInvestigation(int action)
{
    if(IsIncapacitated() || m_Sleeping) return;
    // Different buildings can hold copies. Never count two copies as independent evidence.
    const int base=int(m_Facilities.size());
    std::array<int,5> visible{{-1,-1,-1,-1,-1}};
    std::set<int> districts;
    const auto district=[&](int i){return i<base?m_Facilities[i].district:m_Buildings[i-base].district;};
    const auto type=[&](int i){return i<base?m_Facilities[i].type:m_Buildings[i-base].appearance;};
    for(int id:m_Transcripts) if(id>=0) districts.insert(district(id));
    for(int i=0;i<base+int(m_Buildings.size());++i) {
        if(!SiteInspected(i)) continue;
        const int k=TraceType(type(i));
        if(k<0) continue;
        if(visible[k]<0) visible[k]=i;
        if(!(i<base?m_Facilities[i].studied:m_Buildings[i-base].studied)) continue;
        if(m_Transcripts[k]<0 || (districts.size()==1 && !districts.count(district(i)))) {
            m_Transcripts[k]=i;districts.insert(district(i));
        }
    }
    int copies=0;
    for(int id:m_Transcripts) copies+=id>=0;
    districts.clear();
    for(int id:m_Transcripts) if(id>=0) districts.insert(district(id));
    const bool compare=copies>=2 && districts.size()>=2;
    if(compare && action==1) m_Hypothesis=1-m_Hypothesis;
    std::string text="[조사 수첩] 대조 가능한 자료 "+std::to_string(copies)+"/5 · "+std::to_string(districts.size())+"개 구역";
    if(!compare) {
        if(copies>=2) text+="\n한 구역의 자료만 있습니다. 다른 구역에서 자료를 학습하세요.";
        else if(copies==1) text+="\n다른 구역에서 다른 종류의 자료를 학습하세요. 사본은 한 번만 셉니다.";
        else text+="\n시설에서 Q로 조사한 뒤 Tab → 제작 → 자료 학습을 선택하세요.";
        for(int k=0;k<5;++k) if(visible[k]>=0 && m_Transcripts[k]<0) {
            text+="\n학습할 곳 · "+WorkSiteAddress(visible[k]);
            break;
        }
    } else {
        const int city=m_Interior.model>=0?WorkshopCityAt(HomeAddress(m_Interior)):-1;
        const bool lab=city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered;
        const bool ready=m_Transcripts[2]>=0 && m_Transcripts[m_Hypothesis?1:3]>=0 && copies>=3;
        text+=m_Hypothesis?"\n가설 B · 전력계가 멎으면 급수도 즉시 끊긴다.":"\n가설 A · 수신 확인 중단은 정전으로만 설명된다.";
        if(action==2 && ready && lab) m_CheckedPredictions|=1u<<m_Hypothesis;
        if(m_CheckedPredictions&(1u<<m_Hypothesis)) {
            text+=m_Hypothesis?
                "\n수동 밸브로 물을 흘릴 수 있다. 급수 중단 시각은 불명이다.":
                "\n전원 기록과 수신 확인은 별개다. 응답 누락만으로 정전을 입증할 수 없다.";
        } else if(!ready) {
            if(m_Transcripts[2]<0) text+="\n전력 시설이나 정비공방에서 점검표를 확보하자.";
            else if(m_Transcripts[m_Hypothesis?1:3]<0)
                text+=m_Hypothesis?"\n급수 시설이나 공동 세면장의 밸브 흔적을 살피자.":
                    "\n통신 시설이나 방송국에서 송신 기록을 찾자.";
            else text+="\n두 기록을 뒷받침할 다른 종류의 자료가 한 가지 더 필요하다.";
        }
        else text+=lab?"\n여기서 기록을 대조할 수 있다.":"\n가동 중인 공방 안에서 기록을 대조하자.";
        if(m_CheckedPredictions==3) {
            if(m_Transcripts[0]<0) text+="\n대피 명부를 찾아 두 사건의 시점을 대조해 보자.";
            else if(m_Transcripts[4]<0) text+="\n기록관의 이관 기록으로 명부의 날짜를 확인해 보자.";
            else text+="\n퇴소일은 비었고 이관 날짜는 엇갈린다. 사건의 순서는 미정이다.";
        }
        if(m_Hypothesis && m_PumpState==PumpState::Operational)
            text+="\n현재 관찰 · 복구한 수동 펌프는 전력 없이도 작동한다.";
        if(!m_Hypothesis && m_MorseCount>0 && m_KnowsMorse)
            text+="\n현재 관찰 · 모스 신호만으로 송신 시점과 위치는 확인할 수 없다.";
        if(m_CheckedPredictions==3) text+="\n현재의 재현만으로 과거의 붕괴 원인을 확정할 수 없다.";
    }
    static const char* leads[]={"대피소·보건소","급수 시설·공동 세면장","전력 시설·정비공방","통신 시설·방송국","기록관·교육 시설"};
    for(int k=0;k<5;++k) {
        const int id=m_Transcripts[k]>=0?m_Transcripts[k]:visible[k];
        if(id<0) {text+="\n미조사 · "+std::string(leads[k]);continue;}
        text+=std::string("\n")+(m_Transcripts[k]>=0?"필사 · ":"관찰 · ")+WorkSiteAddress(id)+"\n"+TraceNote(id,type(id));
    }
    SetDialogue(text);
    m_Investigating=true;m_Comparing=compare;m_DialogueRemaining=90.f;
}

void PrototypeWorld::ShowFieldJournal()
{
    const int nearby=PlayerCity(),city=nearby<0?m_StartCity:nearby;
    const auto& workshop=m_CityWorkshops[city];
    std::string text=m_WorldSeconds<1800.f?"[첫 생활 · 30분 길잡이]":"[생활 수첩]";
    const auto check=[&](bool done,const char* label) {text+=done?"  ✓ ":"  □ ";text+=label;};
    text+="\n";
    check(m_FirstSteps&1,"물");check(m_FirstSteps&2,"식량");check(m_FirstSteps&4,"잠자리");check(m_FirstSteps&8,"이웃");
    text+="\n";
    if(m_Thirst<25.f || !(m_FirstSteps&1)) text+="Ctrl+M 지도에서 급수대를 찾고 가까이서 E로 마시세요.";
    else if(m_Satiety<25.f || !(m_FirstSteps&2)) text+="주방과 식료품점에서 식량을 찾아 F로 챙기세요.";
    else if(m_Fatigue>65.f || !(m_FirstSteps&4)) text+="내 집 침대 옆에서 Shift+R로 쉬세요.";
    else if(!(m_FirstSteps&8)) text+="이웃에게 말을 걸고 어떤 물건이 필요한지 들어 보세요.";
    else if(city==m_StartCity && m_PumpState!=PumpState::Operational) text+=PumpNote();
    else if(workshop.stage<WorkshopStage::Powered) text+="F1 공방 안내에서 동력을 복구하는 방법을 확인하세요.";
    else text+="공방에서 재료를 가공하거나 이웃에게 기술을 전해 보세요.";
    text+="\nCtrl+J 지역 상황 · Alt+J 주민 수첩 · Alt+M 지역 연표";
    text+="\n[현장 단서] Tab → 조사 수첩에서 기록과 물증을 대조하세요.";
    bool heading=false;
    const char* names[]={"첫 급수 복구","공방 동력 복구","첫 기술 전수","삶을 이어받음"};
    for(const auto& e:m_Landmarks) {
        if(e.city!=city && e.kind!=Milestone::Succession) continue;
        if(!heading) {text+="\n[세대를 이은 기록]";heading=true;}
        text+="\n"+std::to_string(1+int(DayLighting::WorldDay(e.at)))+"일차 · "+
            (e.person<0?"첫 생존자":ResidentGivenName(e.person))+" · "+names[int(e.kind)];
    }
    SetDialogue(text);
    m_DialogueRemaining=45.f;
}

void PrototypeWorld::ShowCityHistory()
{
    const int city=PlayerCity();
    const auto summary=m_Monitor.RecentChanges(city<0?m_StartCity:city,Monitor::HistoryLimit);
    SetDialogue(summary.empty()?"[지역 연표] 아직 기록된 사건이 없습니다.":
        "[지역 연표] 최근 사건부터 · Space 다음 장"+summary);
}

void PrototypeWorld::ShowSettlement()
{
    int city=PlayerCity();
    if(city<0 || city>=int(m_Cities.size())) city=m_StartCity;
    int alive=0,dead=0,wounded=0,hungry=0,thirsty=0,workers=0,urgent=-1,score=0,trades=0;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& n=m_Residents[i];
        if(n.village!=city) continue;
        if(!n.IsAutonomous()) {dead+=n.health<=0.f && !n.wasPlayer;continue;}
        ++alive;
        wounded+=n.woundAge>0.f;
        hungry+=n.hungryTime>0.f;
        thirsty+=n.dryTime>0.f;
        workers+=n.jobSite>=0;
        const int item=CurrentRequest(i);
        const int need=n.woundAge>0.f?11:item>=0?ResidentNeed(i,item):0;
        if(need>score) {score=need;urgent=i;}
    }
    for(const auto& pair:m_PeerMemories) {
        const int a=pair.first.first,b=pair.first.second;
        if(a<0 || b<=a || m_Residents[a].village!=city || m_Residents[b].village!=city) continue;
        const float when=pair.second.social.lastTrade;
        if(when>=0.f && m_WorldSeconds-when<DayLighting::SecondsPerDay) ++trades;
    }
    const auto& shop=m_CityWorkshops[city];
    const bool staffed=shop.worker>=0 && m_Residents[shop.worker].IsAutonomous();
    std::string text="[지역 상황 · "+std::to_string(1+int(DayLighting::WorldDay(m_WorldSeconds)))+
        "일차] 주민 "+std::to_string(alive)+"명 · 사망 "+std::to_string(dead)+"명 · 작업 배정 "+std::to_string(workers)+"명";
    text+="\n부상 "+std::to_string(wounded)+" · 탈수 "+std::to_string(thirsty)+" · 결식 "+std::to_string(hungry)+
        " · 최근 하루 교환 "+std::to_string(trades)+"쌍";
    text+="\n공방  "+std::string(!staffed?"담당자 부재":shop.stage>=WorkshopStage::Powered?"동력 가동":
        shop.stage==WorkshopStage::ShaftReady?"구동축 준비됨":shop.stage==WorkshopStage::ShaftOrdered?"구동축 준비 중":"동력 필요");
    if(shop.site>=0) text+=" · "+WorkSiteAddress(shop.site);
    if(urgent>=0) {
        const auto& p=m_Residents[urgent];
        text+="\n"+std::string(ResidentGivenName(urgent))+" · "+
            (p.woundAge>0.f?"응급 처치":SocialItemName(CurrentRequest(urgent)))+" 필요 · "+
            DirectionTo(p.worldX,p.worldY)+" "+std::to_string(int(WorldContent::TilesToMetres(
                std::hypot(p.worldX-m_PlayerX,p.worldY-m_PlayerY))))+"m";
    } else text+="\n현재 접수된 긴급 요청 없음 · Alt+J 내 약속과 채무";
    int venue=-1,visitors=0;
    float nearest=1e9f;
    for(const auto& n:m_Residents) {
        if(n.village!=city || n.market<0 || !n.IsAutonomous()) continue;
        const auto door=WorkAccess(n.market);
        const float d=std::hypot(m_PlayerX-door[0],m_PlayerY-door[1]);
        if(d<nearest) {nearest=d;venue=n.market;}
    }
    if(venue>=0) {
        const auto door=WorkAccess(venue);
        for(const auto& n:m_Residents)
            if(n.IsAutonomous() && n.interior.model<0 &&
               std::hypot(n.worldX-door[0],n.worldY-door[1])<WorldContent::MetresToTiles(3.f)) ++visitors;
        text+="\n[장터 후보] "+(WaterOutletAt(venue)?std::string("동네 급수소 앞"):WorkSiteAddress(venue))+
            " · "+DirectionTo(float(door[0]),float(door[1]))+" "+std::to_string(int(WorldContent::TilesToMetres(nearest)))+"m"+
            " · 주변 "+std::to_string(visitors)+"명\n여유가 생긴 주민은 안전할 때 11~14시에 모입니다.";
    }
    const auto events=m_Monitor.RecentChanges(city);
    if(!events.empty()) text+="\n[최근 소식 · Alt+M 지역 연표]"+events;
    SetDialogue(text);
}

void PrototypeWorld::ShowRequestJournal()
{
    struct Request { int resident,item,urgency; float deadline; };
    std::vector<Request> entries;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& npc=m_Residents[i];
        if(!npc.IsAutonomous()) continue;
        const auto& social=npc.social;
        if(social.promisedUntil>=0.f)
            entries.push_back({i,social.requestedItem,100,social.promisedUntil});
        else if(social.cropDebt>0)
            entries.push_back({i,ItemArt::Crop,50,-1.f});
        else if(social.lastTalk>=0.f || social.lastGift>=0.f || social.lastTrade>=0.f) {
            const int item=CurrentRequest(i);
            if(item>=0) entries.push_back({i,item,ResidentNeed(i,item),-1.f});
        }
    }
    if(entries.empty()) {
        SetDialogue("[주민 수첩] 지금은 알고 지내는 주민 중 도움을 기다리는 사람이 없습니다.\nE 대화 · I 주민 상태 · J 장소 기록");
        return;
    }
    std::stable_sort(entries.begin(),entries.end(),[](const Request& a,const Request& b) {
        return a.urgency>b.urgency || (a.urgency==b.urgency && a.deadline<b.deadline);
    });
    const size_t cursor=m_RequestCursor++%entries.size();
    const auto& request=entries[cursor];
    const auto& npc=m_Residents[request.resident];
    const bool promised=request.deadline>=0.f;
    const bool debt=!promised && npc.social.cropDebt>0;
    std::string text="[주민 수첩 "+std::to_string(cursor+1)+"/"+std::to_string(entries.size())+"] "+
        ResidentGivenName(request.resident)+" · "+SocialItemName(request.item)+" "+
        std::to_string(debt?npc.social.cropDebt:1)+"개";
    if(promised) text+=" · 약속 "+std::to_string((std::max)(0,int(std::ceil((request.deadline-m_WorldSeconds)/
        DayLighting::SecondsPerHour))))+"시간 이내";
    else text+=debt?" · 돌려줄 작물":" · 도움 가능";
    if(debt && npc.cropDue>=0.f) text+=npc.debtOverdue?" · 기한 지남":" · "+
        std::to_string(int(ceilf(fmaxf(0.f,npc.cropDue-m_WorldSeconds)/DayLighting::SecondsPerHour)))+"시간 이내";
    text+="\n"+ResidentTaskNote(request.resident)+" · "+DirectionTo(npc.worldX,npc.worldY)+" "+
        std::to_string(int(std::round(WorldContent::TilesToMetres(std::hypot(npc.worldX-m_PlayerX,npc.worldY-m_PlayerY)))))+"m";
    if(npc.interior.model>=0)
        text+=" · "+WorkSiteAddress(npc.interior.facility?npc.interior.index:int(m_Facilities.size())+npc.interior.index);
    text+="\n"+RequestSourceHint(request.item);
    text+=debt?"\n근처에서 Ctrl+Y 반환":promised?"\n근처에서 Shift+I 전달":"\n근처에서 Shift+I 약속";
    if(!debt && !BarterRefusal(request.resident,request.item)) text+=" · Shift+Enter 교환 가능";
    text+=" · Alt+J 다음";
    SetDialogue(text);
}

void PrototypeWorld::ShowJournal()
{
	std::vector<int> visited;
	for(size_t i=0;i<m_Facilities.size();++i)
		if(m_Facilities[i].exteriorObserved || m_Facilities[i].signRead || m_Facilities[i].inspected || m_Facilities[i].reported) visited.push_back(static_cast<int>(i));
	for(size_t i=0;i<m_Buildings.size();++i)
        if(m_Buildings[i].inspected || m_Buildings[i].studied) visited.push_back(int(m_Facilities.size()+i));
    for(const auto& shop:m_CityWorkshops)
        if(shop.heard && shop.site>=int(m_Facilities.size()) && !m_Buildings[shop.site-m_Facilities.size()].inspected &&
           !m_Buildings[shop.site-m_Facilities.size()].studied) visited.push_back(shop.site);
    if(visited.empty()) { SetDialogue("[조사 기록] 아직 조사나 제보 기록이 없다. Q 시설 조사 / E 대화 / R 라디오 / Alt+J 주민 수첩"); return; }
	const int index=visited[m_JournalIndex++%visited.size()];
    if(index>=int(m_Facilities.size())) {
        const auto& parcel=m_Buildings[index-m_Facilities.size()];
        SetDialogue("[조사 기록] "+std::string(kSites[parcel.appearance].name)+"\n"+BuildingAddress(parcel)+
            (parcel.studied?" · 자료 학습 완료":" · 자료 미학습")+"\nJ 다음 장소 · Alt+J 주민 수첩"+WorkshopResearchNote(PlayerCity()));
        return;
    }
    const Facility& site=m_Facilities[index];
	SetDialogue("[기록 "+std::to_string((m_JournalIndex-1)%visited.size()+1)+"/"+std::to_string(visited.size())+"] "+FacilitySignText(site)+
        "\n"+FacilityTypeName(site)+"\n"+FacilityAddress(site)+" · "+DirectionTo(float(site.x),float(site.y))+
        (site.inspected && site.type==TypeId(FacilityType::MineralExtractionSorting)?
            (site.bedrockMined?"\n암반 광맥 · 채굴 완료":"\n암반 광맥 · 착암기로 채굴 가능"):"")+
        "\nJ 다음 장소 · Q 현장 조사 · Alt+J 주민 수첩"+WorkshopResearchNote(PlayerCity()));
}

void PrototypeWorld::PreviousInvestigationPage()
{
    if(!m_Investigating || m_DialoguePages.empty() || !m_DialoguePage) return;
    m_DialogueText=m_DialoguePages[--m_DialoguePage];
    if(!m_DialogueText.empty() && m_DialogueText.back()==L'\n') m_DialogueText.pop_back();
    m_DialogueRemaining=90.f;
}

void PrototypeWorld::ScrollBag(int delta)
{
    if(!m_BagOpen || m_StorageOpen || m_BagItems.empty()) return;
    const int page=(std::max)(0,(std::min)(int(m_BagItems.size()-1)/4,m_BagPage+delta));
    if(page==m_BagPage) return;
    m_BagPage=page;
    ShowResources();
}

void PrototypeWorld::NextDialoguePage()
{
    if(m_CraftingOpen) {CycleCrafting();return;}
    if(m_BagOpen) {
        m_BagPage=(m_BagPage+1)%(std::max)(1,(int(m_BagItems.size())+3)/4);
        ShowResources();return;
    }
	if(m_InspectionPanel) return;
	if(m_DialoguePages.empty() || m_DialogueRemaining<=0.f) return;
    if(m_DialoguePage<m_DialoguePages.size() && LastDialoguePage()) {
        DismissDialogue();
        return;
    }
	m_DialoguePage=m_DialoguePage>=m_DialoguePages.size()?0:(m_DialoguePage+1)%m_DialoguePages.size();
	m_DialogueText=m_DialoguePages[m_DialoguePage];
    if(!m_DialogueText.empty() && m_DialogueText.back()==L'\n') m_DialogueText.pop_back();
	m_DialogueRemaining=m_Investigating?90.f:(std::min)(10.f,(std::max)(HasDialoguePages()?5.f:3.f,static_cast<float>(m_DialogueText.size())*.055f));
}
std::string PrototypeWorld::InteriorLocationText() const
{
    const std::string prefix="[실내 · "+std::to_string(m_PlayerFloor+1)+"층] ";
    if(m_Interior.facility) {
        const auto& site=m_Facilities[m_Interior.index];
        return prefix+FacilitySignText(site)+"\n"+FacilityAddress(site);
    }
    const auto& parcel=m_Buildings[m_Interior.index];
    return prefix+kSites[parcel.appearance].name+"\n"+BuildingAddress(parcel);
}

void PrototypeWorld::RefreshLocation()
{
    if(m_Interior.model>=0) {
        m_LocationText=InteriorLocationText();
        return;
    }
    const int nearby=FindNearbyFacility();
    if(nearby>=0)
    {
        Facility& site=m_Facilities[nearby];
        site.exteriorObserved=true;
        site.signRead=site.signCondition==SignCondition::Readable;
    }
    int nearest=-1;
    float best=(std::numeric_limits<float>::max)();
    for(size_t i=0;i<m_Facilities.size();++i)
    {
        const Facility& site=m_Facilities[i];
        const float dx=m_PlayerX-site.x-WorldContent::FacilityAccessOffset(site.type).x,dy=m_PlayerY-site.y-WorldContent::FacilityAccessOffset(site.type).y;
        const float distance=dx*dx+dy*dy;
        if(distance<best) { best=distance; nearest=int(i); }
    }
    int building=-1;
    for(size_t i=0;i<m_Buildings.size();++i) {
        const auto& b=m_Buildings[i];
        const int step=WorldContent::OrdinaryAccessStep(b.model);
        const float dx=m_PlayerX-b.x-b.facingX*step,dy=m_PlayerY-b.y-b.facingY*step;
        const float distance=dx*dx+dy*dy;
        if(distance<best) {best=distance;building=int(i);}
    }
    if(building>=0) {
        const auto& parcel=m_Buildings[building];
        m_LocationText="[가까운 주소]\n"+std::string(kSites[parcel.appearance].name)+"\n"+BuildingAddress(parcel);
        return;
    }
    m_LocationText=nearest>=0?"[가까운 주소]\n"+FacilityAddress(m_Facilities[nearest]):
        "[가까운 주소] 등록된 주소가 없습니다.";
}

void PrototypeWorld::ShowLocation()
{
    RefreshLocation();
    std::string text=m_LocationText;
    std::string condition=" · 위생 "+std::to_string(int(100.f-m_Contamination))+" · 스트레스 "+std::to_string(int(m_Stress));
    if(m_Contamination>=55.f) condition+=" · 세면 권장";
    if(m_Stress>=60.f) condition+=" · 휴식 권장";
    if(m_Wetness>=1.f) condition+=" · 젖음 "+std::to_string(int(m_Wetness))+"%";
    if(m_Chill>=45.f) condition+=" · 추위로 기력 회복 저하";
    else if(m_Chill>=20.f) condition+=" · 몸이 식는 중";
    const auto weather=DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds);
    if(m_Interior.model<0 && weather.wetness>.15f)
        condition+=m_Boots?" · 장화로 젖은 길 피로 완화":" · 젖은 길에서 기력 추가 소모";
    if(weather.snow>.1f) condition+=" · 눈 내림";
    if(weather.rain>=.5f) condition+=" · 밭에 빗물 사용 가능";
    const auto titleEnd=text.find('\n');
    text.insert(titleEnd==std::string::npos?text.size():titleEnd,condition);
    const int home=PlayerHome();
    if(home>=0) {
        const auto gate=WorkAccess(home);
        const float x=float(gate[0]),y=float(gate[1]);
        const float distance=WorldContent::TilesToMetres(std::hypot(x-m_PlayerX,y-m_PlayerY));
        text+="\n[내 거처] "+WorkSiteAddress(home);
        if(IsPlayersHome(HomeAddress(m_Interior))) text+=" · 현재 위치";
        else text+="\n[귀가] 입구 "+DirectionTo(x,y,.20f)+" · 약 "+
            std::to_string(int(std::lround(distance)))+"m";
    }
    const auto door=FindInteriorEntrance();
    const int address=HomeAddress(m_Interior.model>=0?m_Interior:door);
    const int owner=HomeResident(address);
    if(owner>=0 && !IsPlayersHome(address)) {
        text+="\n[거주자] "+std::string(ResidentGivenName(owner))+
            (HomeAddress(m_Residents[owner].interior)==address?" · 재택":" · 외출 중");
    }
    if(IsPlayersHome(HomeAddress(m_Interior))) {
        text+="\nCtrl+Enter 자리 지정";
        for(int i=0;i<int(HomeUse::Count);++i) {
            const auto use=HomeUse(i);
            text+="\n"+std::string(HomeUseName(use))+" · "+HomeSpotDirections(use);
        }
    }
    SetDialogue(text);
}

const char* PrototypeWorld::ResidentGivenName(int index)
{
    if(index<0) return "첫 생존자";
    // Preserve the original first twelve display names and the saved resident
    // order. Repeated given names receive different family names, including
    // after the monitor filters out residents who died or became the player.
    static const auto roster=[] {
        const char* given[]={"서린","도윤","하진","민서","유라","태오","지안","시온","나래","윤호","소담","해준"};
        const char* families[]={"김","최","이","윤","한","정","박","오","신","문","전","강",
            "장","황","양","홍","유","배","서","백","권","안","조","임"};
        constexpr size_t names=sizeof(given)/sizeof(*given),surnames=sizeof(families)/sizeof(*families);
        std::array<std::string,names*(surnames+1)> result;
        for(size_t i=0;i<result.size();++i) {
            const auto group=i/names;
            if(group) result[i]=families[(i%names*5+group-1)%surnames];
            result[i]+=given[i%names];
        }
        return result;
    }();
    return roster[size_t(index)%roster.size()].c_str();
}

std::wstring PrototypeWorld::HouseDoorPrompt(const InteriorTarget& target,bool open) const
{
    const int site=HomeAddress(target);
    if(site<0) return L"";
    const int type=target.facility?m_Facilities[target.index].type:m_Buildings[target.index].appearance;
    if(type!=TypeId(FacilityType::DetachedResidence) && type!=TypeId(FacilityType::SharedResidence)) return L"";
    const auto action=open?L"E 문 닫기":L"E 문 열기";
    if(IsPlayersHome(site)) return std::wstring(L"내 집 · ")+action+L" · Shift+E 방문 설정";
    const int owner=HomeResident(site);
    if(owner<0) return std::wstring(EstateAddress(site)?L"유품이 남은 집 · ":L"빈집 · ")+action;
    wchar_t name[32]={};
    MultiByteToWideChar(CP_UTF8,0,ResidentGivenName(owner),-1,name,32);
    const bool away=HomeAddress(m_Residents[owner].interior)!=site;
    const bool knock=m_Interior.model<0 && m_GuestHome!=site;
    return std::wstring(name)+(away?L"의 집 · 외출 중 · ":L"의 집 · ")+(knock?L"E 노크":action);
}

void PrototypeWorld::PrintGeneratedNpcDialogue(int npc)
{
	const ResidentNpc& person=m_Residents[npc];
	static const char* roles[]={"보급 담당","식량 담당","기술 연구자"};
    const char* bond=person.relationship<=-25?"적대":
        (person.relationship<0 || person.social.trust<0 || person.social.grievance>=12)?"경계":
        person.relationship>=50 && person.social.trust>=6?"신뢰":person.relationship>=18?"친밀":"중립";
	static const char* reports[]={
		"내가 직접 입구까지 갔어. 주소판은 남아 있었지만 안으로 들어가지는 못했어.",
		"회수꾼에게 전해 들었어. 오래된 이야기라 지금도 같은 상태인지는 몰라.",
		"근처에서 장치를 뜯는 소리를 들었어. 누가 있었는지는 확인 못 했어.",
		"지난번에는 입구로 다가갈 수 있었어. 그게 건물 안도 안전하다는 뜻은 아니야.",
		"그곳의 자료가 필요해. 장치부터 켜지 말고 남아 있는 기록부터 읽어 봐.",
		"우리 작업장에서는 고대 부품을 나무 틀에 고정해 쓰고 있어. 원래 용도는 아직 몰라.",
		"시설이 남아 있다고 우리가 곧바로 쓸 수 있는 건 아니야. 보수할 지식이 필요하지.",
		"그쪽을 조사했다면 사람들에게 알려 줘. 아는 것과 추측하는 것은 구분해서 말해 줘."
	};
	const int turn=m_NpcConversationCount++;
	int district=4; float closest=1e9f;
	for(const Facility& candidate:m_Facilities)
	{
		const float dx=candidate.x-m_Residents[npc].worldX,dy=candidate.y-m_Residents[npc].worldY;
		const float distance=dx*dx+dy*dy;
		if(distance<closest) {closest=distance;district=candidate.district;}
	}
	std::vector<int> local;
	for(size_t i=0;i<m_Facilities.size();++i) if(m_Facilities[i].district==district) local.push_back(int(i));
    const auto& cityWorkshop=m_CityWorkshops[person.village];
    const bool canTakeOreOrder=cityWorkshop.worker==npc && cityWorkshop.stage>=WorkshopStage::Powered &&
        cityWorkshop.oreOrder==OreOrder::None && person.personalKnowledge>0 && person.relationship>=0 &&
        person.social.trust>=-5;
    const std::string actions=std::string("\nO 상자 제작법 · U 동력 전수 · Enter 교환")+
        (canTakeOreOrder?" · Shift+T 광석 가공 의뢰":"");
	if(local.empty()) {SetDialogue("[주민] 이 마을의 기록을 아직 모으고 있습니다."+actions,npc);return;}
	auto& workshop=m_CityWorkshops[person.village];
    std::string waterHint;
    if(person.village==m_StartCity && m_LocalWorkshop>=0 &&
       (turn==0 || npc==m_LocalWorker || std::hypot(person.worldX-m_WaterPoint[0],person.worldY-m_WaterPoint[1])<6.f)) {
        if(m_PumpState==PumpState::Operational)
            waterHint=m_WaterServings?"펌프가 돌아가서 이제 우리도 지나가다 물을 마셔.":"탱크가 비었어. 비축조에 물이 남았는지 봐 줘.";
        else if(!m_WaterInspected)
            waterHint="청록색 수도전이 "+DirectionTo(float(m_WaterPoint[0]),float(m_WaterPoint[1]))+"에 있어. 거기서 E를 눌러 물을 마셔.";
        else if(!m_Facilities[m_LocalWorkshop].studied && m_PumpState==PumpState::Broken)
            waterHint="정비공방이 "+DirectionTo(float(m_WorkshopPath.back()[0]),float(m_WorkshopPath.back()[1]))+"에 있어. 입구에서 Q로 조사하고 K로 펌프 정비 기록을 읽을 수 있어.";
        else if(m_PumpState==PumpState::Repaired)
            waterHint="손잡이가 단단히 고정됐어. 탱크에 빈자리가 있으면 Enter로 한번 돌려 봐.";
        else if(m_Resources[ItemArt::Wood]<2)
            waterHint="공방에서 G로 목재 두 개를 챙겨 와. 손잡이를 새로 만들 수 있어.";
        else waterHint="이제 급수대로 돌아가서 Enter로 손잡이를 확인해 봐.";
        waterHint="[급수대] "+waterHint+"\n";
    }
    const bool workshopLead=npc==workshop.worker && workshop.site>=0 && !workshop.heard;
    if(workshopLead) {
        workshop.heard=true;
        const std::string news=WorkSiteAddress(workshop.site)+" · 공방 작업대는 축이 빠지면 멈춘대. 정비서의 결합부 그림을 봐.";
        auto& known=m_Residents[npc].knownNews;
        if(known.size()>=20) known.erase(known.begin());
        known.push_back(news);
        if(workshop.site<int(m_Facilities.size())) m_Facilities[workshop.site].reported=true;
        SetDialogue(waterHint+"[공방 주민 전언] "+news+" · J 단서 기록\n"+SocialSummary(npc,false)+actions,npc);
        return;
    }
    // Rotate both the subject and wording. A district with eight or sixteen
    // facilities must not repeat the same eight site/report pairs forever.
    const auto sequence=size_t(turn);
    int destination=local[(size_t(npc)*3+sequence/8+sequence%8)%local.size()];
    std::string report=reports[size_t(turn)%8];
    const int wanted=person.social.promisedUntil>=0.f?person.social.requestedItem:CurrentRequest(npc);
    if(wanted>=0) {
        float best=(std::numeric_limits<float>::max)();
        for(int id:local) {
            const auto& source=m_Facilities[id];
            const auto rule=ResourceFor(source.type);
            auto stock=source.stock;
            if(rule.item!=wanted || AvailableHarvest(stock,rule)<=0) continue;
            const auto distance=std::hypot(person.worldX-source.x,person.worldY-source.y);
            if(distance>=best) continue;
            best=distance;
            destination=id;
            report=std::string(SocialItemName(wanted))+" 한 개가 필요해. 여기서 구할 수 있을 거야. Q로 먼저 살펴봐.";
        }
    }
    Facility& site=m_Facilities[destination];
    const std::string news=FacilityAddress(site)+" · "+report;
	auto& known=m_Residents[npc].knownNews;
	if(std::find(known.begin(),known.end(),news)==known.end()) {
		if(known.size()>=20) known.erase(known.begin());
		known.push_back(news);
	}
	RecordMonitorEvent(person.village,"news","주민 전언: "+news,MonitoringDistrictAt(person.worldX,person.worldY,person.village));
	site.reported=true;
    const char* greeting=person.woundAge>0.f?"상처가 아파서 길게는 못 해.":
        person.hydration<25.f?"목이 타네. 물 좀 남아 있어?":
        person.social.grievance>=8?"지난 일은 아직 잊지 않았어.":
        person.fatigue>=person.restThreshold?"잠깐만. 오늘은 좀 쉬어야겠어.":
        person.social.trust>=6?"마침 잘 왔어. 너한테 먼저 알려 주고 싶었어.":
        person.generosity>=70?"너도 알아 두면 도움이 될 거야.":
        person.generosity<35?"들은 얘기야. 확인은 직접 해.":"짧게 얘기할게.";
    SetDialogue(waterHint+"["+std::string(ResidentGivenName(npc))+" · "+roles[person.role]+" · "+bond+"] "+
        greeting+std::string("\n")+
		FacilityAddress(site)+" · "+DirectionTo(static_cast<float>(site.x),static_cast<float>(site.y))+"\n"+
		std::string(report)+"\n[간판/전언] "+FacilitySignText(site)+" · [유형] "+FacilityTypeName(site)+
		"\n"+SocialSummary(npc,false)+actions,npc);
}

void PrototypeWorld::BroadcastSignal()
{
	static const char* channels[]={"정착촌 생활방송 91.2","회수꾼 교신 104.6","옛 자동방송 118.3","지역 구조망 142.8"};
	static const char* messages[]={
		"회수한 자료는 젖지 않게 싸서 가져오세요. 시설 가동 여부는 확인되지 않았습니다.",
		"주소를 남깁니다. 현장 상태를 확인할 수 있는 사람의 보고를 기다립니다.",
		"남은 자재를 기록하고 있습니다. 전력이나 수도가 복구되었다는 뜻은 아닙니다.",
		"붕괴한 구조물을 함부로 통과하지 마세요. 입구에서 흔적부터 살펴보세요.",
		"읽을 수 없는 문서는 버리지 마세요. 다른 지식을 배운 뒤 다시 해석할 수 있습니다.",
		"입구의 주소판을 확인해 주세요. 비슷한 외형의 시설을 혼동하지 마세요."
	};
	const int count=m_RadioCount++,channel=count%4;
	Facility& site=m_Facilities[(count*5+4)%m_Facilities.size()];
	if(channel==2 && !m_KnowsEnglish)
		SetDialogue("[라디오 | "+std::string(channels[channel])+"]\nMAINTENANCE REQUIRED. STATION "+std::to_string(site.number)+".\n[미해석] 자동방송으로 보이지만 영어를 이해하지 못한다. 주소 전체는 확인되지 않았다.");
	else
	{
		site.reported=true;
		SetDialogue("[라디오 | "+std::string(channels[channel])+"]\n"+FacilityAddress(site)+"\n"+
			(channel==2?"[기초 영어 해석] 정비가 필요하다는 반복 안내다. 방송이 오래된 기록인지 확인해야 한다.":messages[(count/4+channel)%6])+
			"\n[신뢰도] 수신 정보 · 현장 미확인 / R: 다음 채널");
	}
}

void PrototypeWorld::ReceiveMorse()
{
	static const char* words[]={"SOS","WAIT","HELP","SAFE"};
	static const char* meanings[]={"구조 요청","대기","도움 요청","안전"};
	const int count=m_MorseCount++,message=(count+count/8)%4;
	const Facility& site=m_Facilities[(count*7+3)%m_Facilities.size()];
	const std::string raw=std::string(words[message])+" "+std::to_string(site.number);
	std::string result="[모스 수신]\n"+Morse(raw);
	if(!m_KnowsMorse) result+="\n규칙적으로 반복되는 짧고 긴 신호다. 통신시설에서 부호표를 찾아 학습해야 한다.";
	else if(!m_KnowsEnglish) result+="\n[부호 해독] "+raw+"\n문자로 바꿨지만 영어의 뜻을 충분히 이해하지 못한다. 학교 자료가 도움이 될 수 있다.";
	else result+="\n[기초 해석] "+std::string(meanings[message])+" / 건물번호 "+std::to_string(site.number)+
		"\n송신자가 도로명과 구역을 보내지 않아 정확한 위치는 알 수 없다. 안전 여부도 현장 확인이 필요하다.";
	SetDialogue(result);
}

void PrototypeWorld::DrawFacility(int index,float sx,float sy)
{
    const auto& site=m_Facilities[index];
    const int model=ModularBuildings::ForFacility(site.type);
    SetSiteLife(index);
    m_Renderer->DrawBuildingModel(model,sx,sy,0,-1,
        {WorldContent::TilesToMetres(m_PlayerX-site.x),WorldContent::TilesToMetres(m_PlayerY-site.y),
         1.55f+PlayerRenderElevation()},BuildingVisibility(model,index,true),
        m_Renderer->RegisterPick(Renderer::PickKind::Door,index,FindInteriorEntrance(false,index).model>=0));
    if(site.crateCount>0) {
        const auto access=WorldContent::FacilityAccessOffset(site.type);
        float x,y;
        WorldToScreen(float(site.x+access.x),float(site.y+access.y),&x,&y);
        m_Renderer->DrawSupply(ItemArt::Crate,x+WorldContent::kPixelsPerMetre*.75f,y);
    }
}
