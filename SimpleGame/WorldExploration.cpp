#include "stdafx.h"
#include "PrototypeWorld.h"
#include "Renderer.h"
#include "FacilityCatalog.h"
#include "FacilityBalance.h"
#include "FacilityVisual.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <climits>
#include <limits>
#include <iostream>
#include <queue>

namespace
{
	const int kExtent=1024, kSide=kExtent*2+1;
	unsigned WorldHash(unsigned value) { value ^= value >> 16; value *= 0x7feb352du; value ^= value >> 15; value *= 0x846ca68bu; return value ^ (value >> 16); }
	using WorldContent::kSites;
	using WorldContent::SiteInfo;
	struct DistrictDef { const char* province; const char* city; const char* stem; int cityIndex; };
	const DistrictDef kDistricts[29]={
		{"세원특별시","","중앙",0},{"세원특별시","","서원",0},{"세원특별시","","동명",0},{"세원특별시","","남천",0},{"세원특별시","","북산",0},
		{"진명도","화진시","청하",1},{"진명도","화진시","연성",1},{"진명도","화진시","화원",1},{"진명도","화진시","신림",1},
		{"진명도","명주시","명서",2},{"진명도","명주시","도림",2},
		{"진명도","세림시","세온",3},{"진명도","세림시","청원",3},
		{"유광도","광림시","광현",4},{"유광도","광림시","유림",4},{"유광도","광림시","해성",4},{"유광도","광림시","송림",4},
		{"유광도","유천시","유강",5},{"유광도","유천시","청수",5},
		{"유광도","해원시","해명",6},{"유광도","해원시","서진",6},
		{"태림도","태성시","태원",7},{"태림도","태성시","성림",7},{"태림도","태성시","한울",7},{"태림도","태성시","진서",7},
		{"태림도","청림시","청명",8},{"태림도","청림시","녹원",8},
		{"태림도","도원시","도현",9},{"태림도","도원시","새림",9}
	};
	const int kCityBases[10][4]={
		{-160,-75,182,5},{230,-345,155,4},{420,-730,77,2},{715,-480,76,2},
		{-660,270,155,4},{-470,580,78,2},{-690,780,75,2},
		{605,560,155,4},{650,-80,77,2},{825,225,76,2}
	};
	const int kCityFirstDistrict[10]={0,5,9,11,13,17,19,21,25,27};
	const int kRequiredTypes[]={0,12,13,15,19,21,64,72,73};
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

std::string PrototypeWorld::DistrictName(int district) const
{
	return std::string(kDistricts[district].stem)+"구";
}

std::string PrototypeWorld::FacilityAddress(const Facility& site) const
{
	const DistrictDef& place=kDistricts[site.district];
	static const char* endings[]={"길","길","로","대로"};
    unsigned variant=1; int nearest=100000;
    const int search=WorldContent::FacilityParcelRadius(site.type)+20;
    for(int dy=-search;dy<=search;++dy) for(int dx=-search;dx<=search;++dx) {
        const int x=site.x+dx,y=site.y+dy;
        if(std::abs(x)>kExtent || std::abs(y)>kExtent) continue;
        const int cls=m_RoadClasses[(y+kExtent)*kSide+x+kExtent];
        const int distance=dx*dx+dy*dy;
        if(cls>0 && distance<nearest) {nearest=distance;variant=unsigned(cls);}
    }
	std::string address=std::string(place.province)+" ";
	if(*place.city) address+=std::string(place.city)+" ";
	return address+DistrictName(site.district)+" "+place.stem+endings[variant]+" "+std::to_string(site.number);
}

std::string PrototypeWorld::BuildingAddress(const BuildingParcel& parcel) const {
    Facility address={parcel.x+parcel.facingX*parcel.roadDistance,
        parcel.y+parcel.facingY*parcel.roadDistance,parcel.district,parcel.number,20};
    return FacilityAddress(address);
}
int PrototypeWorld::FindNearbyBuilding() const {
    int nearest=-1;float best=2.5f;
    for(size_t i=0;i<m_Buildings.size();++i) {
        const auto& b=m_Buildings[i];
        const float distance=hypotf(m_PlayerX-b.x-b.facingX,m_PlayerY-b.y-b.facingY);
        if(distance<best) {best=distance;nearest=int(i);}
    }
    return nearest;
}
std::string PrototypeWorld::FacilityName(const Facility& site) const
{
    // A readable exterior sign is independent of the player's technical knowledge.
    const DistrictDef& place=kDistricts[site.district];
    const auto& rule=WorldContent::kSiteBalance[site.type];
    static const char* brands[]={"한빛","새길","가온","미래","서림","동원","푸른","대성","삼우","나래","한결","정원"};
    const unsigned variant=WorldHash(m_WorldSeed^unsigned(site.district*701+site.number*37+site.type*109));
    if(site.type==77)
        return std::string(*place.city?place.city:place.province)+"청";
    if(site.type==78)
        return std::string(place.province)+"청";
    if(site.type==79)
        return std::string(place.province)+" "+rule.signBase;
    if(site.type==80 || site.type==139)
        return std::string(*place.city?place.city:place.province)+" "+place.stem+rule.signBase;
    std::string result=std::string(place.stem)+" "+brands[variant%12]+rule.signBase;
    if(site.type==0 || site.type==12 || site.type==70 || site.type==71)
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

void PrototypeWorld::InitializeExploration()
{
    m_Facilities.clear();
    // A 2,049 tile side represents roughly 8.2 km at four meters per tile. The named administrative
    // hierarchy is fixed; positions and streets are deterministic per seed.
    for(int city=0;city<10;++city)
    {
        const unsigned h=WorldHash(m_WorldSeed^unsigned(0x9e3779b9u+city*104729u));
        const int jitterX=int(h%45)-22;
        const int jitterY=int(WorldHash(h^0x8643u)%45)-22;
        m_Cities[city]={kCityBases[city][0]+jitterX,kCityBases[city][1]+jitterY,
            kCityBases[city][2],kCityFirstDistrict[city],kCityBases[city][3]};
    }
    m_StartCity=int(WorldHash(m_WorldSeed^0x5191u)%10);
    m_StartX=m_Cities[m_StartCity].x;
    m_StartY=m_Cities[m_StartCity].y;
    m_PlayerX=m_CameraX=float(m_StartX);
    m_PlayerY=m_CameraY=float(m_StartY);
    m_Residents.clear();
    m_Villages.clear();

    struct DistrictCenter { int x,y,streets; };
    std::array<DistrictCenter,29> centers;
    for(int city=0;city<10;++city)
    {
        const City& c=m_Cities[city];
        for(int local=0;local<c.districtCount;++local)
        {
            const int district=c.firstDistrict+local;
            const float angle=6.2831853f*float(local)/float(c.districtCount)+0.35f;
            const int offset=int(c.radius*0.39f);
            const int dx=int(cosf(angle)*offset),dy=int(sinf(angle)*offset);
            const int cx=c.x+dx,cy=c.y+dy;
            const int streets=c.radius>100?4:2;
            centers[district]={cx,cy,streets};

        }
    }
    const int homeDistrict=m_Cities[m_StartCity].firstDistrict;

    m_Terrain.resize(kSide*kSide);
    m_RailTiles.assign(kSide*kSide,0);
    m_ProtectedRoads.assign(kSide*kSide,0);
    m_RoadClasses.assign(kSide*kSide,0);
    m_RoadCorridors.clear();
    m_FacilityAccess.assign(kSide*kSide,0);
    m_FacilityCenters.assign(kSide*kSide,-1);
    m_FacilityFootprints.assign(kSide*kSide,false);
    for(int y=-kExtent;y<=kExtent;++y)
        for(int x=-kExtent;x<=kExtent;++x)
            m_Terrain[(y+kExtent)*kSide+x+kExtent]=GetBaseTerrain(x,y);

    auto stamp=[&](int x,int y,int width,bool rail,bool crossing)
    {
        if(std::abs(x)>=kExtent-width-1 || std::abs(y)>=kExtent-width-1) return;
        if(!crossing)
            for(int oy=-width;oy<=width;++oy) for(int ox=-width;ox<=width;++ox)
                if(GetBaseTerrain(x+ox,y+oy)==Terrain::Water) return;
        if(!rail && width>0) m_RoadCorridors.push_back({x,y,width,width*2});
        for(int dy=-width;dy<=width;++dy)
            for(int dx=-width;dx<=width;++dx)
            {
                const int cell=(y+dy+kExtent)*kSide+x+dx+kExtent;
                const Terrain existing=m_Terrain[cell];
                if(existing==Terrain::Water || existing==Terrain::Bridge)
                {
                    if(crossing) m_Terrain[cell]=Terrain::Bridge;
                }
                else m_Terrain[cell]=Terrain::Road;
                if(m_Terrain[cell]==Terrain::Road || m_Terrain[cell]==Terrain::Bridge) {
                    m_ProtectedRoads[cell]=1;
                    if(!rail) m_RoadClasses[cell]=(std::max)(int(m_RoadClasses[cell]),width);
                }
            }
        if(rail) m_RailTiles[(y+kExtent)*kSide+x+kExtent]=1;
    };
    auto route=[&](int ax,int ay,int bx,int by,int salt,int width,bool rail)
    {
        if(!rail) {
            // Continuous axis-aligned carriageways also enter city centres cleanly.
            // Choose the elbow with less open water before stamping the full width.
            auto waterCost=[&](bool horizontalFirst) {
                int cost=0;
                const int mx=horizontalFirst?bx:ax,my=horizontalFirst?ay:by;
                auto leg=[&](int x0,int y0,int x1,int y1) {
                    const int dx=x1>x0?1:x1<x0?-1:0,dy=y1>y0?1:y1<y0?-1:0;
                    for(int x=x0,y=y0;;x+=dx,y+=dy) {
                        if(GetBaseTerrain(x,y)==Terrain::Water) ++cost;
                        if(x==x1 && y==y1) break;
                    }
                };
                leg(ax,ay,mx,my);leg(mx,my,bx,by);return cost;
            };
            const bool horizontalFirst=waterCost(true)<=waterCost(false);
            const int mx=horizontalFirst?bx:ax,my=horizontalFirst?ay:by;
            auto leg=[&](int x0,int y0,int x1,int y1) {
                const int dx=x1>x0?1:x1<x0?-1:0,dy=y1>y0?1:y1<y0?-1:0;
                for(int x=x0,y=y0;;x+=dx,y+=dy) {
                    stamp(x,y,width,false,true);
                    if(x==x1 && y==y1) break;
                }
            };
            leg(ax,ay,mx,my);leg(mx,my,bx,by);return;
        }
        const int steps=(std::max)(std::abs(bx-ax),std::abs(by-ay))*2;
        const float bend=float(int(WorldHash(m_WorldSeed^unsigned(salt))%61)-30);
        const float len=hypotf(float(bx-ax),float(by-ay));
        const int bankA=ay>=RiverCenterAt(ax)?1:-1;
        const int bankB=by>=RiverCenterAt(bx)?1:-1;
        for(int step=0;step<=steps;++step)
        {
            const float t=float(step)/float(steps);
            const float curve=sinf(t*3.14159265f)*bend;
            const int x=int(roundf(ax+(bx-ax)*t-(by-ay)/len*curve));
            int y=int(roundf(ay+(by-ay)*t+(bx-ax)/len*curve));
            // A route whose ends share a riverbank follows that bank. It
            // must not make a pointless bridge spur into the water.
            if(bankA==bankB && x>-900 && x<850 &&
               (y-RiverCenterAt(x))*bankA<RiverHalfWidthAt(x)+2.f)
                y=int(roundf(RiverCenterAt(x)+bankA*(RiverHalfWidthAt(x)+2.f)));
            stamp(x,y,width,rail,true);
            m_ProtectedRoads[(y+kExtent)*kSide+x+kExtent]=1;
        }
    };
    // A redundant national road graph gives every city at least two exits.
    const int links[][2]={{0,1},{0,4},{0,5},{0,7},{1,2},{1,3},{2,3},
        {3,8},{8,7},{8,9},{7,9},{7,6},{6,4},{4,5},{5,7}};
    for(int i=0;i<int(sizeof(links)/sizeof(links[0]));++i)
    {
        const City& a=m_Cities[links[i][0]],&b=m_Cities[links[i][1]];
        route(a.x,a.y,b.x,b.y,1000+i,2,false);
    }
    // The capital and the three major cities retain a damaged rail spine.
    for(int major : {1,4,7})
    {
        const City& a=m_Cities[0],&b=m_Cities[major];
        route(a.x,a.y,b.x,b.y,3000+major,0,true);
    }
    for(int city=0;city<10;++city)
    {
        const City& c=m_Cities[city];
        stamp(c.x,c.y,3,false,true);
        for(int district=c.firstDistrict;district<c.firstDistrict+c.districtCount;++district)
        {
            const DistrictCenter& d=centers[district];
            route(c.x,c.y,d.x,d.y,5000+district,3,false);
            const int reach=d.streets*23+6;
            auto owns=[&](int x,int y) {
                int nearest=c.firstDistrict,best=INT_MAX;
                for(int candidate=c.firstDistrict;candidate<c.firstDistrict+c.districtCount;++candidate) {
                    const int dx=x-centers[candidate].x,dy=y-centers[candidate].y;
                    const int score=dx*dx+dy*dy;
                    if(score<best) {best=score;nearest=candidate;}
                }
                return nearest==district;
            };
            for(int row=-d.streets;row<=d.streets;++row)
                for(int x=d.x-reach;x<=d.x+reach;++x)
                    if(owns(x,d.y+row*23)) stamp(x,d.y+row*23,row==0?3:row%2==0?2:1,false,false);
            for(int col=-d.streets;col<=d.streets;++col)
                for(int y=d.y-reach;y<=d.y+reach;++y)
                    if(owns(d.x+col*23,y)) stamp(d.x+col*23,y,col==0?3:col%2==0?2:1,false,false);
        }
    }
    // Discard isolated street fragments cut off by water/territory boundaries.
    // Only the component reachable from the starting city is a valid street graph.
    {
        std::vector<unsigned char> reachable(kSide*kSide,0);
        std::queue<int> queue;
        const int start=(m_StartY+kExtent)*kSide+m_StartX+kExtent;
        reachable[start]=1;queue.push(start);
        const int offsets[]={1,-1,kSide,-kSide};
        while(!queue.empty()) {
            const int cell=queue.front();queue.pop();
            for(int offset:offsets) {
                const int next=cell+offset;
                if(next<0 || next>=kSide*kSide || reachable[next] ||
                   (m_Terrain[next]!=Terrain::Road && m_Terrain[next]!=Terrain::Bridge)) continue;
                reachable[next]=1;queue.push(next);
            }
        }
        for(int y=-kExtent+1;y<kExtent;++y) for(int x=-kExtent+1;x<kExtent;++x) {
            const int cell=(y+kExtent)*kSide+x+kExtent;
            if(reachable[cell] || !m_RoadClasses[cell]) continue;
            m_Terrain[cell]=GetBaseTerrain(x,y);
            m_ProtectedRoads[cell]=0;m_RoadClasses[cell]=0;
        }
        m_RoadCorridors.erase(std::remove_if(m_RoadCorridors.begin(),m_RoadCorridors.end(),
            [&](const RoadCorridor& road) {return !reachable[(road.y+kExtent)*kSide+road.x+kExtent];}),m_RoadCorridors.end());
    }
    // Join adjacent bridge lanes and close one-tile water holes in the deck.
    // The frozen geography remains available through GetBaseTerrain.
    for(int pass=0;pass<2;++pass)
    {
        std::vector<int> deckGaps;
        for(int y=-kExtent+4;y<kExtent-4;++y)
            for(int x=-kExtent+4;x<kExtent-4;++x)
            {
                const int cell=(y+kExtent)*kSide+x+kExtent;
                if(m_Terrain[cell]!=Terrain::Water) continue;
                const bool left=m_Terrain[cell-1]==Terrain::Bridge;
                const bool right=m_Terrain[cell+1]==Terrain::Bridge;
                const bool up=m_Terrain[cell-kSide]==Terrain::Bridge;
                const bool down=m_Terrain[cell+kSide]==Terrain::Bridge;
                if(int(left)+int(right)+int(up)+int(down)>=2)
                    deckGaps.push_back(cell);
            }
        for(int cell:deckGaps) {
            m_Terrain[cell]=Terrain::Bridge;
            const int cls=(std::max)((std::max)(int(m_RoadClasses[cell-1]),int(m_RoadClasses[cell+1])),
                (std::max)(int(m_RoadClasses[cell-kSide]),int(m_RoadClasses[cell+kSide])));
            m_RoadClasses[cell]=static_cast<unsigned char>(cls);
            if(cls>0) m_ProtectedRoads[cell]=1;
        }
    }
    // Parcel candidates are chosen only after geography, streets and crossings exist.
    std::vector<int> sampledCounts(WorldContent::kSiteTypeCount,0);
    auto eligible=[&](int type,int x,int y,int city)
    {
        const auto& rule=WorldContent::kSiteBalance[type];
        if(!(rule.cityMask&(1u<<city)) ||
           (rule.maxWorld>0 && sampledCounts[type]>=rule.maxWorld)) return false;
        const int startDx=x-m_StartX,startDy=y-m_StartY;
        if(rule.minStartDistance>0 &&
           startDx*startDx+startDy*startDy<rule.minStartDistance*rule.minStartDistance) return false;
        const City& home=m_Cities[city];
        const int dx=x-home.x,dy=y-home.y;
        switch(rule.affinity)
        {
        case WorldContent::CoastalSite:
            // Ports need a real shoreline within roughly 75 map tiles.
            return ((x<-735 && y>190 && GetBaseTerrain(x-65,y)==Terrain::Water) ||
                    (y>780 && (x<-290 || x>420) && GetBaseTerrain(x,y+75)==Terrain::Water));
        case WorldContent::RiverSite:
            return x>-900 && x<850 &&
                fabsf(float(y)-RiverCenterAt(x))<RiverHalfWidthAt(x)+75.f;
        case WorldContent::HighlandSite:
            return GetBaseTerrain(x+28,y)==Terrain::Mountain ||
                GetBaseTerrain(x-28,y)==Terrain::Mountain ||
                GetBaseTerrain(x,y+28)==Terrain::Mountain ||
                GetBaseTerrain(x,y-28)==Terrain::Mountain;
        case WorldContent::IndustrialSite:
            return dx*dx+dy*dy>(home.radius/3)*(home.radius/3);
        case WorldContent::UrbanCoreSite:
            return dx*dx+dy*dy<(home.radius*4/5)*(home.radius*4/5);
        default: return true;
        }
    };
    for(int city=0;city<10;++city)
    {
        const City& c=m_Cities[city];
        for(int local=0;local<c.districtCount;++local)
        {
            const int district=c.firstDistrict+local;
            const DistrictCenter& d=centers[district];
            const int cx=d.x,cy=d.y,streets=d.streets;
            int slot=0;
            for(int row=-streets;row<=streets;++row)
                for(int col=-streets;col<=streets;++col,++slot)
                {
                    const unsigned h=WorldHash(m_WorldSeed^unsigned(district*1009+slot*7919));
                    const int x=cx+col*23+10+int(h%3);
                    const int y=cy+row*23+10+int((h>>4)%3);
                    int type=0;
                    if(local==0 && slot<int(sizeof(kRequiredTypes)/sizeof(kRequiredTypes[0])))
                        type=kRequiredTypes[slot];
                    else
                    {
                        int total=0;
                        for(int candidate=0;candidate<int(WorldContent::kSiteTypeCount);++candidate)
                            if(eligible(candidate,x,y,city))
                                total+=WorldContent::kSiteBalance[candidate].weight;
                        if(total>0)
                        {
                            int roll=int(WorldHash(h^0x15eau)%unsigned(total));
                            for(int candidate=0;candidate<int(WorldContent::kSiteTypeCount);++candidate)
                                if(eligible(candidate,x,y,city))
                                {
                                    roll-=WorldContent::kSiteBalance[candidate].weight;
                                    if(roll<0) {type=candidate;break;}
                                }
                        }
                    }
                    ++sampledCounts[type];
                    const int number=2*(slot+1)+(row>=0?1:0);
                    m_Facilities.push_back({x,y,district,number,type});
                    Facility& generated=m_Facilities.back();
                    const unsigned evidence=WorldHash(m_WorldSeed^unsigned(x*73856093u)^unsigned(y*19349663u)^unsigned(type*83492791u));
                    const unsigned signRoll=evidence%100;
                    generated.signCondition=signRoll<WorldContent::kReadableSignPercent?SignCondition::Readable:
                        signRoll<WorldContent::kReadableSignPercent+WorldContent::kDamagedSignPercent?SignCondition::Damaged:SignCondition::Missing;
                    generated.exteriorClues=WorldHash(evidence^0xa61c9u)%100<WorldContent::kExteriorCluePercent;
                }
        }
    }
    // Resolve parcel collisions before stamping entrances or footprints.
    std::vector<Facility> accessible;
    std::vector<unsigned char> occupied(kSide*kSide,0);
    accessible.reserve(m_Facilities.size()+30);
    auto fits=[&](int x,int y,int type)
    {
        const int radius=WorldContent::FacilityParcelRadius(type)+1;
        if(std::abs(x)>=kExtent-radius-1 || std::abs(y)>=kExtent-radius-1) return false;
        for(int dy=-radius;dy<=radius;++dy) for(int dx=-radius;dx<=radius;++dx)
        {
            const int cell=(y+dy+kExtent)*kSide+x+dx+kExtent;
            const Terrain natural=GetBaseTerrain(x+dx,y+dy);
            if(occupied[cell] || m_ProtectedRoads[cell] ||
               natural==Terrain::Water || natural==Terrain::Mountain ||
               (x+dx>-900 && x+dx<850 &&
                fabsf(float(y+dy)-RiverCenterAt(x+dx))<RiverHalfWidthAt(x+dx)+3.f) ||
               m_Terrain[cell]==Terrain::Bridge ||
               (std::abs(dx)<=1 && std::abs(dy)<=1 && m_Terrain[cell]==Terrain::Road)) return false;
        }
        return true;
    };
    auto place=[&](const Facility& site)
    {
        accessible.push_back(site);
        const int radius=WorldContent::FacilityParcelRadius(site.type)+1;
        for(int dy=-radius;dy<=radius;++dy) for(int dx=-radius;dx<=radius;++dx)
            occupied[(site.y+dy+kExtent)*kSide+site.x+dx+kExtent]=1;
    };
    // Reserve the starting home before weighted facilities fill nearby lots.
    bool homeReserved=false;
    for(int radius=8;radius<=40 && !homeReserved;++radius)
        for(int dy=-radius;dy<=radius && !homeReserved;++dy)
            for(int dx=-radius;dx<=radius && !homeReserved;++dx) {
                if(std::abs(dx)!=radius && std::abs(dy)!=radius) continue;
                const int x=m_StartX+dx,y=m_StartY+dy;
                if(fits(x,y,20)) {place({x,y,homeDistrict,801,20});homeReserved=true;}
            }
    for(const Facility& site:m_Facilities)
        if(fits(site.x,site.y,site.type)) place(site);

    // Missing minimum functions are repaired in the same city, not by
    // regenerating the entire world or by revealing their map positions.
    for(int city=0;city<10;++city)
    {
        const City& c=m_Cities[city];
        const DistrictCenter& d=centers[c.firstDistrict];
        for(int type:kRequiredTypes)
        {
            bool found=false;
            for(const Facility& site:accessible)
                if(site.type==type && site.district>=c.firstDistrict &&
                   site.district<c.firstDistrict+c.districtCount) {found=true;break;}
            if(found) continue;
            for(int row=-d.streets;row<=d.streets && !found;++row)
                for(int col=-d.streets;col<=d.streets && !found;++col)
                {
                    const int x=d.x+col*23+11,y=d.y+row*23+11;
                    if(!fits(x,y,type)) continue;
                    place({x,y,c.firstDistrict,1000+type*2,type});
                    found=true;
                }
            if(!found)
                for(Facility& site:accessible)
                {
                    if(site.district<c.firstDistrict ||
                       site.district>=c.firstDistrict+c.districtCount) continue;
                    bool essential=false;
                    for(int required:kRequiredTypes)
                        if(site.type==required) essential=true;
                    if(essential || site.type==20 || (site.type>=60 && site.type<70) || WorldContent::FacilityParcelRadius(type)>WorldContent::FacilityParcelRadius(site.type)) continue;
                    site.type=type;
                    found=true;
                    break;
                }
        }
    }
    // A coastal world needs at least one working waterfront parcel, but
    // large ports and shipyards remain optional landmarks.
    bool hasWaterfront=false;
    for(const Facility& site:accessible)
        if(WorldContent::kSiteBalance[site.type].affinity==WorldContent::CoastalSite)
            {hasWaterfront=true;break;}
    if(!hasWaterfront)
    {
        std::vector<int> spareCounts(WorldContent::kSiteTypeCount,0);
        for(const Facility& site:accessible) ++spareCounts[site.type];
        int best=-1;
        unsigned bestScore=~0u;
        for(int index=0;index<int(accessible.size());++index)
        {
            const Facility& site=accessible[index];
            bool required=false;
            for(int type:kRequiredTypes) if(site.type==type) required=true;
            if(required || (site.type>=60 && site.type<70) ||
               spareCounts[site.type]<=1 || WorldContent::FacilityParcelRadius(93)>WorldContent::FacilityParcelRadius(site.type) ||
               WorldContent::kSiteBalance[site.type].maxWorld>0) continue;
            const int city=kDistricts[site.district].cityIndex;
            if(!eligible(93,site.x,site.y,city)) continue;
            const unsigned score=WorldHash(m_WorldSeed^unsigned(index*419+93));
            if(score<bestScore) {bestScore=score;best=index;}
        }
        if(best>=0) accessible[best].type=93; // small fishing harbor

    }
    auto starter=[&](int type,int number,int maxRadius)
    {
        for(const Facility& site:accessible)
            if(site.type==type && site.district==homeDistrict &&
               std::abs(site.x-m_StartX)<=maxRadius && std::abs(site.y-m_StartY)<=maxRadius) return;
        for(int radius=8;radius<=maxRadius;radius+=4)
            for(int dy=-radius;dy<=radius;++dy)
                for(int dx=-radius;dx<=radius;++dx)
                {
                    if(std::abs(dx)!=radius && std::abs(dy)!=radius) continue;
                    const int x=m_StartX+dx,y=m_StartY+dy;
                    if(!fits(x,y,type)) continue;
                    place({x,y,homeDistrict,number,type});
                    return;
                }
        // Reuse an existing compatible parcel if all nearby lots are occupied.
        for(Facility& site:accessible) {
            if(site.district!=homeDistrict || std::abs(site.x-m_StartX)>maxRadius ||
               std::abs(site.y-m_StartY)>maxRadius ||
               WorldContent::FacilityParcelRadius(site.type)<WorldContent::FacilityParcelRadius(type)) continue;
            bool essential=false;
            for(int required:kRequiredTypes) if(site.type==required) essential=true;
            if(essential || site.type==20 || (site.type>=60 && site.type<70)) continue;
            site.type=type; return;
        }
    };
    starter(20,801,40);
    for(int type=60;type<70;++type)
        starter(type,821+(type-60)*2,54);
    // Every city has a small inhabited core. These are ordinary addressable
    // facilities, placed before the entrance/road pass below.
    for(int city=0;city<10;++city) {
        const City& c=m_Cities[city];
        int hubX=c.x,hubY=c.y;
        float closest=1e30f;
        for(const Facility& site:accessible) if(site.type==23 &&
            site.district>=c.firstDistrict && site.district<c.firstDistrict+c.districtCount) {
            const float dx=float(site.x-c.x),dy=float(site.y-c.y);
            if(dx*dx+dy*dy<closest) {closest=dx*dx+dy*dy;hubX=site.x;hubY=site.y;}
        }
        if(closest>32.f*32.f) {
            bool placed=false;
            for(int radius=12;radius<=76 && !placed;radius+=4)
                for(int dy=-radius;dy<=radius && !placed;dy+=2)
                    for(int dx=-radius;dx<=radius && !placed;dx+=2) {
                        if(abs(dx)!=radius && abs(dy)!=radius) continue;
                        const int x=c.x+dx,y=c.y+dy;
                        if(fits(x,y,23)) {place({x,y,c.firstDistrict,900+city*10+3,23});hubX=x;hubY=y;placed=true;}
                    }
        }
        for(int type=21;type<=22;++type) {
            bool found=false;
            for(const Facility& site:accessible)
                if(site.type==type && site.district>=c.firstDistrict &&
                   site.district<c.firstDistrict+c.districtCount &&
                   abs(site.x-hubX)<=32 && abs(site.y-hubY)<=32) {found=true;break;}
            if(found) continue;
            for(int radius=12;radius<=76 && !found;radius+=4)
                for(int dy=-radius;dy<=radius && !found;dy+=2)
                    for(int dx=-radius;dx<=radius && !found;dx+=2) {
                        if(abs(dx)!=radius && abs(dy)!=radius) continue;
                        const int x=hubX+dx,y=hubY+dy;
                        if(fits(x,y,type)) {place({x,y,c.firstDistrict,900+city*10+type-20,type});found=true;}
                    }
        }
    }
    m_Facilities.swap(accessible);

    // Trace each entrance to the connected street graph around all reserved
    // footprints. A nearest-road shortcut can lead to an isolated alley.
    std::vector<unsigned char> blocked(kSide*kSide,0);
    for(const Facility& site:m_Facilities)
        for(int dy=-WorldContent::FacilityParcelRadius(site.type);dy<=WorldContent::FacilityParcelRadius(site.type);++dy) for(int dx=-WorldContent::FacilityParcelRadius(site.type);dx<=WorldContent::FacilityParcelRadius(site.type);++dx)
            blocked[(site.y+dy+kExtent)*kSide+site.x+dx+kExtent]=1;
    std::vector<unsigned char> connected(kSide*kSide,0);
    std::queue<int> network;
    const int origin=(m_StartY+kExtent)*kSide+m_StartX+kExtent;
    connected[origin]=1; network.push(origin);
    const int steps[4]={1,-1,kSide,-kSide};
    while(!network.empty())
    {
        const int cell=network.front(); network.pop();
        for(int step:steps)
        {
            const int next=cell+step;
            if(next<0 || next>=kSide*kSide || connected[next] ||
               (m_Terrain[next]!=Terrain::Road && m_Terrain[next]!=Terrain::Bridge && !m_FacilityAccess[next])) continue;
            connected[next]=1; network.push(next);
        }
    }
    const int radius=192, width=radius*2+1;
    for(const Facility& site:m_Facilities)
    {
        const int doorX=site.x,doorY=site.y-WorldContent::FacilityParcelRadius(site.type)-1;
        std::vector<int> parent(width*width,-1);
        const int start=radius*width+radius;
        auto findEntrance=[&](bool allowWater)
        {
            std::fill(parent.begin(),parent.end(),-1);
            std::queue<int> search;
            parent[start]=start; search.push(start);
            while(!search.empty())
            {
                const int local=search.front(); search.pop();
                const int lx=local%width,ly=local/width;
                const int x=doorX+lx-radius,y=doorY+ly-radius;
                const int cell=(y+kExtent)*kSide+x+kExtent;
                if(connected[cell]) return local;
                const int offsets[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
                for(const auto& offset:offsets)
                {
                    const int nx=lx+offset[0],ny=ly+offset[1];
                    if(nx<0 || nx>=width || ny<0 || ny>=width) continue;
                    const int next=ny*width+nx;
                    if(parent[next]>=0) continue;
                    const int gx=doorX+nx-radius,gy=doorY+ny-radius;
                    if(std::abs(gx)>=kExtent-3 || std::abs(gy)>=kExtent-3) continue;
                    const int global=(gy+kExtent)*kSide+gx+kExtent;
                    if(blocked[global] || (!allowWater && m_Terrain[global]==Terrain::Mountain) ||
                       (!allowWater && (m_Terrain[global]==Terrain::Water ||
                        IsRiverWater(float(gx)-0.50f,float(gy)-0.50f) ||
                        IsRiverWater(float(gx)+0.50f,float(gy)-0.50f) ||
                        IsRiverWater(float(gx)-0.50f,float(gy)+0.50f) ||
                        IsRiverWater(float(gx)+0.50f,float(gy)+0.50f)))) continue;
                    parent[next]=local; search.push(next);
                }
            }
            return -1;
        };
        int goal=findEntrance(false);
        if(goal<0) goal=findEntrance(true);
        if(goal<0) { std::cerr<<"No entrance route: seed "<<m_WorldSeed<<" at "<<site.x<<","<<site.y<<" type "<<site.type<<"\n"; continue; }
        for(int local=goal;local!=start;local=parent[local])
        {
            const int x=doorX+local%width-radius,y=doorY+local/width-radius;
            const int cell=(y+kExtent)*kSide+x+kExtent;
            m_FacilityAccess[cell]=1;
            if(m_Terrain[cell]!=Terrain::Road && m_Terrain[cell]!=Terrain::Bridge &&
               (m_Terrain[cell]==Terrain::Water ||
                IsRiverWater(float(x)-0.50f,float(y)-0.50f) ||
                IsRiverWater(float(x)+0.50f,float(y)-0.50f) ||
                IsRiverWater(float(x)-0.50f,float(y)+0.50f) ||
                IsRiverWater(float(x)+0.50f,float(y)+0.50f))) {
                m_Terrain[cell]=Terrain::Bridge;m_ProtectedRoads[cell]=1;
            }
            connected[cell]=1; network.push(cell);
        }
        m_FacilityAccess[(doorY+kExtent)*kSide+doorX+kExtent]=1;
        connected[(doorY+kExtent)*kSide+doorX+kExtent]=1;
        // Newly cut access roads and bridges become part of the route graph
        // before the next parcel is attached.
        while(!network.empty())
        {
            const int cell=network.front(); network.pop();
            for(int step:steps)
            {
                const int next=cell+step;
                if(next<0 || next>=kSide*kSide || connected[next] ||
                   (m_Terrain[next]!=Terrain::Road && m_Terrain[next]!=Terrain::Bridge && !m_FacilityAccess[next])) continue;
                connected[next]=1; network.push(next);
            }
        }
    }
    for(size_t i=0;i<m_Facilities.size();++i)
    {
        const Facility& site=m_Facilities[i];
        m_FacilityCenters[(site.y+kExtent)*kSide+site.x+kExtent]=int(i);
        for(int dy=-WorldContent::FacilityParcelRadius(site.type);dy<=WorldContent::FacilityParcelRadius(site.type);++dy) for(int dx=-WorldContent::FacilityParcelRadius(site.type);dx<=WorldContent::FacilityParcelRadius(site.type);++dx)
        {
            const int cell=(site.y+dy+kExtent)*kSide+site.x+dx+kExtent;
            m_Terrain[cell]=Terrain::Ruin;
            m_FacilityFootprints[cell]=true;
        }
    }
    // General buildings become fixed parcels after roads, bridge decks,
    // facility access routes and reserved facility footprints are final.
    m_Buildings.clear();
    m_BuildingCenters.assign(kSide*kSide,-1);
    m_BuildingFootprints.assign(kSide*kSide,0);
    m_BuildingAccess.assign(kSide*kSide,0);
    m_UrbanZones.assign(kSide*kSide,255);
    std::vector<BuildingParcel> candidates;
    for(int cityIndex=0;cityIndex<int(m_Cities.size());++cityIndex)
    {
        const City& city=m_Cities[cityIndex];
        for(int y=city.y-city.radius;y<=city.y+city.radius;++y)
            for(int x=city.x-city.radius;x<=city.x+city.radius;++x)
            {
                if(std::abs(x)>=kExtent-5 || std::abs(y)>=kExtent-5 ||
                   GetTerrain(x,y)!=Terrain::Ruin) continue;
                const float prominence=Noise(x,y,390);
                if(prominence<0.55f) continue;
                bool landmark=true;
                for(int oy=-1;oy<=1 && landmark;++oy)
                    for(int ox=-1;ox<=1;++ox)
                        if((ox!=0 || oy!=0) &&
                           Noise(x+ox,y+oy,390)>prominence)
                        {landmark=false;break;}
                if(!landmark) continue;
                int facingX=0,facingY=0,distance=0;
                if(!FindBuildingFrontage(x,y,&facingX,&facingY,&distance))
                    continue;
                int localDistrict=0,bestDistance=INT_MAX;
                for(int local=0;local<city.districtCount;++local)
                {
                    const DistrictCenter& district=
                        centers[city.firstDistrict+local];
                    const int dx=x-district.x,dy=y-district.y;
                    const int score=dx*dx+dy*dy;
                    if(score<bestDistance)
                        {bestDistance=score;localDistrict=local;}
                }
                // 0 residential, 1 commercial, 2 industrial, 3 riverfront.
                const float riverOffset=fabsf(float(y)-RiverCenterAt(x))-
                    RiverHalfWidthAt(x);
                const int zone=x>-900 && x<850 && riverOffset<22.f?
                    3:localDistrict==0 || localDistrict%4==1?
                    1:localDistrict%4==2?2:0;
                const float choice=Noise(x,y,96);
                int appearance=0;
                if(zone==0) appearance=choice<0.48f?7:
                    choice<0.72f?0:choice<0.88f?3:4;
                else if(zone==1) appearance=choice<0.53f?8:
                    choice<0.73f?4:choice<0.88f?2:5;
                else if(zone==2) appearance=choice<0.18f?1:
                    choice<0.30f?6:choice<0.40f?5:
                    choice<0.56f?9:choice<0.72f?10:
                    choice<0.86f?11:12;
                else appearance=choice<0.43f?7:
                    choice<0.69f?3:choice<0.85f?8:2;
                const int damage=(std::min)(2,int(Noise(x,y,97)*3.f));
                BuildingParcel parcel={x,y,facingX,facingY,distance,appearance,zone,damage};
                parcel.district=city.firstDistrict+localDistrict;
                candidates.push_back(parcel);
            }
    }
    std::sort(candidates.begin(),candidates.end(),
        [&](const BuildingParcel& a,const BuildingParcel& b)
        {
            const float scoreA=Noise(a.x,a.y,390);
            const float scoreB=Noise(b.x,b.y,390);
            if(scoreA!=scoreB) return scoreA>scoreB;
            return a.y!=b.y?a.y<b.y:a.x<b.x;
        });
    std::vector<unsigned char> reserved(kSide*kSide,0);
    for(const BuildingParcel& parcel:candidates)
    {
        bool clear=true;
        const int spacing=parcel.zone==2 || parcel.zone==3?2:1;
        for(int oy=-spacing;oy<=spacing && clear;++oy)
            for(int ox=-spacing;ox<=spacing;++ox)
                if(reserved[(parcel.y+oy+kExtent)*kSide+
                    parcel.x+ox+kExtent] || m_FacilityAccess[(parcel.y+oy+kExtent)*kSide+parcel.x+ox+kExtent] || m_ProtectedRoads[(parcel.y+oy+kExtent)*kSide+parcel.x+ox+kExtent]) {clear=false;break;}
        for(int step=1;step<parcel.roadDistance && clear;++step)
            if(reserved[(parcel.y+parcel.facingY*step+kExtent)*kSide+
                parcel.x+parcel.facingX*step+kExtent]) clear=false;
        if(!clear) continue;
        const int center=(parcel.y+kExtent)*kSide+parcel.x+kExtent;
        m_BuildingCenters[center]=int(m_Buildings.size());
        m_Buildings.push_back(parcel);
        m_Buildings.back().number=10001+int(m_Buildings.size()-1)*2;
        for(int oy=-1;oy<=1;++oy)
            for(int ox=-1;ox<=1;++ox)
            {
                const int cell=(parcel.y+oy+kExtent)*kSide+
                    parcel.x+ox+kExtent;
                reserved[cell]=1;
                if(ox!=parcel.facingX || oy!=parcel.facingY)
                    m_BuildingFootprints[cell]=1;
            }
        for(int step=1;step<parcel.roadDistance;++step)
        {
            const int cell=(parcel.y+parcel.facingY*step+kExtent)*kSide+
                parcel.x+parcel.facingX*step+kExtent;
            reserved[cell]=1;
            m_BuildingFootprints[cell]=0;
            m_BuildingAccess[cell]=1;
        }
        for(int oy=-4;oy<=4;++oy)
            for(int ox=-4;ox<=4;++ox)
            {
                const int cell=(parcel.y+oy+kExtent)*kSide+
                    parcel.x+ox+kExtent;
                if(m_UrbanZones[cell]==255)
                    m_UrbanZones[cell]=static_cast<unsigned char>(parcel.zone);
            }
        m_UrbanZones[center]=static_cast<unsigned char>(parcel.zone);
    }
    // Pedestrian paving is generated from the completed streets and parcels.
    // It never crosses building/facility footprints or the river.
    m_SidewalkTiles.assign(kSide*kSide,0);
    m_CrosswalkTiles.assign(kSide*kSide,0);
    const int dirX[]={1,-1,0,0},dirY[]={0,0,1,-1};
    for(const City& city:m_Cities)
        for(int y=city.y-city.radius-4;y<=city.y+city.radius+4;++y)
            for(int x=city.x-city.radius-4;x<=city.x+city.radius+4;++x)
            {
                if(std::abs(x)>=kExtent-3 || std::abs(y)>=kExtent-3)
                    continue;
                const int cell=(y+kExtent)*kSide+x+kExtent;
                const Terrain ground=m_Terrain[cell];
                int roadNeighbors=0;
                for(int direction=0;direction<4;++direction)
                {
                    const Terrain adjacent=GetTerrain(x+dirX[direction],
                        y+dirY[direction]);
                    if(adjacent==Terrain::Road ||
                       adjacent==Terrain::Bridge) ++roadNeighbors;
                }
                if(ground!=Terrain::Road && roadNeighbors>0 &&
                    (ground==Terrain::Ruin || ground==Terrain::Rubble ||
                     ground==Terrain::Field) &&
                    !m_BuildingFootprints[cell] &&
                    !m_FacilityFootprints[cell] &&
                    !IsRiverWater(float(x),float(y)))
                    m_SidewalkTiles[cell]=1;
            }
    // Derive paint from the final asphalt footprint, including merged streets.
    // The canonical centre is the lower of the two middle cells for even widths.
    m_RoadPaintSegments.clear();
    auto asphalt=[&](int x,int y) {
        return abs(x)<kExtent && abs(y)<kExtent &&
            (GetTerrain(x,y)==Terrain::Road || GetTerrain(x,y)==Terrain::Bridge) &&
            m_RoadClasses[(y+kExtent)*kSide+x+kExtent]>0;
    };
    auto run=[&](int x,int y,int dx,int dy) {
        int length=0;
        while(length<16 && asphalt(x+dx*(length+1),y+dy*(length+1))) ++length;
        return length;
    };
    for(int y=-kExtent+17;y<kExtent-17;++y)
        for(int x=-kExtent+17;x<kExtent-17;++x) {
            const int cell=(y+kExtent)*kSide+x+kExtent;
            if(!asphalt(x,y) || !m_RoadClasses[cell]) continue;
            const int left=run(x,y,-1,0),right=run(x,y,1,0);
            const int back=run(x,y,0,-1),front=run(x,y,0,1);
            const int widthX=left+right+1,widthY=back+front+1;
            const bool alongX=widthY>=3 && widthY<=11 && widthX>widthY+2;
            const bool alongY=widthX>=3 && widthX<=11 && widthY>widthX+2;
            if(alongX==alongY) continue;
            const int negative=alongX?back:left,positive=alongX?front:right;
            if(positive<negative || positive-negative>1) continue;
            const float shift=float(positive-negative)*0.5f;
            const float sx=float(x)+(alongX?0.f:shift);
            const float sy=float(y)+(alongX?shift:0.f);
            const float half=float(negative+positive+1)*0.5f;
            bool nearJunction=false;int crossing=0;
            for(int direction : {-1,1}) {
                for(int step=1;step<=4;++step) {
                    const int tx=x+(alongX?direction*step:0);
                    const int ty=y+(alongX?0:direction*step);
                    if(!asphalt(tx,ty)) break;
                    const int lo=run(tx,ty,alongX?0:-1,alongX?-1:0);
                    const int hi=run(tx,ty,alongX?0:1,alongX?1:0);
                    // A junction extends well beyond BOTH carriageway edges.
                    if(lo>negative+2 || hi>positive+2) {
                        if(step<=1) nearJunction=true;
                        if(step==2) crossing=direction;
                        break;
                    }
                }
            }
            // Verify a full 4-m crossing rectangle and a stable road cross-section.
            if(crossing) {
                const int ax=x+(alongX?1:0),ay=y+(alongX?0:1);
                const int bx=x-(alongX?1:0),by=y-(alongX?0:1);
                if(run(ax,ay,alongX?0:-1,alongX?-1:0)!=negative ||
                   run(ax,ay,alongX?0:1,alongX?1:0)!=positive ||
                   run(bx,by,alongX?0:-1,alongX?-1:0)!=negative ||
                   run(bx,by,alongX?0:1,alongX?1:0)!=positive) crossing=0;
            }
            if(GetTerrain(x,y)==Terrain::Bridge) crossing=0;
            m_RoadPaintSegments.push_back({sx,sy,half,alongX,nearJunction,crossing});
            if(crossing) m_CrosswalkTiles[cell]=1;
        }
    // Continue dashed lane guidance through measured T and four-arm junctions.
    {
        std::vector<int> xPaint(kSide*kSide,-1),yPaint(kSide*kSide,-1);
        for(size_t i=0;i<m_RoadPaintSegments.size();++i) {
            const auto& road=m_RoadPaintSegments[i];
            if(road.x!=floorf(road.x) || road.y!=floorf(road.y)) continue;
            const int cell=(int(road.y)+kExtent)*kSide+int(road.x)+kExtent;
            (road.alongX?xPaint:yPaint)[cell]=int(i);
        }
        std::vector<unsigned char> done(kSide*kSide,0);
        for(const RoadCorridor& corridor:m_RoadCorridors) {
            const int x=corridor.x,y=corridor.y,cell=(y+kExtent)*kSide+x+kExtent;
            if(done[cell] || !asphalt(x,y)) continue;done[cell]=1;
            auto arm=[&](int dx,int dy) {
                for(int step=2;step<=16;++step) {
                    const int ax=x+dx*step,ay=y+dy*step;
                    if(abs(ax)>=kExtent-1 || abs(ay)>=kExtent-1 || !asphalt(ax,ay)) return -1;
                    const int index=(ay+kExtent)*kSide+ax+kExtent;
                    const int paint=(dx?xPaint:yPaint)[index];
                    if(paint>=0) return paint;
                }
                return -1;
            };
            const int left=arm(-1,0),right=arm(1,0),back=arm(0,-1),front=arm(0,1);
            const bool horizontalThrough=left>=0 && right>=0;
            const bool verticalThrough=back>=0 && front>=0;
            const int arms=int(left>=0)+int(right>=0)+int(back>=0)+int(front>=0);
            if(arms<3 || (!horizontalThrough && !verticalThrough)) continue;
            auto armWidth=[&](int a,int b) {
                if(a<0) return m_RoadPaintSegments[b].halfWidth;
                if(b<0) return m_RoadPaintSegments[a].halfWidth;
                return (std::min)(m_RoadPaintSegments[a].halfWidth,m_RoadPaintSegments[b].halfWidth);
            };
            const float halfX=armWidth(back,front),halfY=armWidth(left,right);
            for(int direction=0;direction<2;++direction) {
                if(direction==0 && !horizontalThrough) continue;
                if(direction==1 && !verticalThrough) continue;
                const float reach=direction?halfY:halfX;
                const float width=direction?halfX:halfY;
                for(int step=-int(ceilf(reach));step<=int(ceilf(reach));++step) {
                    if(abs(float(step))+0.5f>reach) continue;
                    if(!asphalt(x+(direction?0:step),y+(direction?step:0))) continue;
                    m_RoadPaintSegments.push_back({float(x)+(direction?0.f:float(step)),
                        float(y)+(direction?float(step):0.f),width,!direction,false,0,true});
                }
            }
        }
    }
    m_StreetPropTiles.assign(kSide*kSide,0);
    for(int y=-kExtent+3;y<=kExtent-3;++y)
        for(int x=-kExtent+3;x<=kExtent-3;++x)
        {
            const int cell=(y+kExtent)*kSide+x+kExtent;
            if(m_Terrain[cell]==Terrain::Rubble &&
               StreetPropAt(x,y,nullptr))
                m_StreetPropTiles[cell]=1;
        }
    // Convert connected water crossings into continuous deck bands.
    // The terrain tiles remain authoritative for navigation; spans are the
    // visual surface and railing path, including smoothed diagonal edges.
    m_BridgeRunTiles.assign(kSide*kSide,0);
    m_BridgeSpans.clear();
    std::vector<unsigned char> bridgeVisited(kSide*kSide,0);
    const int neighbor[]={1,-1,kSide,-kSide};
    for(int y=-kExtent+3;y<=kExtent-3;++y)
        for(int x=-kExtent+3;x<=kExtent-3;++x)
        {
            const int origin=(y+kExtent)*kSide+x+kExtent;
            if(bridgeVisited[origin] ||
               m_Terrain[origin]!=Terrain::Bridge ||
               GetBaseTerrain(x,y)!=Terrain::Water) continue;
            std::vector<int> component;
            component.push_back(origin);
            bridgeVisited[origin]=1;
            for(size_t head=0;head<component.size();++head)
                for(int offset:neighbor)
                {
                    const int next=component[head]+offset;
                    if(bridgeVisited[next] ||
                       m_Terrain[next]!=Terrain::Bridge) continue;
                    const int nx=next%kSide-kExtent;
                    const int ny=next/kSide-kExtent;
                    if(GetBaseTerrain(nx,ny)!=Terrain::Water) continue;
                    bridgeVisited[next]=1;
                    component.push_back(next);
                }
            if(component.size()<5) continue;
            int minX=kExtent,maxX=-kExtent,minY=kExtent,maxY=-kExtent;
            for(int cell:component)
            {
                const int px=cell%kSide-kExtent,py=cell/kSide-kExtent;
                minX=(std::min)(minX,px);maxX=(std::max)(maxX,px);
                minY=(std::min)(minY,py);maxY=(std::max)(maxY,py);
            }
            const bool alongX=maxX-minX>=maxY-minY;
            const int first=alongX?minX:minY;
            const int last=alongX?maxX:maxY;
            if(first==last) continue;
            const int count=last-first+1;
            std::vector<float> low(count,10000.f),high(count,-10000.f);
            for(int cell:component)
            {
                const int px=cell%kSide-kExtent,py=cell/kSide-kExtent;
                const int index=(alongX?px:py)-first;
                const float lateral=float(alongX?py:px);
                low[index]=(std::min)(low[index],lateral-0.5f);
                high[index]=(std::max)(high[index],lateral+0.5f);
                m_BridgeRunTiles[cell]=1;
            }
            for(int index=0;index<count;++index)
            {
                // A four-connected component cannot skip an axis column.
                const float lowerA=index==0?low[index]:
                    (low[index-1]+low[index])*0.5f-0.30f;
                const float upperA=index==0?high[index]:
                    (high[index-1]+high[index])*0.5f+0.30f;
                const float lowerB=index==count-1?low[index]:
                    (low[index]+low[index+1])*0.5f-0.30f;
                const float upperB=index==count-1?high[index]:
                    (high[index]+high[index+1])*0.5f+0.30f;
                const float axisA=float(first+index)-0.5f;
                const float axisB=float(first+index)+0.5f;
                BridgeSpan span={};
                if(alongX)
                {
                    const float points[]={axisB,upperB,axisB,lowerB,
                        axisA,lowerA,axisA,upperA};
                    std::copy(points,points+8,span.corners);
                }
                else
                {
                    const float points[]={upperB,axisB,lowerB,axisB,
                        lowerA,axisA,upperA,axisA};
                    std::copy(points,points+8,span.corners);
                }
                span.approach=index==0 || index==count-1;
                m_BridgeSpans.push_back(span);
            }
        }
    // Attach people to the actual shared facilities after terrain and access
    // paths have been finalized. Each resident owns an independent goal/state.
    for(int city=0;city<10;++city) {
        Village village; village.city=city;
        float best=1e30f;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const Facility& site=m_Facilities[i];
            if(site.district<m_Cities[city].firstDistrict ||
               site.district>=m_Cities[city].firstDistrict+m_Cities[city].districtCount) continue;
            const float dx=float(site.x-m_Cities[city].x),dy=float(site.y-m_Cities[city].y);
            const float distance=dx*dx+dy*dy;
            if(site.type==23 && distance<best) {
                best=distance;village.square=i;village.hubX=site.x;village.hubY=site.y;
            }
        }
        if(village.square<0) {village.hubX=m_Cities[city].x;village.hubY=m_Cities[city].y;}
        best=1e30f;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const Facility& site=m_Facilities[i];
            if(site.district<m_Cities[city].firstDistrict ||
               site.district>=m_Cities[city].firstDistrict+m_Cities[city].districtCount) continue;
            const float dx=float(site.x-village.hubX),dy=float(site.y-village.hubY);
            const float distance=dx*dx+dy*dy;
            if(site.type==21 && distance<best) {best=distance;village.storage=i;}
        }
        best=1e30f;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const Facility& site=m_Facilities[i];
            if(site.district<m_Cities[city].firstDistrict ||
               site.district>=m_Cities[city].firstDistrict+m_Cities[city].districtCount) continue;
            const float dx=float(site.x-village.hubX),dy=float(site.y-village.hubY);
            const float distance=dx*dx+dy*dy;
            if(site.type==22 && distance<best) {best=distance;village.kitchen=i;}
        }
        m_Villages.push_back(village);
        for(int role=0;role<3;++role) {
            ResidentNpc resident={};
            resident.village=city;resident.role=role;
            resident.isLegacy=city==m_StartCity && role==2;
            resident.relationship=role==0?8:(role==1?0:-8);
            resident.personalKnowledge=role==2?1:0;
            const int hx=city==m_StartCity?m_StartX:village.hubX;
            const int hy=city==m_StartCity?m_StartY:village.hubY;
            bool placed=false;
            for(int radius=2;radius<=16 && !placed;++radius)
                for(int dy=-radius;dy<=radius && !placed;++dy)
                    for(int dx=-radius;dx<=radius && !placed;++dx) {
                        if(abs(dx)!=radius && abs(dy)!=radius) continue;
                        const int x=hx+dx,y=hy+dy;
                        bool occupiedByResident=false;
                        for(const ResidentNpc& other:m_Residents)
                            if(other.village==city && hypotf(other.worldX-float(x),other.worldY-float(y))<2.1f)
                                {occupiedByResident=true;break;}
                        if(!occupiedByResident && CanWalk(float(x),float(y))) {
                            resident.worldX=float(x);resident.worldY=float(y);
                            resident.goalX=resident.worldX;resident.goalY=resident.worldY;
                            placed=true;
                        }
                    }
            if(placed) m_Residents.push_back(resident);
        }
    }
    std::stable_partition(m_Residents.begin(),m_Residents.end(),[&](const ResidentNpc& npc) {
        return npc.village==m_StartCity;
    });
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
	const int px=int(std::floor(m_PlayerX)),py=int(std::floor(m_PlayerY));
	for(int y=py-22;y<=py+22;++y) for(int x=px-22;x<=px+22;++x)
	{
		const int i=FacilityAt(x,y);
		if(i<0) continue;
		const Facility& site=m_Facilities[i];
		const float distance=hypotf(m_PlayerX-site.x,m_PlayerY-(site.y-WorldContent::FacilityParcelRadius(site.type)-1));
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
    const int level=m_Knowledge[kSites[site.type].domain];
    const auto rule=ResourceFor(site.type);
    const bool renewed=rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt;
    const int remaining=renewed?rule.stock:(std::max)(0,rule.stock-site.resourceTaken);
    // Keep the first inspection page focused on identity, confidence and actions.
    std::string resource=ResourceStatus(site);
    const size_t action=resource.find(" · ");
    if(action!=std::string::npos) resource.resize(action);
    if(rule.item>=0 && remaining==0) resource+=rule.renewal>0?" · 재생 대기":" · 고갈";
    else if(rule.tool) resource+=" · 도구 필요";
    return "[건물] "+FacilitySignText(site)+"\n[유형] "+FacilityTypeName(site)+
        "\n[위치] "+FacilityAddress(site)+resource+
        "\n[지식] "+kDomains[kSites[site.type].domain]+" · "+kLevels[level]+
        "\n[자료] "+(site.studied?"학습 완료":"미학습 · K 학습")+
        "\n[행동] G 채집 · J 기록 · H 가까운 주소";
}

void PrototypeWorld::InspectFacility()
{
	const int index=FindNearbyFacility();
	if(index<0)
	{
        const int building=FindNearbyBuilding();
        if(building>=0) {
            const auto& parcel=m_Buildings[building];
            OpenInspectionText("[건물] 폐허 건물\n[유형] 용도 미상\n[위치] "+BuildingAddress(parcel)+
                "\n[자원] 미조사\n[지식] 외형만 확인\n[자료] 쪽길 연결 · 입구 접근 가능\n[행동] H 가까운 주소");
            return;
        }
        SetDialogue("[시설 조사] 조사할 입구가 가깝지 않다. 번지판과 쪽길을 따라 입구로 이동하세요. H: 현재 위치");
		return;
	}
	Facility& site=m_Facilities[index];
	site.exteriorObserved=true;
	site.signRead=site.signCondition==SignCondition::Readable;
	site.inspected=true;
	++site.inspections;
    const std::string text=InspectionText(site);
    OpenInspectionText(text);
}

void PrototypeWorld::OpenInspectionText(const std::string& text)
{
    SetDialogue(text);
    const int length=MultiByteToWideChar(CP_UTF8,0,text.c_str(),int(text.size()),nullptr,0);
    m_DialogueText.resize(length);
    if(length>0) MultiByteToWideChar(CP_UTF8,0,text.c_str(),int(text.size()),&m_DialogueText[0],length);
    m_DialoguePages={m_DialogueText};
    m_DialoguePage=0;
    m_DialogueRemaining=12.f;
    m_InspectionPanel=true;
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
	if(site.studied) { SetDialogue("[자료 학습] 이미 학습한 자료입니다."); return; }
	const int prerequisite=kPrerequisites[info.domain];
	if(prerequisite>=0 && m_Knowledge[prerequisite]==0)
	{
		SetDialogue("[자료 학습] "+std::string(info.material)+"\n선행 지식 필요: "+kDomains[prerequisite]+" 기초");
		return;
	}
	site.studied=true;
	m_Knowledge[info.domain]=(std::min)(2,m_Knowledge[info.domain]+1);
	if(site.type==6) m_KnowsMorse=true;
	if(site.type==1 || site.type==48) m_KnowsEnglish=true;
	SetDialogue("[자료 학습] "+std::string(info.material)+"\n"+kDomains[info.domain]+" 지식: "+kLevels[m_Knowledge[info.domain]]+
		(site.type==6?" · 모스 해독 가능":"")+((site.type==1 || site.type==48)?" · 기초 영어 해석 가능":"")+
		"\nQ 시설 정보 확인");
}

void PrototypeWorld::ShowJournal()
{
	std::vector<int> visited;
	for(size_t i=0;i<m_Facilities.size();++i)
		if(m_Facilities[i].exteriorObserved || m_Facilities[i].signRead || m_Facilities[i].inspected || m_Facilities[i].reported) visited.push_back(static_cast<int>(i));
	if(visited.empty()) { SetDialogue("[조사 기록] 아직 조사나 제보 기록이 없다. Q 시설 조사 / E 대화 / R 라디오"); return; }
	const Facility& site=m_Facilities[visited[m_JournalIndex++%visited.size()]];
	SetDialogue("[기록 "+std::to_string((m_JournalIndex-1)%visited.size()+1)+"/"+std::to_string(visited.size())+"] "+FacilitySignText(site)+
        "\n"+FacilityTypeName(site)+"\n"+FacilityAddress(site)+" · "+DirectionTo(float(site.x),float(site.y))+
        "\nJ 다음 장소 · Q 현장 조사");
}

void PrototypeWorld::NextDialoguePage()
{
	if(m_InspectionPanel) return;
	if(m_DialoguePages.empty() || m_DialogueRemaining<=0.f) return;
	m_DialoguePage=(m_DialoguePage+1)%m_DialoguePages.size();
	m_DialogueText=m_DialoguePages[m_DialoguePage];
	if(m_DialoguePages.size()>1)
		m_DialogueText+=L"["+std::to_wstring(m_DialoguePage+1)+L"/"+std::to_wstring(m_DialoguePages.size())+L"] Space: 다음 자막";
	m_DialogueRemaining=(std::min)(12.f,(std::max)(5.f,static_cast<float>(m_DialogueText.size())*0.055f));
}
void PrototypeWorld::RefreshLocation()
{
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
        const float dx=m_PlayerX-site.x,dy=m_PlayerY-(site.y-WorldContent::FacilityParcelRadius(site.type)-1);
        const float distance=dx*dx+dy*dy;
        if(distance<best) { best=distance; nearest=int(i); }
    }
    int building=-1;
    for(size_t i=0;i<m_Buildings.size();++i) {
        const auto& b=m_Buildings[i];
        const float dx=m_PlayerX-b.x-b.facingX,dy=m_PlayerY-b.y-b.facingY;
        const float distance=dx*dx+dy*dy;
        if(distance<best) {best=distance;building=int(i);}
    }
    if(building>=0) {m_LocationText="[가까운 주소]\n"+BuildingAddress(m_Buildings[building]);return;}
    m_LocationText=nearest>=0?"[가까운 주소]\n"+FacilityAddress(m_Facilities[nearest]):
        "[가까운 주소] 등록된 주소가 없습니다.";
}

void PrototypeWorld::ShowLocation()
{
    RefreshLocation();
    SetDialogue(m_LocationText);
}

void PrototypeWorld::PrintGeneratedNpcDialogue()
{
	const int npc=FindNearbyResident();
	if(npc<0) return;
	const ResidentNpc& person=m_Residents[npc];
	static const char* roles[]={"보급 담당","취사 담당","기술 연구자"};
	const char* bond=person.relationship>=50?"신뢰":(person.relationship>=18?"친밀":(person.relationship>=-12?"중립":(person.relationship>=-45?"경계":"적대")));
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
	if(local.empty()) {SetDialogue("[주민] 이 마을의 기록을 아직 모으고 있습니다.");return;}
	Facility& site=m_Facilities[local[(npc*3+turn/8)%local.size()]];
	site.reported=true;
	SetDialogue("["+std::string(names[npc%12])+" · "+roles[person.role]+" · "+bond+"] 목표: "+
		(person.role==0?"보급 확보":person.role==1?"식량 유지":"공개 지식 개선")+"\n"+
		FacilityAddress(site)+" · "+DirectionTo(static_cast<float>(site.x),static_cast<float>(site.y))+"\n"+
		reports[turn%8]+"\n[간판/전언] "+FacilitySignText(site)+" · [유형] "+FacilityTypeName(site)+
		"\n[관계] "+std::to_string(person.relationship)+" · [개인 지식] "+std::to_string(person.personalKnowledge));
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
	float alpha=1.f;
	const int appearance=kSites[site.type].appearance;
	const float shade=0.025f*(site.district%3);
    if(m_Renderer->HasPhotoAssets())
    {
        const auto visual=WorldContent::FacilityVisualForType(site.type,
            WorldHash(m_WorldSeed^unsigned(site.district*701+site.type*109))+unsigned(site.number/2+site.x*17+site.y*31),site.developmentStage);
        const int layer=visual.layer,quadrant=visual.quadrant;
        const float baseWidth=visual.width,baseHeight=visual.height;
        const auto& physical=WorldContent::kFacilityArtRules[site.type];
        const float groundDepth=(physical.lengthMeters+physical.widthMeters)*4.f;
        const float frontY=sy-groundDepth*0.5f;
        const float width=baseWidth;
        const float height=baseHeight;
        const bool mirror=layer==24;
        alpha=m_PlayerX+m_PlayerY>float(site.x+site.y)+.05f &&
            m_Renderer->SpriteCoversPlayer(layer,quadrant,sx,frontY,width,height,mirror,px,py-4.f)?.38f:1.f;
        // A broad directional shadow and a tight contact shadow share
        // the same upper-left daylight as the street props.
        m_Renderer->DrawGroundShadow(sx+width*0.13f,sy-4.f,
            width*0.81f,groundDepth*0.62f,0.25f*alpha);
        m_Renderer->DrawGroundShadow(sx+8.f,sy-3.f,
            width*0.76f,groundDepth*0.45f,0.66f*alpha);
        const float tint=0.86f+0.10f*float((site.type*5)%9)/8.f;
        m_Renderer->DrawSprite(layer,quadrant,sx,frontY,
            width,height,tint,alpha,mirror);
        return;
    }
    // A cast shadow and raised footprint anchor the facade to the ground.
    m_Renderer->DrawDiamond(sx+18,sy-13,146,47,0.025f,0.04f,0.05f,0.38f*alpha);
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
    // Type and parcel variations alter the roof silhouette and the visible facade.
    const unsigned identity=WorldHash(m_WorldSeed^unsigned(site.x*73856093)^unsigned(site.y*19349663));
    const int roof=site.type%7;
    const int facade=site.type/7;
    const float accentR=0.33f+0.06f*float(site.type%5);
    const float accentG=0.38f+0.04f*float((site.type/5)%5);
    const float accentB=0.38f+0.03f*float((site.type/11)%5);
    const bool outdoor=appearance==0 || appearance==2 || appearance==4 ||
        appearance==13 || appearance==18 || appearance==19 || appearance==20;
    const float top=outdoor?36.f:(appearance==5 || appearance==6 || appearance==11 ||
        appearance==17 || appearance==21?150.f:84.f);
    const float anchorX=sx+float(int(identity%13)-6);
    const float anchorY=sy+top;
    // Seven roof structures combined with ten facade rhythms give every
    // facility type a distinct architectural signature.
    if(roof==0)
    {
        m_Renderer->DrawLine(anchorX-17,anchorY,anchorX-17,anchorY+23,4,accentR,accentG,accentB,alpha);
        m_Renderer->DrawLine(anchorX+17,anchorY,anchorX+17,anchorY+23,4,accentR,accentG,accentB,alpha);
        m_Renderer->DrawLine(anchorX-17,anchorY+23,anchorX+17,anchorY+23,4,accentR,accentG,accentB,alpha);
    }
    else if(roof==1)
    {
        m_Renderer->DrawCircle(anchorX,anchorY+13,13,12,accentR,accentG,accentB,alpha);
        m_Renderer->DrawLine(anchorX,anchorY,anchorX,anchorY+30,3,0.14f,0.23f,0.26f,alpha);
    }
    else if(roof==2)
    {
        const float roofline[]={anchorX-23,anchorY,anchorX,anchorY+28,anchorX+23,anchorY};
        m_Renderer->DrawPolygon(roofline,3,accentR,accentG,accentB,alpha);
    }
    else if(roof==3)
    {
        for(int i=0;i<3;++i)
            m_Renderer->DrawLine(anchorX-19+i*18,anchorY,anchorX-19+i*18,anchorY+16+5*i,4,accentR,accentG,accentB,alpha);
    }
    else if(roof==4)
    {
        m_Renderer->DrawRect(anchorX,anchorY+11,44,15,accentR,accentG,accentB,alpha);
        m_Renderer->DrawLine(anchorX-26,anchorY,anchorX+26,anchorY,3,0.13f,0.22f,0.24f,alpha);
    }
    else if(roof==5)
    {
        m_Renderer->DrawLine(anchorX-24,anchorY+5,anchorX+19,anchorY+21,7,accentR,accentG,accentB,alpha);
        m_Renderer->DrawLine(anchorX+19,anchorY+21,anchorX+27,anchorY,3,accentR,accentG,accentB,alpha);
    }
    else
    {
        m_Renderer->DrawLine(anchorX,anchorY,anchorX,anchorY+36,4,accentR,accentG,accentB,alpha);
        m_Renderer->DrawLine(anchorX-16,anchorY+25,anchorX+16,anchorY+25,3,accentR,accentG,accentB,alpha);
        m_Renderer->DrawCircle(anchorX,anchorY+36,4,8,0.73f,0.37f,0.18f,alpha);
    }
    if(!outdoor)
    {
        const int count=2+facade%4;
        const float pitch=11.f+float(facade/4)*3.f;
        for(int i=0;i<count;++i)
        {
            const float fx=sx-39+i*pitch;
            const float fy=sy+21-float(i%2)*4.f+float(facade%3)*5.f;
            if(facade%2==0)
                m_Renderer->DrawRect(fx,fy,5.f+float(facade%3)*2.f,13.f+float(facade%4)*3.f,
                    0.07f,0.17f+0.02f*float(facade%3),0.20f,alpha);
            else
                m_Renderer->DrawLine(fx,fy,fx+7,fy+19,2.5f,accentR,accentG,accentB,alpha);
        }
        m_Renderer->DrawLine(sx-46,sy+10+facade%5*6,sx+9,sy-4+facade%5*6,
            2.5f,accentR,accentG,accentB,alpha);
    }

}

void PrototypeWorld::DrawFacilitySign(const Facility& site)
{
    const auto resource=ResourceFor(site.type);
    const bool available=resource.item>=0 &&
        (site.resourceTaken<resource.stock ||
        (resource.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt));
    DrawAddressSign(float(site.x),float(site.y-WorldContent::FacilityParcelRadius(site.type)-1),site.number,available);
}
void PrototypeWorld::DrawAddressSign(float x,float y,int addressNumber,bool available)
{
    float ex,ey;WorldToScreen(x,y,&ex,&ey);
    const std::string number=std::to_string(addressNumber);
    if(m_Renderer->HasPhotoAssets())
    {
        const float width=(std::max)(52.f,17.f+float(number.size())*13.f);
        m_Renderer->DrawGroundShadow(ex+2.f,ey-2.f,23.f,9.f,0.48f);
        m_Renderer->DrawAddressSprite(addressNumber,available,ex,ey-4.f,width,56.f);
        return;
    }
    else
    {
        m_Renderer->DrawDiamond(ex,ey,26,13,
            available?0.26f:0.66f,available?0.72f:0.48f,
            available?0.47f:0.21f,0.8f);
        m_Renderer->DrawLine(ex,ey,ex,ey+29,3,0.54f,0.49f,0.34f);
        m_Renderer->DrawRect(ex,ey+35,float(number.size())*13.f+12.f,
            21,0.67f,0.58f,0.37f);
        m_Renderer->DrawRect(ex,ey+35,float(number.size())*13.f+8.f,
            17,0.05f,0.12f,0.15f);
    }
    const float pitch=m_Renderer->HasPhotoAssets()?11.f:13.f;
    const float scale=m_Renderer->HasPhotoAssets()?1.12f:1.3f;
    const float baseline=m_Renderer->HasPhotoAssets()?ey+55.f:ey+28.f;
    const float numberLeft=ex-
        (float(number.size()-1)*pitch+5.f*scale)*0.5f;
    const unsigned masks[]={63,6,91,79,102,109,125,7,127,111};
    const float lines[7][4]={{0,10,5,10},{5,10,5,5},{5,5,5,0},
        {0,0,5,0},{0,5,0,0},{0,10,0,5},{0,5,5,5}};
    for(size_t digit=0;digit<number.size();++digit)
    {
        const int value=number[digit]-'0';
        for(int edge=0;edge<7;++edge)
            if(masks[value]&(1<<edge))
                m_Renderer->DrawLine(
                    numberLeft+digit*pitch+lines[edge][0]*scale,
                    baseline+lines[edge][1]*scale,
                    numberLeft+digit*pitch+lines[edge][2]*scale,
                    baseline+lines[edge][3]*scale,
                    m_Renderer->HasPhotoAssets()?1.4f:1.7f,
                    0.94f,0.78f,0.43f);
    }
}

namespace {
const char* kResourceNames[]={"목재","석재","고철","광석","원수","작물","식물 섬유","점토","약초",
    "의료 소모품","전자부품","기계부품","연료","건설자재","기록 매체","수산물","에너지 셀"};
}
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
    for(int item=0;item<WorldContent::kResourceTypeCount;++item)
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
    for(int item=0;item<WorldContent::kResourceTypeCount;++item) {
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
