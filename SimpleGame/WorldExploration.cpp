#include "stdafx.h"
#include "PrototypeWorld.h"
#include "Renderer.h"
#include "FacilityCatalog.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace
{
	const int kExtent=1024, kSide=kExtent*2+1;
	unsigned WorldHash(unsigned value) { value ^= value >> 16; value *= 0x7feb352du; value ^= value >> 15; value *= 0x846ca68bu; return value ^ (value >> 16); }
	bool RareFacility(int type) { return type==29 || type==30 || type==32 || type==41 || type==44 || type==45 || type==46 || type==55; }
	using WorldContent::kSites;
	using WorldContent::SiteInfo;
	const char* kDomains[]={"건축","기계","전기","생물","컴퓨터"};
	const char* kLevels[]={"미이해","기초 이해","구조 식별"};
	const int kPrerequisites[]={-1,0,1,0,2};
	std::wstring Wide(const std::string& text)
	{
		const int size=MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0);
		std::wstring result(size,L' ');
		MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),&result[0],size);
		return result;
	}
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

std::string PrototypeWorld::DistrictName(int district) const
{
	static const char* names[]={"서북 물류지구","북부 연구지구","북동 관측지구","서부 주거지구","중앙 정착지구","동부 생산지구","서남 수변지구","남부 교통지구","동남 에너지지구"};
	return district<9?names[district]:std::string(names[(district-9)%9])+" "+std::to_string((district-9)/9+1)+"구역";
}

std::string PrototypeWorld::FacilityAddress(const Facility& site) const
{
	static const char* roads[]={"회수로","탐구로","별빛로","생활로","새빛로","제작로","수로길","환승로","동력로"};
	return "대한민국 한울시 "+DistrictName(site.district)+" "+roads[site.district<9?site.district:(site.district-9)%9]+" "+std::to_string(site.number);
}

std::string PrototypeWorld::FacilityName(const Facility& site) const
{
	return site.inspected && m_Knowledge[kSites[site.type].domain]>0?kSites[site.type].name:"용도 미상의 고대 시설";
}

void PrototypeWorld::InitializeExploration()
{
	m_Facilities.clear();
    m_StartX=(int(WorldHash(m_WorldSeed^141u)%7)-3)*224;
    m_StartY=(int(WorldHash(m_WorldSeed^283u)%7)-3)*224;
    m_PlayerX=m_CameraX=float(m_StartX); m_PlayerY=m_CameraY=float(m_StartY);
    for(auto& npc:m_Residents) { npc.worldX+=m_StartX; npc.worldY+=m_StartY; }
	const int offsets[8][2]={{-15,-10},{-5,-10},{7,-10},{17,-10},{-15,11},{-5,11},{7,11},{17,11}};
	const int central[8][2]={{-5,4},{4,7},{7,-6},{-12,7},{12,-12},{-13,-10},{20,14},{-20,-16}};
	const int districtTypes[9][8]={
		{10,13,16,17,39,50,52,18},
		{14,27,28,29,30,9,45,48},
		{11,31,44,55,54,6,32,38},
		{0,12,15,2,46,49,53,47},
		{20,4,2,1,6,8,24,23},
		{3,25,26,40,41,43,51,5},
		{19,21,22,34,37,57,56,58},
		{7,35,36,38,17,16,42,59},
		{4,32,33,51,54,29,30,18}
	};
	for(int d=0;d<9;++d)
	{
		const int cx=m_StartX+(d%3-1)*64,cy=m_StartY+(d/3-1)*56;
		for(int i=0;i<8;++i)
		{
			const int x=d==4?m_StartX+central[i][0]:cx+offsets[i][0];
			const int y=d==4?m_StartY+central[i][1]:cy+offsets[i][1];
			const int slot=d==4?(i+int(WorldHash(m_WorldSeed^591u)%8))%8:i;
			const int original=districtTypes[d][slot];
			const int type=RareFacility(original)?(d==1?14:10):original;
			m_Facilities.push_back({x,y,d,11+(i%4)*10+(i/4),type});
		}
		if(d!=4) m_Residents.push_back({static_cast<float>(cx+2),static_cast<float>(cy),false});
	}
	// Stable parcel hashes: density varies by neighborhood; rare facilities only
	// roll in remote districts, never as guaranteed starter landmarks.
	const int common[]={0,0,0,0,12,12,12,13,13,10,15,16,17,19,35,40};
	const int rare[]={29,30,32,41,44,45,46,55};
	std::vector<int> ordinary;
	for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) if(!RareFacility(type)) ordinary.push_back(type);
	for(int region=0;region<81;++region)
	{
		const int cx=(region%9-4)*224,cy=(region/9-4)*224;
		const unsigned density=45+WorldHash((region+719u)^m_WorldSeed)%41;
		for(int row=0;row<19;++row) for(int col=0;col<19;++col)
		{
			if(row==9 || col==9) continue; // Keep arterial roads clear.
			const int x=cx+(col-9)*10,y=cy+(row-9)*10+int(WorldHash(unsigned(region*361+row*19+col)^m_WorldSeed^8129u)%3)-1;
			if(std::abs(x-m_StartX)<112 && std::abs(y-m_StartY)<112) continue;
			const unsigned parcel=unsigned(region*361+row*19+col);
			if(WorldHash((parcel+20260915u)^m_WorldSeed)%100>=density) continue;
			const unsigned roll=WorldHash((parcel+917231u)^m_WorldSeed);
			int type;
			if((std::abs(cx-m_StartX)>=448 || std::abs(cy-m_StartY)>=448) && roll%10000<24)
				type=rare[WorldHash((parcel+551u)^m_WorldSeed)%8];
			else if(roll%100<78)
				type=common[WorldHash((parcel+771u)^m_WorldSeed)%16];
			else
				type=ordinary[WorldHash((parcel+991u)^m_WorldSeed)%ordinary.size()];
			m_Facilities.push_back({x,y,region+9,101+row*40+col*2+(row%2),type});
		}
		m_Residents.push_back({float(cx+2),float(cy),false});
	}
	for(int type=60;type<70;++type) m_Facilities.push_back({m_StartX-24+(type-60)%5*12,m_StartY+30+(type-60)/5*12,4,101+(type-60)*2,type});
	m_Terrain.resize(kSide*kSide);
	m_FacilityCenters.assign(kSide*kSide,-1);
	m_FacilityFootprints.assign(kSide*kSide,false);
	for(int y=-kExtent;y<=kExtent;++y)
		for(int x=-kExtent;x<=kExtent;++x)
			m_Terrain[(y+kExtent)*kSide+x+kExtent]=GetBaseTerrain(x,y);
	auto road=[&](int x,int y)
	{
		if(std::abs(x)<kExtent-2 && std::abs(y)<kExtent-2)
			m_Terrain[(y+kExtent)*kSide+x+kExtent]=Terrain::Road;
	};
	auto horizontal=[&](int a,int b,int y)
	{
		for(int x=(std::min)(a,b);x<=(std::max)(a,b);++x)
			for(int w=-1;w<=1;++w) road(x,y+w);
	};
	auto vertical=[&](int a,int b,int x)
	{
		for(int y=(std::min)(a,b);y<=(std::max)(a,b);++y)
			for(int w=-1;w<=1;++w) road(x+w,y);
	};
	// Connect districts, their service streets and each individual entrance.
	horizontal(m_StartX-30,m_StartX+30,m_StartY+27);
	horizontal(m_StartX-30,m_StartX+30,m_StartY+39);
	for(int row=-1;row<=1;++row) horizontal(m_StartX-90,m_StartX+90,m_StartY+row*56);
	for(int column=-1;column<=1;++column) vertical(m_StartY-82,m_StartY+82,m_StartX+column*64);
	for(int row=-4;row<=4;++row) horizontal(-1000,1000,row*224);
	for(int col=-4;col<=4;++col) vertical(-1000,1000,col*224);
	for(const Facility& site:m_Facilities)
	{
		const int avenue=site.district<9?m_StartY+(site.district/3-1)*56:((site.district-9)/9-4)*224;
		horizontal(site.x,site.x+4,site.y-3);
		vertical(site.y-3,avenue,site.x+4);
	}
    // Frequent cross streets avoid long detours around entire districts.
    for(int region=0;region<81;++region) {
        const int cx=(region%9-4)*224, cy=(region/9-4)*224;
        if(cx==m_StartX && cy==m_StartY) continue;
        for(int row=-9;row<=9;++row) horizontal(cx-96,cx+96,cy+row*10-4);
    }
    // Walkable aprons surround compact 3x3 building footprints.
    for(const auto& site:m_Facilities)
        for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx) road(site.x+dx,site.y+dy);
	for(size_t i=0;i<m_Facilities.size();++i)
	{
		const Facility& site=m_Facilities[i];
		m_FacilityCenters[(site.y+kExtent)*kSide+site.x+kExtent]=static_cast<int>(i);
		for(int dy=-1;dy<=1;++dy)
			for(int dx=-1;dx<=1;++dx)
			{
				const int cell=(site.y+dy+kExtent)*kSide+site.x+dx+kExtent;
				m_Terrain[cell]=Terrain::Ruin;
				m_FacilityFootprints[cell]=true;
			}
	}
	RefreshLocation();
}

PrototypeWorld::Terrain PrototypeWorld::GetTerrain(int x,int y) const
{
	if(x<=-kExtent+2 || x>=kExtent-2 || y<=-kExtent+2 || y>=kExtent-2) return Terrain::Rubble;
	return m_Terrain.empty()?GetBaseTerrain(x,y):m_Terrain[(y+kExtent)*kSide+x+kExtent];
}

int PrototypeWorld::FacilityAt(int x,int y) const
{
	if(std::abs(x)>kExtent || std::abs(y)>kExtent) return -1;
	return m_FacilityCenters[(y+kExtent)*kSide+x+kExtent];
}

int PrototypeWorld::FindNearbyFacility() const
{
	int nearest=-1; float best=3.5f;
	const int px=int(std::floor(m_PlayerX)),py=int(std::floor(m_PlayerY+3));
	for(int y=py-4;y<=py+4;++y) for(int x=px-4;x<=px+4;++x)
	{
		const int i=FacilityAt(x,y);
		if(i<0) continue;
		const Facility& site=m_Facilities[i];
		const float distance=hypotf(m_PlayerX-site.x,m_PlayerY-(site.y-3));
		if(distance<best) { best=distance; nearest=i; }
	}
	return nearest;
}

std::string PrototypeWorld::DirectionTo(float x,float y) const
{
	const float sx=(x-m_PlayerX)-(y-m_PlayerY),sy=(x-m_PlayerX)+(y-m_PlayerY);
	if(fabsf(sx)<4 && fabsf(sy)<4) return "바로 근처";
	if(fabsf(sx)<fabsf(sy)*0.42f) return sy>0?"화면 위쪽":"화면 아래쪽";
	if(fabsf(sy)<fabsf(sx)*0.42f) return sx>0?"화면 오른쪽":"화면 왼쪽";
	return sy>0?(sx>0?"화면 오른쪽 위":"화면 왼쪽 위"):(sx>0?"화면 오른쪽 아래":"화면 왼쪽 아래");
}

std::string PrototypeWorld::InspectionText(const Facility& site) const
{
	const SiteInfo& info=kSites[site.type];
	const int level=m_Knowledge[info.domain];
	static const char* traces[]={"입구 주변에 오래된 발자국이 남아 있다.","문틀이 뒤틀려 있다. 내부 안전은 확인되지 않았다.","바람이 새는 틈에서 금속이 떨리는 소리가 난다.","누군가 회수한 부품을 문 옆에 모아 두었다."};
	return "[시설 조사 | "+std::string(kDomains[info.domain])+" · "+kLevels[level]+"] "+FacilityName(site)+"\n"+
		FacilityAddress(site)+"\n"+(level==0?info.exterior:level==1?info.understood:info.expert)+" "+
		traces[(site.inspections+site.number)%4]+"\n"+
		(site.studied?"자료를 읽은 장소다. 다른 관련 자료를 배운 뒤 다시 조사하면 이해가 달라질 수 있다.":"읽을 수 있는 자료를 발견했다. K로 자료를 살펴본다.")+ResourceStatus(site);
}

void PrototypeWorld::InspectFacility()
{
	const int index=FindNearbyFacility();
	if(index<0)
	{
		SetDialogue("[시설 조사] 조사할 입구가 가깝지 않다. 시설 앞의 황색 주소판으로 이동하세요. H: 현재 위치");
		return;
	}
	Facility& site=m_Facilities[index];
	site.inspected=true;
	++site.inspections;
	SetDialogue(InspectionText(site));
}

void PrototypeWorld::StudyFacility()
{
	const int index=FindNearbyFacility();
	if(index<0 || !m_Facilities[index].inspected)
	{
		SetDialogue("[자료 학습] 먼저 시설 입구에서 Q로 조사하여 자료를 찾아야 한다.");
		return;
	}
	Facility& site=m_Facilities[index];
	const SiteInfo& info=kSites[site.type];
	if(site.studied) { SetDialogue("[자료 학습] 이미 읽은 자료다. 같은 자료를 반복해서 읽어도 지식이 증가하지 않는다."); return; }
	const int prerequisite=kPrerequisites[info.domain];
	if(prerequisite>=0 && m_Knowledge[prerequisite]==0)
	{
		SetDialogue("[자료 학습] "+std::string(info.material)+"\n용어를 이해하지 못한다. 먼저 "+kDomains[prerequisite]+" 기초 자료가 필요하다. 자료 위치는 조사 기록에 남겼다.");
		return;
	}
	site.studied=true;
	m_Knowledge[info.domain]=(std::min)(2,m_Knowledge[info.domain]+1);
	if(site.type==6) m_KnowsMorse=true;
	if(site.type==1 || site.type==48) m_KnowsEnglish=true;
	SetDialogue("[자료 학습] "+std::string(info.material)+"\n"+kDomains[info.domain]+" 지식: "+kLevels[m_Knowledge[info.domain]]+
		(site.type==6?" / 모스 부호표를 읽는 법을 익혔다.":"")+((site.type==1 || site.type==48)?" / 기초 영어 표현을 익혔다.":"")+
		"\nQ로 다시 조사해 달라진 해석을 확인하세요. 개인의 이해가 늘었으며 시설이 복구된 것은 아니다.");
}

void PrototypeWorld::ShowJournal()
{
	std::vector<int> visited;
	for(size_t i=0;i<m_Facilities.size();++i)
		if(m_Facilities[i].inspected || m_Facilities[i].reported) visited.push_back(static_cast<int>(i));
	if(visited.empty()) { SetDialogue("[조사 기록] 아직 조사나 제보 기록이 없다. Q 시설 조사 / E 대화 / R 라디오"); return; }
	const Facility& site=m_Facilities[visited[m_JournalIndex++%visited.size()]];
	const std::string status=site.inspected?(site.studied?"직접 조사 · 자료 학습 완료":"직접 조사 · 자료 미학습"):"제보 · 현장 미확인";
	SetDialogue("[기록 "+std::to_string((m_JournalIndex-1)%visited.size()+1)+"/"+std::to_string(visited.size())+"] "+status+
		"\n"+FacilityAddress(site)+"\n"+FacilityName(site)+" · "+DirectionTo(static_cast<float>(site.x),static_cast<float>(site.y))+
		"\nJ: 다음 장소 / Q: 현장에서 조사");
}

void PrototypeWorld::NextDialoguePage()
{
	if(m_DialoguePages.empty() || m_DialogueRemaining<=0.f) return;
	m_DialoguePage=(m_DialoguePage+1)%m_DialoguePages.size();
	m_DialogueText=m_DialoguePages[m_DialoguePage];
	if(m_DialoguePages.size()>1)
		m_DialogueText+=L"["+std::to_wstring(m_DialoguePage+1)+L"/"+std::to_wstring(m_DialoguePages.size())+L"] Space: 다음 자막";
	m_DialogueRemaining=(std::min)(12.f,(std::max)(5.f,static_cast<float>(m_DialogueText.size())*0.055f));
}
void PrototypeWorld::RefreshLocation()
{
	const Facility* nearest=&m_Facilities.front();
	float distance=1e9f;
	for(const Facility& site:m_Facilities)
	{
		const float dx=m_PlayerX-site.x,dy=m_PlayerY-site.y;
		const float d=dx*dx+dy*dy;
		if(d<distance) {distance=d;nearest=&site;}
	}
	m_LocationText=Wide("[월드 "+std::to_string(m_WorldSeed)+"] 한울시 "+DistrictName(nearest->district)+" (가상 지역)\n"+
		(FindNearbyFacility()>=0?"Q 조사 / K 자료 학습 | 인근 주소: "+FacilityAddress(m_Facilities[FindNearbyFacility()]):"가까운 주소: "+FacilityAddress(*nearest)+" · "+DirectionTo(static_cast<float>(nearest->x),static_cast<float>(nearest->y)))+
		"\nE 대화 · R 라디오 · M 모스 · J 기록 · H 위치");
}

void PrototypeWorld::ShowLocation()
{
	RefreshLocation();
	m_DialoguePages.assign(1,m_LocationText);
	m_DialoguePage=0;
	m_DialogueText=m_LocationText;
	m_DialogueRemaining=(std::min)(12.f,(std::max)(5.f,static_cast<float>(m_DialogueText.size())*0.055f));
}

void PrototypeWorld::PrintGeneratedNpcDialogue()
{
	const int npc=FindNearbyResident();
	if(npc<0) return;
	static const char* names[]={"서린","도윤","하진","민서","유라","태오","지안","시온","나래","윤호","소담","해준"};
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
	Facility& site=m_Facilities[local[(npc*3+turn/8)%local.size()]];
	site.reported=true;
	SetDialogue("[생존자 "+std::string(names[npc%12])+" | "+(turn%8==1?"전언 · 미확인":"관찰과 생활 이야기")+"]\n"+
		FacilityAddress(site)+" · "+DirectionTo(static_cast<float>(site.x),static_cast<float>(site.y))+"\n"+
		reports[turn%8]+"\n[현재 해석] "+FacilityName(site));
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

void PrototypeWorld::DrawFacility(const Facility& site,float sx,float sy)
{
	float px,py;
	WorldToScreen(m_PlayerX,m_PlayerY,&px,&py);
	const float alpha=fabsf(px-sx)<105 && sy<py+40 && sy+200>py?0.38f:1.f;
	const int appearance=kSites[site.type].appearance;
	const float shade=0.025f*(site.district%3);
	// A raised footprint consistently marks a non-walkable building.
	m_Renderer->DrawDiamond(sx,sy,130,64,0.12f,0.18f+shade,0.21f,alpha);
	if(appearance==0) DrawLandscapeLandmark(0,sx,sy);
	else if(appearance==4) DrawLandscapeLandmark(1,sx,sy);
	else if(appearance==2) DrawLandscapeLandmark(2,sx,sy);
	else if(appearance==6 || appearance==11)
	{
		// Relay tower / observatory dish.
		m_Renderer->DrawLine(sx-24,sy,sx-5,sy+150,7,0.29f,0.38f,0.42f,alpha);
		m_Renderer->DrawLine(sx+24,sy,sx-5,sy+150,5,0.23f,0.32f,0.36f,alpha);
		for(int i=0;i<4;++i)
			m_Renderer->DrawLine(sx-19+i*4.f,sy+20+i*28.f,sx+19-i*4.f,sy+40+i*28.f,2,0.41f,0.45f,0.44f,alpha);
		if(appearance==6)
		{
			for(int i=0;i<3;++i)
				m_Renderer->DrawLine(sx-37+i*8.f,sy+105+i*19.f,sx+37-i*8.f,sy+96+i*19.f,4,0.32f,0.44f,0.48f,alpha);
			m_Renderer->DrawCircle(sx-5,sy+153,4,8,0.74f,0.32f,0.16f,alpha);
		}
		else
		{
			m_Renderer->DrawCircle(sx+5,sy+109,37,16,0.38f,0.47f,0.48f,alpha);
			m_Renderer->DrawCircle(sx+15,sy+120,30,16,0.13f,0.23f,0.29f,alpha);
			m_Renderer->DrawLine(sx+6,sy+113,sx+49,sy+161,4,0.53f,0.55f,0.49f,alpha);
		}
	}
	else if(appearance==8 || appearance==9)
	{
		// Pipe galleries / sealed biological bays.
		for(int i=0;i<3;++i)
		{
			const float x=sx-40+i*36.f,y=sy+i*7.f;
			m_Renderer->DrawRect(x,y+29,29,52,0.21f,0.31f,0.33f,alpha);
			m_Renderer->DrawCircle(x,y+55,15,12,0.35f,0.45f,0.43f,alpha);
			m_Renderer->DrawLine(x-10,y+14,x-10,y+45,3,appearance==9?0.45f:0.13f,0.52f,0.47f,alpha);
			if(i<2) m_Renderer->DrawLine(x,y+5,x+36,y+12,7,0.36f,0.31f,0.24f,alpha);
		}
		if(appearance==9)
		{
			const float glass[]={sx-61,sy+7,sx+52,sy+34,sx+52,sy+103,sx-61,sy+76};
			m_Renderer->DrawPolygon(glass,4,0.24f,0.49f,0.44f,0.2f*alpha);
			m_Renderer->DrawLine(sx-61,sy+76,sx+52,sy+103,4,0.40f,0.47f,0.43f,alpha);
		}
	}
	else if(appearance==7)
	{
		// Broad station canopy and a stranded capsule.
		const float canopy[]={sx-77,sy+76,sx-24,sy+99,sx+76,sy+64,sx+31,sy+45};
		m_Renderer->DrawPolygon(canopy,4,0.32f,0.41f,0.43f,alpha);
		m_Renderer->DrawLine(sx-67,sy,sx-67,sy+73,6,0.25f,0.33f,0.36f,alpha);
		m_Renderer->DrawLine(sx+56,sy,sx+56,sy+56,6,0.25f,0.33f,0.36f,alpha);
		m_Renderer->DrawRect(sx,sy+23,90,24,0.38f,0.44f,0.43f,alpha);
		for(int i=0;i<5;++i) m_Renderer->DrawRect(sx-34+i*17.f,sy+27,12,10,0.06f,0.17f,0.23f,alpha);
	}
	else if(appearance==12)
	{
		// Street-front kiosk: pharmacy display or fuel dispenser beneath a damaged canopy.
		const float roof[]={sx-62,sy+55,sx-12,sy+73,sx+59,sy+52,sx+14,sy+35};
		m_Renderer->DrawPolygon(roof,4,0.34f,0.39f,0.38f,alpha);
		m_Renderer->DrawLine(sx-48,sy,sx-48,sy+53,4,0.28f,0.32f,0.33f,alpha);
		m_Renderer->DrawLine(sx+44,sy,sx+44,sy+44,4,0.28f,0.32f,0.33f,alpha);
		for(int i=0;i<3;++i)
		{
			m_Renderer->DrawRect(sx-30+i*30.f,sy+17,19,32,0.20f,0.29f,0.32f,alpha);
			m_Renderer->DrawRect(sx-30+i*30.f,sy+24,12,9,0.08f,0.17f,0.21f,alpha);
		}
		if(site.type==15)
		{
			m_Renderer->DrawRect(sx,sy+58,20,5,0.58f,0.72f,0.62f,alpha);
			m_Renderer->DrawRect(sx,sy+58,5,19,0.58f,0.72f,0.62f,alpha);
		}
		if(site.type==16) m_Renderer->DrawLine(sx+35,sy+27,sx+46,sy+2,3,0.10f,0.14f,0.17f,alpha);
	}
	else if(appearance==13)
	{
		// Fields or stacked growing trays; the city remains visible around them.
		for(int row=0;row<4;++row)
		{
			const float y=sy+row*(site.type==56?22.f:9.f);
			m_Renderer->DrawDiamond(sx,y,94,20,0.28f,0.24f,0.18f,alpha);
			for(int plant=0;plant<5;++plant)
				m_Renderer->DrawLine(sx-34+plant*17.f,y,sx-36+plant*17.f,y+7,3,0.35f,0.45f,0.25f,alpha);
		}
		if(site.type==56)
		{
			m_Renderer->DrawLine(sx-47,sy-10,sx-47,sy+81,4,0.33f,0.40f,0.39f,alpha);
			m_Renderer->DrawLine(sx+47,sy-10,sx+47,sy+81,4,0.33f,0.40f,0.39f,alpha);
		}
	}
	else if(appearance==14)
	{
		// Transformers, storage modules, heat exchangers and insulated bus bars.
		for(int unit=0;unit<3;++unit)
		{
			const float x=sx-42+unit*40.f;
			m_Renderer->DrawRect(x,sy+28,28,52,0.23f,0.31f,0.34f,alpha);
			for(int fin=0;fin<4;++fin)
				m_Renderer->DrawLine(x-10+fin*6.f,sy+8,x-10+fin*6.f,sy+45,2,0.39f,0.44f,0.43f,alpha);
			m_Renderer->DrawLine(x,sy+54,x,sy+76,5,0.47f,0.47f,0.37f,alpha);
		}
		m_Renderer->DrawLine(sx-42,sy+74,sx+38,sy+74,3,0.46f,0.31f,0.20f,alpha);
	}
	else if(appearance==15)
	{
		const float shell[]={sx-65,sy,sx-48,sy+75,sx+31,sy+82,sx+65,sy+10};
		m_Renderer->DrawPolygon(shell,4,0.24f,0.28f,0.28f,alpha);
		m_Renderer->DrawRect(sx,sy+28,52,56,0.025f,0.055f,0.07f,alpha);
		m_Renderer->DrawLine(sx-29,sy,sx-29,sy+58,5,0.42f,0.38f,0.29f,alpha);
		m_Renderer->DrawLine(sx+29,sy,sx+29,sy+58,5,0.42f,0.38f,0.29f,alpha);
		m_Renderer->DrawLine(sx-29,sy+58,sx+29,sy+58,5,0.42f,0.38f,0.29f,alpha);
		if(site.type==39)
		{
			m_Renderer->DrawLine(sx-12,sy-17,sx-12,sy+19,3,0.38f,0.32f,0.23f,alpha);
			m_Renderer->DrawLine(sx+12,sy-17,sx+12,sy+19,3,0.38f,0.32f,0.23f,alpha);
		}
		else m_Renderer->DrawLine(sx-1,sy,sx-1,sy+53,3,0.22f,0.32f,0.36f,alpha);
	}
	else if(appearance==16)
	{
		m_Renderer->DrawDiamond(sx,sy,136,57,0.09f,0.21f,0.26f,alpha);
		m_Renderer->DrawLine(sx-47,sy,sx-40,sy+130,10,0.40f,0.34f,0.25f,alpha);
		m_Renderer->DrawLine(sx-40,sy+130,sx+65,sy+141,8,0.44f,0.38f,0.27f,alpha);
		m_Renderer->DrawLine(sx+56,sy+139,sx+56,sy+62,2,0.38f,0.42f,0.42f,alpha);
		const float hull[]={sx-24,sy+18,sx+50,sy+7,sx+32,sy-9,sx-14,sy-5};
		m_Renderer->DrawPolygon(hull,4,0.28f,0.35f,0.36f,alpha);
		m_Renderer->DrawRect(sx+2,sy+22,27,19,0.32f,0.37f,0.35f,alpha);
	}
	else if(appearance==17)
	{
		m_Renderer->DrawDiamond(sx,sy,145,57,0.17f,0.22f,0.25f,alpha);
		m_Renderer->DrawRect(sx-40,sy+65,20,130,0.25f,0.33f,0.37f,alpha);
		m_Renderer->DrawRect(sx-40,sy+125,41,25,0.12f,0.25f,0.31f,alpha);
		const float wing[]={sx-29,sy+27,sx+17,sy+42,sx+62,sy+22,sx+15,sy+29};
		m_Renderer->DrawPolygon(wing,4,0.46f,0.49f,0.46f,alpha);
		m_Renderer->DrawLine(sx+16,sy+6,sx+16,sy+57,9,0.39f,0.44f,0.44f,alpha);
		m_Renderer->DrawLine(sx+6,sy+13,sx+27,sy+13,5,0.39f,0.44f,0.44f,alpha);
	}
	else if(appearance==18)
	{
		// Broken bridge decks remain separate; it is not a functional crossing.
		for(int half=0;half<2;++half)
		{
			const float x=sx-44+half*88.f;
			m_Renderer->DrawLine(x,sy-8,x,sy+47,12,0.26f,0.33f,0.36f,alpha);
			m_Renderer->DrawDiamond(x,sy+48,70,28,0.40f,0.43f,0.40f,alpha);
		}
		m_Renderer->DrawLine(sx-14,sy+53,sx-4,sy+43,2,0.46f,0.30f,0.22f,alpha);
	}
	else if(appearance==19 || appearance==20)
	{
		for(int bench=0;bench<3;++bench)
		{
			const float x=sx-36+bench*36.f;
			m_Renderer->DrawLine(x,sy,x,sy+19,4,0.34f,0.28f,0.21f,alpha);
			m_Renderer->DrawLine(x-15,sy+23,x+15,sy+17,7,0.44f,0.33f,0.22f,alpha);
		}
		if(appearance==19)
		{
			m_Renderer->DrawRect(sx+39,sy+51,36,35,0.30f,0.29f,0.23f,alpha);
			m_Renderer->DrawLine(sx+39,sy,sx+39,sy+34,3,0.43f,0.34f,0.23f,alpha);
			if(site.type==22) m_Renderer->DrawCircle(sx-25,sy+23,13,12,0.24f,0.30f,0.31f,alpha);
		}
		else
		{
			m_Renderer->DrawLine(sx-21,sy+34,sx+24,sy+38,4,0.47f,0.46f,0.39f,alpha);
			m_Renderer->DrawCircle(sx+15,sy+45,13,10,0.31f,0.36f,0.35f,alpha);
		}
	}
	else if(appearance==21)
	{
		m_Renderer->DrawLine(sx-44,sy,sx-44,sy+174,8,0.26f,0.34f,0.38f,alpha);
		for(int beam=0;beam<5;++beam)
			m_Renderer->DrawLine(sx-44,sy+25+beam*30.f,sx+5,sy+35+beam*30.f,3,0.33f,0.40f,0.42f,alpha);
		const float body[]={sx-12,sy+16,sx+21,sy+16,sx+20,sy+117,sx+5,sy+158,sx-11,sy+117};
		m_Renderer->DrawPolygon(body,5,0.44f,0.49f,0.48f,alpha);
		m_Renderer->DrawLine(sx-9,sy+58,sx+18,sy+58,6,0.16f,0.24f,0.29f,alpha);
		m_Renderer->DrawLine(sx-9,sy+111,sx+18,sy+111,5,0.16f,0.24f,0.29f,alpha);
	}	else
	{
		const float h=appearance==5?145.f:78.f;
		const float wall[]={sx-55,sy,sx+25,sy-23,sx+25,sy+h-23,sx-55,sy+h};
		const float side[]={sx+25,sy-23,sx+59,sy,sx+59,sy+h,sx+25,sy+h-23};
		m_Renderer->DrawPolygon(wall,4,0.27f+shade,0.33f,0.35f,alpha);
		m_Renderer->DrawPolygon(side,4,0.13f,0.22f,0.27f,alpha);
		m_Renderer->DrawDiamond(sx+2,sy+h,114,45,0.37f,0.42f,0.40f,alpha);
		if(appearance==5)
		{
			for(int row=0;row<5;++row)
				for(int rack=0;rack<4;++rack)
					m_Renderer->DrawRect(sx-42+rack*16.f,sy+20+row*23-rack*4,9,13,0.08f,0.28f,0.35f,alpha);
		}
		else if(appearance==3)
		{
			m_Renderer->DrawLine(sx-32,sy+20,sx-17,sy+110,12,0.43f,0.33f,0.21f,alpha);
			m_Renderer->DrawLine(sx-17,sy+110,sx+33,sy+129,10,0.47f,0.38f,0.25f,alpha);
			m_Renderer->DrawLine(sx+33,sy+129,sx+47,sy+102,5,0.25f,0.30f,0.32f,alpha);
		}
		else if(appearance==10)
		{
			for(int i=0;i<4;++i)
				m_Renderer->DrawLine(sx-43+i*18.f,sy+7-i*4,sx-43+i*18.f,sy+60-i*4,8,0.13f,0.23f,0.27f,alpha);
		}
		else
		{
			for(int i=0;i<5;++i) m_Renderer->DrawRect(sx-43+i*13.f,sy+45-i*3,8,21,0.08f,0.16f,0.19f,alpha);
			m_Renderer->DrawLine(sx-30,sy+70,sx+12,sy+59,4,0.48f,0.43f,0.27f,alpha);
		}
	}
	// Actual street number at the accessible entrance; no unknown facility name is revealed.
	float ex,ey;
	WorldToScreen(static_cast<float>(site.x),static_cast<float>(site.y-3),&ex,&ey);
	const auto resource=ResourceFor(site.type);
	const bool available=resource.item>=0 && (site.resourceTaken<resource.stock || (resource.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt));
	m_Renderer->DrawDiamond(ex,ey,26,13,available?0.26f:0.66f,available?0.72f:0.48f,available?0.47f:0.21f,0.8f);
	m_Renderer->DrawLine(ex,ey,ex,ey+23,2,0.43f,0.39f,0.30f);
	const std::string number=std::to_string(site.number);
	const float numberLeft=ex-(float(number.size()-1)*10.f+5.f)*0.5f;
	m_Renderer->DrawRect(ex,ey+29,float(number.size())*10.f+10.f,15,0.08f,0.13f,0.16f);
	const unsigned masks[]={63,6,91,79,102,109,125,7,127,111};
	const float lines[7][4]={{0,10,5,10},{5,10,5,5},{5,5,5,0},{0,0,5,0},{0,5,0,0},{0,10,0,5},{0,5,5,5}};
	for(size_t digit=0;digit<number.size();++digit)
	{
		const int value=number[digit]-'0';
		for(int edge=0;edge<7;++edge)
			if(masks[value]&(1<<edge))
				m_Renderer->DrawLine(numberLeft+digit*10+lines[edge][0],ey+24+lines[edge][1],numberLeft+digit*10+lines[edge][2],ey+24+lines[edge][3],1.2f,0.90f,0.69f,0.33f);
	}
}

namespace {
const char* kResourceNames[]={"목재","석재","고철","광석","원수","작물","식물 섬유","점토","약초"};
}
PrototypeWorld::ResourceRule PrototypeWorld::ResourceFor(int type) const
{
    switch(type) {
    case 60: case 50: case 3: case 17: case 25: case 26: case 43: return {2,24,3,0.f,false};
    case 61: case 24: return {0,24,3,0.f,false};
    case 62: case 35: case 36: return {1,24,3,0.f,false};
    case 63: case 39: return {3,18,2,0.f,true};
    case 64: return {4,12,2,180.f,false};
    case 65: case 19: return {5,12,2,300.f,false};
    case 66: return {6,12,2,240.f,false};
    case 67: return {7,24,3,0.f,false};
    case 68: return {0,12,2,600.f,false};
    case 69: return {8,8,1,300.f,false};
    // Ruined advanced facilities do not become operational farms or waterworks.
    default: return {-1,0,0,0.f,false};
    }
}
int PrototypeWorld::ResourceLoad() const
{
    int total=0;
    for(int count:m_Resources) total+=count;
    return total;
}
std::string PrototypeWorld::ResourceStatus(const Facility& site) const
{
    const auto rule=ResourceFor(site.type);
    if(rule.item<0) return "\n[채집] 입구에서 회수 가능한 기본 자원이 없다.";
    const bool renewed=rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt;
    const int remaining=renewed?rule.stock:(std::max)(0,rule.stock-site.resourceTaken);
    std::string status="\n[자원] "+std::string(kResourceNames[rule.item])+" "+std::to_string(remaining)+"/"+std::to_string(rule.stock);
    if(remaining==0)
        return status+(rule.renewal>0?" · 재생 대기 "+std::to_string(int(std::ceil((std::max)(0.f,site.resourceReadyAt-m_WorldSeconds))))+"초":" · 고갈, 자동 재생 없음");
    return status+(rule.tool?" · 기본 채굴 도구 필요":" · 맨손 수집 가능")+" · G 채집";
}
void PrototypeWorld::GatherResource()
{
    const int index=FindNearbyFacility();
    if(index<0) { SetDialogue("[채집] 주소판이 있는 시설 입구로 이동하세요. Q 조사 / B 배낭"); return; }
    Facility& site=m_Facilities[index];
    const auto rule=ResourceFor(site.type);
    if(rule.item<0) { SetDialogue("[채집] 여기에는 회수 가능한 기본 자원이 없습니다. 채집장·적치장·텃밭을 찾아보세요."); return; }
    if(!site.inspected) { SetDialogue("[채집] 먼저 Q로 입구와 자원의 상태를 조사하세요."); return; }
    if(rule.tool && !m_HasGatheringTool) { SetDialogue("[채굴] 기본 채굴 도구가 필요합니다. 목재 6개와 석재 6개를 모아 개인 작업대 또는 목공 작업장에서 T로 제작하세요."); return; }
    if(m_WorldSeconds<m_GatherReadyAt) return;
    if(rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt) {
        site.resourceTaken=0; site.resourceReadyAt=0.f;
    }
    if(site.resourceTaken>=rule.stock) { SetDialogue("[채집]"+ResourceStatus(site)); return; }
    const int amount=(std::min)(rule.amount,(std::min)(rule.stock-site.resourceTaken,120-ResourceLoad()));
    if(amount<=0) { SetDialogue("[배낭] 120개 한도에 도달했습니다. 개인 주거·작업대나 공동 식량저장고에서 V로 보관하세요."); return; }
    if(m_Stamina<2.f) { SetDialogue("[채집] 기력이 부족합니다. 잠시 쉬고 다시 시도하세요."); return; }
    m_Resources[rule.item]+=amount;
    site.resourceTaken+=amount;
    if(rule.renewal>0 && site.resourceTaken>=rule.stock) site.resourceReadyAt=m_WorldSeconds+rule.renewal;
    m_Stamina-=2.f;
    m_GatherReadyAt=m_WorldSeconds+1.f;
    SetDialogue("[채집 완료] "+std::string(kResourceNames[rule.item])+" +"+std::to_string(amount)+
        "\n"+FacilityAddress(site)+"\n배낭 "+std::to_string(ResourceLoad())+"/120 · B 목록"+ResourceStatus(site)+
        (rule.item==4?"\n원수는 식수가 아닙니다. 정수 전에는 마실 수 없습니다.":""));
}
void PrototypeWorld::ShowResources()
{
    std::string text="[자원 배낭] "+std::to_string(ResourceLoad())+"/120\n소지 / 공동 보관\n";
    for(int item=0;item<9;++item)
        text+=std::string(kResourceNames[item])+" "+std::to_string(m_Resources[item])+" / "+std::to_string(m_StoredResources[item])+"\n";
    text+=m_HasGatheringTool?"기본 채굴 도구 보유\n":"기본 채굴 도구 없음 · 목재 6 + 석재 6\n";
    text+="G 채집 · V 보관/회수 · T 도구 제작\n개인 작업대 또는 공동 저장고에서 V. 배낭이 비면 회수합니다.";
    SetDialogue(text);
}
void PrototypeWorld::StoreResources()
{
    const int index=FindNearbyFacility();
    if(index<0 || (m_Facilities[index].type!=20 && m_Facilities[index].type!=21)) {
        SetDialogue("[보관] 개인 주거·작업대 또는 공동 식량저장고 입구에서 V를 누르세요."); return;
    }
    const bool deposit=ResourceLoad()>0;
    for(int item=0;item<9;++item) {
        const int amount=deposit?m_Resources[item]:(std::min)(m_StoredResources[item],120-ResourceLoad());
        m_Resources[item]+=deposit?-amount:amount;
        m_StoredResources[item]+=deposit?amount:-amount;
    }
    ShowResources();
}
void PrototypeWorld::CraftGatheringTool()
{
    const int index=FindNearbyFacility();
    if(index<0 || (m_Facilities[index].type!=20 && m_Facilities[index].type!=24)) {
        SetDialogue("[도구 제작] 개인 주거·작업대 또는 목공 작업장에서 T를 누르세요."); return;
    }
    if(m_HasGatheringTool) { SetDialogue("[도구 제작] 이미 기본 채굴 도구를 가지고 있습니다."); return; }
    if(m_Knowledge[0]<1 || m_Resources[0]<6 || m_Resources[1]<6) {
        SetDialogue("[도구 제작] 건축 기초 지식과 배낭의 목재 6개, 석재 6개가 필요합니다."); return;
    }
    m_Resources[0]-=6; m_Resources[1]-=6; m_HasGatheringTool=true;
    SetDialogue("[도구 제작 완료] 기본 채굴 도구를 만들었습니다.\n노출 광맥 채굴장과 폐광산 입구에서 G로 표층 광석을 얻을 수 있습니다.\n깊은 갱도나 산업용 채굴 장비는 이용할 수 없습니다.");
}
