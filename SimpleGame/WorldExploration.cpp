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

namespace
{
	const int kExtent=WorldContent::kMapExtent, kSide=kExtent*2+1;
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
	const int kCityFirstDistrict[10]={0,5,9,11,13,17,19,21,25,27};
	using WorldContent::FacilityType;
	using WorldContent::TypeId;
	const char* kDomains[]={"건축","기계","전기","생물","컴퓨터"};
	const char* kLevels[]={"미이해","기초 이해","구조 식별"};
	const int kPrerequisites[]={-1,0,1,0,2};
    const char* kResourceNames[]={"목재","석재","고철","광석","원수","작물","식물 섬유","점토","약초",
        "의료 소모품","전자부품","기계부품","연료","건설자재","기록 매체","수산물","에너지 셀"};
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

struct PrototypeWorld::DistrictStreetGrid {
        int x,y;
        std::vector<int> streetsX,streetsY,blocksX,blocksY;
    };

void PrototypeWorld::InitializeExploration()
{
    std::array<DistrictStreetGrid,29> centers;
    std::vector<unsigned char> occupied;
    std::array<int,29> textileCount{};
    GenerateRoadNetwork(centers);
    PlaceFacilities(centers,occupied,textileCount);
    ConnectFacilityEntrances();
    PlaceOrdinaryBuildings(occupied,textileCount);
    GenerateStreetSurfaces(occupied);
    GenerateBridgeSpans();
    PopulateStartingSettlements();
}

void PrototypeWorld::GenerateRoadNetwork(std::array<DistrictStreetGrid,29>& centers)
{
    m_Facilities.clear();
    // Regional placement changes independently of physical road and asset sizes.
    for(int city=0;city<10;++city)
    {
        const auto& layout=WorldContent::CityAt(city,m_Layout);
        m_Cities[city]={layout.x,layout.y,(std::max)(layout.halfWidth,layout.halfHeight),kCityFirstDistrict[city],layout.districts};
    }
    m_StartCity=int(WorldContent::UrbanHash(m_WorldSeed^0x5191u)%10);
    m_StartX=m_Cities[m_StartCity].x;
    m_StartY=m_Cities[m_StartCity].y;
    m_PlayerX=m_CameraX=float(m_StartX);
    m_PlayerY=m_CameraY=float(m_StartY);
    m_Residents.clear();
    m_Villages.clear();

    struct StreetGrid {std::vector<int> x,y;};
    std::array<StreetGrid,10> cityStreets;
    std::array<StreetGrid,10> arterialAxes;
    for(int city=0;city<10;++city) {
        const auto& layout=WorldContent::CityAt(city,m_Layout);
        arterialAxes[city].x.push_back(layout.x);
        arterialAxes[city].y.push_back(layout.y);
        for(int district=0;district<layout.districts;++district) {
            int x,y;WorldContent::DistrictCenter(city,district,x,y,m_Layout);
            arterialAxes[city].x.push_back(x);
            arterialAxes[city].y.push_back(y);
        }
    }
    constexpr int linkCount=int(sizeof(WorldContent::kCityLinks)/sizeof(WorldContent::kCityLinks[0]));
    struct RoadPorts {int firstX,firstY,secondX,secondY;};
    std::array<RoadPorts,linkCount> roadPorts;
    auto reserveAxis=[](std::vector<int>& axes,int line) {
        for(int existing:axes) if(std::abs(existing-line)<10) return existing;
        axes.push_back(line);
        return line;
    };
    for(int link=0;link<linkCount;++link) {
        const int from=WorldContent::kCityLinks[link][0],to=WorldContent::kCityLinks[link][1];
        const auto a=WorldContent::CityBounds(from,m_Layout),b=WorldContent::CityBounds(to,m_Layout);
        const bool separateX=a.maxX<b.minX || b.maxX<a.minX;
        const bool separateY=a.maxY<b.minY || b.maxY<a.minY;
        const float inset=separateX && separateY?2.f:32.f;
        auto nearestAxis=[&](float firstLow,float firstHigh,float secondLow,float secondHigh) {
            if(firstHigh<secondLow)
                return std::pair<int,int>{int(std::lround(firstHigh-inset)),int(std::lround(secondLow+inset))};
            if(secondHigh<firstLow)
                return std::pair<int,int>{int(std::lround(firstLow+inset)),int(std::lround(secondHigh-inset))};
            const int shared=int(std::lround(((std::max)(firstLow,secondLow)+
                (std::min)(firstHigh,secondHigh))*.5f));
            return std::pair<int,int>{shared,shared};
        };
        const auto x=nearestAxis(a.minX,a.maxX,b.minX,b.maxX);
        const auto y=nearestAxis(a.minY,a.maxY,b.minY,b.maxY);
        // Reserve close-facing entry roads before the local grid and parcels.
        // Nearby arterial axes share one corridor.
        roadPorts[link]={reserveAxis(arterialAxes[from].x,x.first),
            reserveAxis(arterialAxes[from].y,y.first),
            reserveAxis(arterialAxes[to].x,x.second),
            reserveAxis(arterialAxes[to].y,y.second)};
    }
    const bool neighborhoodBlocks=m_Layout>=WorldContent::LayoutVersion::NeighborhoodBlocks;
    const bool walkableDistricts=m_Layout>=WorldContent::LayoutVersion::WalkableDistricts;
    auto makeLines=[&](int center,int halfSize,int city,int axis) {
        const auto& mainAxes=axis==0?arterialAxes[city].x:arterialAxes[city].y;
        std::vector<int> lines=mainAxes;
        for(int direction:{-1,1}) {
            int position=center;
            for(int block=0;;++block) {
                const unsigned variation=WorldContent::UrbanHash(m_WorldSeed^unsigned(city*7919+axis*1009+block*173+direction*31));
                // Shorter local blocks give interior lots more usable street frontage.
                const bool shortAxis=axis==(city%2);
                const int blockTiles=walkableDistricts?(shortAxis?14+int(variation%6):21+int(variation%8)):
                    neighborhoodBlocks?16+int(variation%15):17+int(variation%21);
                position+=direction*blockTiles;
                if(std::abs(position-center)>=halfSize-3) break;
                // Separate local streets from fixed arterials so their
                // carriageways and sidewalks have an actual block between them.
                if(std::any_of(mainAxes.begin(),mainAxes.end(),
                    [&](int arterial) {return std::abs(position-arterial)<10;})) continue;
                lines.push_back(position);
            }
        }
        std::sort(lines.begin(),lines.end());
        lines.erase(std::unique(lines.begin(),lines.end()),lines.end());
        return lines;
    };
    for(int city=0;city<10;++city) {
        const auto& layout=WorldContent::CityAt(city,m_Layout);
        cityStreets[city].x=makeLines(layout.x,layout.halfWidth,city,0);
        cityStreets[city].y=makeLines(layout.y,layout.halfHeight,city,1);
    }
    for(int city=0;city<10;++city)
    {
        const City& c=m_Cities[city];
        for(int local=0;local<c.districtCount;++local)
        {
            const int district=c.firstDistrict+local;
            int cx,cy;WorldContent::DistrictCenter(city,local,cx,cy,m_Layout);
            const auto bounds=WorldContent::DistrictBounds(city,local,m_Layout);
            auto& d=centers[district];d.x=cx;d.y=cy;
            auto splitAxis=[](const std::vector<int>& lines,float low,float high,
                std::vector<int>& streets,std::vector<int>& blocks) {
                for(size_t i=0;i<lines.size();++i) {
                    if(lines[i]>low+2 && lines[i]<high-2) streets.push_back(lines[i]);
                    if(i+1==lines.size()) continue;
                    const int midpoint=(lines[i]+lines[i+1])/2;
                    if(midpoint>low+4 && midpoint<high-4) blocks.push_back(midpoint);
                }
            };
            splitAxis(cityStreets[city].x,bounds.minX,bounds.maxX,d.streetsX,d.blocksX);
            splitAxis(cityStreets[city].y,bounds.minY,bounds.maxY,d.streetsY,d.blocksY);
        }
    }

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
        if(std::abs(x)>=kExtent-width-1 || std::abs(y)>=kExtent-width-1) return false;
        // A crossing can span a river. The current regional links do not cross open sea.
        if(WorldContent::WithinCoastalSetback(float(x),float(y),1.42f*(width+.5f),m_Layout)) return false;
        if(!crossing)
            for(int oy=-width;oy<=width;++oy) for(int ox=-width;ox<=width;++ox)
                if(GetBaseTerrain(x+ox,y+oy)==Terrain::Water) return false;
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
        return true;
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
        const float bend=float(int(WorldContent::UrbanHash(unsigned(salt))%61)-30);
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
            if(bankA==bankB && x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
               (y-RiverCenterAt(x))*bankA<RiverHalfWidthAt(x)+2.f)
                y=int(roundf(RiverCenterAt(x)+bankA*(RiverHalfWidthAt(x)+2.f)));
            if(stamp(x,y,width,rail,true)) m_ProtectedRoads[(y+kExtent)*kSide+x+kExtent]=1;
        }
    };
    // A redundant national road graph gives every city at least two exits.
    for(int i=0;i<linkCount;++i)
    {
        const auto& link=WorldContent::kCityLinks[i];
        const City& a=m_Cities[link[0]],&b=m_Cities[link[1]];
        const auto& ports=roadPorts[i];
        route(a.x,a.y,ports.firstX,ports.firstY,1000+i,2,false);
        route(ports.firstX,ports.firstY,ports.secondX,ports.secondY,1000+i,2,false);
        route(ports.secondX,ports.secondY,b.x,b.y,1000+i,2,false);
    }
    // The capital and the three major cities retain a damaged rail spine.
    for(int major : {1,4,7})
    {
        const City& a=m_Cities[0],&b=m_Cities[major];
        route(a.x,a.y,b.x,b.y,3000+major,0,true);
    }
    constexpr int districtStreetInset=2;
    struct DistrictStreet { int district,line,first,last,width; bool alongX; };
    for(int city=0;city<10;++city)
    {
        const City& c=m_Cities[city];
        std::vector<DistrictStreet> streets;
        const int mainWidth=walkableDistricts && c.districtCount==2?2:3;
        stamp(c.x,c.y,mainWidth,false,true);
        auto streetFits=[&](int x,int y,int width) {
            const float footprint=1.42f*(width+.5f);
            // Leave room for a planted verge. Narrow side streets recede first.
            const float coastVerge=width==1?4.f:1.5f;
            return WorldContent::UrbanFootprintClearance(city,float(x),float(y),m_Layout)>=footprint &&
                !WorldContent::WithinCoastalSetback(float(x),float(y),footprint+coastVerge,m_Layout);
        };
        auto districtAt=[&](int x,int y) {
            return WorldContent::CityContains(city,float(x),float(y),m_Layout) ?
                c.firstDistrict+WorldContent::DistrictLocalAt(city,float(x),float(y),m_Layout) : -1;
        };
        for(int district=c.firstDistrict;district<c.firstDistrict+c.districtCount;++district)
        {
            const DistrictStreetGrid& d=centers[district];
            route(c.x,c.y,d.x,d.y,5000+district,walkableDistricts?2:3,false);
            const auto bounds=WorldContent::DistrictBounds(city,district-c.firstDistrict,m_Layout);
            auto layStreet=[&](int line,int lo,int hi,int width,bool alongX) {
                int first=lo;
                for(int along=lo;along<=hi;++along) {
                    const int x=alongX?along:line,y=alongX?line:along;
                    if(districtAt(x,y)==district && streetFits(x,y,width) && stamp(x,y,width,false,false)) continue;
                    if(first<along-1) streets.push_back({district,line,first,along-1,width,alongX});
                    first=along+1;
                }
                if(first<hi) streets.push_back({district,line,first,hi,width,alongX});
            };
            auto streetWidth=[&](const std::vector<int>& lines,int line,int center,int axis) {
                if(line==center) return walkableDistricts && axis!=city%2?2:mainWidth;
                const int ordinal=int(std::lower_bound(lines.begin(),lines.end(),line)-lines.begin());
                return ordinal%(walkableDistricts?4:2)==0?2:1;
            };
            for(int line:d.streetsY)
                layStreet(line,int(bounds.minX)+districtStreetInset,int(bounds.maxX)-districtStreetInset,
                    streetWidth(cityStreets[city].y,line,c.y,1),true);
            for(int line:d.streetsX)
                layStreet(line,int(bounds.minY)+districtStreetInset,int(bounds.maxY)-districtStreetInset,
                    streetWidth(cityStreets[city].x,line,c.x,0),false);
        }
        auto streetCell=[](const DistrictStreet& street,int along,int offset) {
            const int x=street.alongX?along:street.line+offset;
            const int y=street.alongX?street.line+offset:along;
            return (y+kExtent)*kSide+x+kExtent;
        };
        auto approachWidth=[&](const DistrictStreet& street,bool before) {
            // A regional road can already share this centerline. Require its
            // extra pavement along the approach, including outside the seam.
            constexpr int widestStreet=3;
            constexpr int sampleLength=4;
            int width=widestStreet;
            for(int step=0;step<sampleLength && width>street.width;++step) {
                const int along=before?street.last-step:street.first+step;
                if(along<street.first || along>street.last) return street.width;
                if(m_RoadClasses[streetCell(street,along,-widestStreet-1)] ||
                   m_RoadClasses[streetCell(street,along,widestStreet+1)]) return street.width;
                for(int edge=street.width+1;edge<=width;++edge) {
                    if(!m_RoadClasses[streetCell(street,along,-edge)] ||
                       !m_RoadClasses[streetCell(street,along,edge)]) width=edge-1;
                }
            }
            return width;
        };
        auto atIntersection=[&](const DistrictStreet& street,int along,int width) {
            return std::any_of(streets.begin(),streets.end(),[&](const DistrictStreet& cross) {
                return street.alongX!=cross.alongX && along==cross.line &&
                    cross.first<=street.line && cross.last>=street.line &&
                    (cross.first<street.line-width || cross.last>street.line+width);
            });
        };
        // Opposing streets share one full carriageway across the setbacks,
        // including seams where their old footprints already happened to touch.
        for(const auto& before:streets) for(const auto& after:streets) {
            const int gap=after.first-before.last;
            if(before.district==after.district || before.alongX!=after.alongX || before.line!=after.line ||
               gap<=0 || gap>2*districtStreetInset) continue;
            auto canPave=[&](int along,int width) {
                const int x=before.alongX?along:before.line,y=before.alongX?before.line:along;
                const int district=districtAt(x,y);
                if((district!=before.district && district!=after.district) || !streetFits(x,y,width)) return false;
                for(int offset=-width;offset<=width;++offset) {
                    const int cell=streetCell(before,along,offset);
                    if((m_RailTiles[cell] && !m_RoadClasses[cell]) ||
                       m_Terrain[cell]==Terrain::Water || m_Terrain[cell]==Terrain::Bridge)
                        return false;
                }
                return true;
            };
            const int beforeWidth=approachWidth(before,true),afterWidth=approachWidth(after,false);
            auto carryWidth=[&](int width) {
                // Check the seam as a unit before changing any pavement.
                for(int along=before.last;along<=after.first;++along)
                    if(!canPave(along,width)) return false;
                // Keep a wider carriageway through the narrower block up to
                // the first cross street, where a change of width can occur.
                auto continueApproach=[&](const DistrictStreet& street,int from,int to,int direction,int oldWidth) {
                    int along=from;
                    if(oldWidth>=width) return along;
                    while(along!=to && !atIntersection(street,along,width) && canPave(along+direction,width))
                        along+=direction;
                    return along;
                };
                const int first=continueApproach(before,before.last,before.first,-1,beforeWidth);
                const int last=continueApproach(after,after.first,after.last,1,afterWidth);
                for(int along=first;along<=last;++along) {
                    // Record the centre even where both original stamps already meet.
                    for(int offset=-width;offset<=width;++offset) {
                        const int cell=streetCell(before,along,offset);
                        m_Terrain[cell]=Terrain::Road;
                        m_ProtectedRoads[cell]=1;
                        m_RoadClasses[cell]=(std::max)(int(m_RoadClasses[cell]),width);
                    }
                    {
                        const int x=before.alongX?along:before.line,y=before.alongX?before.line:along;
                        m_RoadCorridors.push_back({x,y,width,width*2});
                    }
                }
                return true;
            };
            const int width=(std::max)(beforeWidth,afterWidth);
            if(!carryWidth(width) && before.width==after.width && width>before.width)
                carryWidth(before.width);
        }
    }
    ReserveRiverRoadEnds();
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
            [&](const RoadCorridor& road) {
                // Corridor records describe complete paved stamps. A river
                // landing or seam edge can leave only part of an old stamp.
                for(int dy=-road.halfWidth;dy<=road.halfWidth;++dy)
                    for(int dx=-road.halfWidth;dx<=road.halfWidth;++dx) {
                        const int cell=(road.y+dy+kExtent)*kSide+road.x+dx+kExtent;
                        if(!reachable[cell] || !m_ProtectedRoads[cell]) return true;
                    }
                return false;
            }),m_RoadCorridors.end());
    }
    // Join adjacent bridge lanes and close one-tile water holes in the deck.
    // The frozen geography remains available through GetBaseTerrain.
    for(int pass=0;pass<2;++pass)
    {
        std::vector<std::pair<int,int>> deckGaps;
        for(int y=-kExtent+4;y<kExtent-4;++y)
            for(int x=-kExtent+4;x<kExtent-4;++x)
            {
                const int cell=(y+kExtent)*kSide+x+kExtent;
                if(m_Terrain[cell]!=Terrain::Water || WorldContent::WithinCoast(float(x),float(y),.75f,m_Layout)) continue;
                const bool left=m_Terrain[cell-1]==Terrain::Bridge;
                const bool right=m_Terrain[cell+1]==Terrain::Bridge;
                const bool up=m_Terrain[cell-kSide]==Terrain::Bridge;
                const bool down=m_Terrain[cell+kSide]==Terrain::Bridge;
                if(int(left)+int(right)+int(up)+int(down)<2) continue;
                int vehicleNeighbors=0,roadClass=0;
                for(int adjacent:{cell-1,cell+1,cell-kSide,cell+kSide}) {
                    if(m_Terrain[adjacent]!=Terrain::Bridge || !m_RoadClasses[adjacent]) continue;
                    ++vehicleNeighbors;
                    roadClass=(std::max)(roadClass,int(m_RoadClasses[adjacent]));
                }
                // Fill a vehicle lane only from the existing vehicle deck.
                // A nearby dry street does not turn a foot/rail bridge into a road.
                deckGaps.emplace_back(cell,vehicleNeighbors>=2?roadClass:0);
            }
        for(const auto& gap:deckGaps) {
            const int cell=gap.first,cls=gap.second;
            m_Terrain[cell]=Terrain::Bridge;
            m_RoadClasses[cell]=static_cast<unsigned char>(cls);
            if(cls>0) m_ProtectedRoads[cell]=1;
        }
    }
}

void PrototypeWorld::PlaceFacilities(const std::array<DistrictStreetGrid,29>& centers,std::vector<unsigned char>& occupied,std::array<int,29>& textileCount)
{
    const int homeDistrict=m_Cities[m_StartCity].firstDistrict;
    const bool walkableDistricts=m_Layout>=WorldContent::LayoutVersion::WalkableDistricts;
    // Reserve authored footprints after geography, roads and crossings exist.
    std::array<int,WorldContent::kSiteTypeCount> counts={};
    const bool streetFronts=m_Layout>=WorldContent::LayoutVersion::StreetFronts;
    const bool phaseOne=m_Layout>=WorldContent::LayoutVersion::PhaseOneShops;
    const int textile=TypeId(FacilityType::TextileWorkshop),supply=TypeId(FacilityType::DailySupplyShop);
    std::array<int,29> supplyCount{};
    occupied.assign(kSide*kSide,0);
    auto eligible=[&](int type,int x,int y,int city)
    {
        const auto& rule=WorldContent::kSiteBalance[type];
        if(!(rule.cityMask&(1u<<city)) ||
           (rule.maxWorld>0 && counts[type]>=rule.maxWorld)) return false;
        const int startDx=x-m_StartX,startDy=y-m_StartY;
        if(startDx*startDx+startDy*startDy<rule.minStartDistance*rule.minStartDistance) return false;
        const City& home=m_Cities[city];
        const int dx=x-home.x,dy=y-home.y;
        switch(rule.affinity)
        {
        case WorldContent::CoastalSite:
            return WorldContent::WithinCoast(float(x),float(y),75.f,m_Layout);
        case WorldContent::RiverSite:
            return x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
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
    auto fits=[&](int x,int y,int city,int type)
    {
        const auto box=WorldContent::FacilityReservation(type);
        const int radius=(std::max)((std::max)(-box.x0,box.x1),(std::max)(-box.y0,box.y1));
        if(std::abs(x)>=kExtent-radius-1 || std::abs(y)>=kExtent-radius-1 ||
           WorldContent::UrbanFootprintClearance(city,float(x),float(y),m_Layout)<radius+.5f ||
           WorldContent::WithinCoastalSetback(float(x),float(y),1.42f*(radius+.5f),m_Layout)) return false;
        for(int dy=box.y0;dy<=box.y1;++dy) for(int dx=box.x0;dx<=box.x1;++dx)
        {
            const int cell=(y+dy+kExtent)*kSide+x+dx+kExtent;
            if(occupied[cell] || m_ProtectedRoads[cell] || m_RiverRoadLandings[cell] ||
               m_Terrain[cell]==Terrain::Water || m_Terrain[cell]==Terrain::Mountain ||
               m_Terrain[cell]==Terrain::Bridge || m_Terrain[cell]==Terrain::Road ||
               (x+dx>WorldContent::kRiverMinX && x+dx<WorldContent::kRiverMaxX &&
                fabsf(float(y+dy)-RiverCenterAt(x+dx))<RiverHalfWidthAt(x+dx)+3.f)) return false;
        }
        return true;
    };
    auto place=[&](int type,int x,int y,int city,int number)
    {
        const int district=MonitoringDistrictAt(float(x),float(y),city);
        if(phaseOne && type==textile && textileCount[district]>=WorldContent::kPhaseOneTextileLimitPerDistrict)
            return false;
        m_Facilities.push_back({x,y,district,number,type});
        Facility& site=m_Facilities.back();
        if(m_Layout>=WorldContent::LayoutVersion::Rebuild) {
            if(type==TypeId(FacilityType::HealthCenter)) site.annexRecord="약품 보관실 · 의약품 제조 기록";
            if(type==TypeId(FacilityType::EducationArchive)) site.annexRecord="기록실 · 보존 문서와 영어 학습서";
            if(type==TypeId(FacilityType::TelecomExchangeControlStation)) site.annexRecord="송출실 · 재난 방송 기록과 모스 부호표";
        }
        if(type==textile) ++textileCount[district];
        if(type==supply) {
            site.formerMarket=phaseOne && supplyCount[district]==0;
            ++supplyCount[district];
        }
        site.architectureSeed=WorldContent::UrbanHash(m_WorldSeed^unsigned(x*73856093u)^unsigned(y*19349663u)^unsigned(type*83492791u));
        const unsigned signRoll=site.architectureSeed%100;
        site.signCondition=signRoll<WorldContent::kReadableSignPercent?SignCondition::Readable:
            signRoll<WorldContent::kReadableSignPercent+WorldContent::kDamagedSignPercent?SignCondition::Damaged:SignCondition::Missing;
        site.exteriorClues=WorldContent::UrbanHash(site.architectureSeed^0xa61c9u)%100<WorldContent::kExteriorCluePercent;
        ++counts[type];
        const auto box=WorldContent::FacilityReservation(type);
        for(int dy=box.y0;dy<=box.y1;++dy) for(int dx=box.x0;dx<=box.x1;++dx)
            occupied[(y+dy+kExtent)*kSide+x+dx+kExtent]=1;
        return true;
    };
    auto findLot=[&](int type,int city,int cx,int cy,int limit,int step,bool honorAffinity,int district,int number)
    {
        auto tryLot=[&](int x,int y)
        {
            if((honorAffinity && !eligible(type,x,y,city)) ||
               (district>=0 && MonitoringDistrictAt(float(x),float(y),city)!=district) ||
               !fits(x,y,city,type)) return false;
            return place(type,x,y,city,number);
        };
        if(tryLot(cx,cy)) return true;
        for(int r=step;r<=limit;r+=step) {
            for(int d=-r;d<=r;d+=step)
                if(tryLot(cx+d,cy-r) || tryLot(cx+d,cy+r)) return true;
            for(int d=-r+step;d<r;d+=step)
                if(tryLot(cx-r,cy+d) || tryLot(cx+r,cy+d)) return true;
        }
        return false;
    };

    const int workshop=TypeId(FacilityType::FabricationRepairWorkshop);
    findLot(workshop,m_StartCity,m_StartX,m_StartY,40,1,false,homeDistrict,801);
    const int starterTypes[]={TypeId(FacilityType::DetachedResidence),TypeId(FacilityType::ConstructionComponentsFactory),
        TypeId(FacilityType::DailySupplyShop),TypeId(FacilityType::CropProduction)};
    for(int type:starterTypes) {
        // Keep starter materials in town, with the large works preferring an industrial site.
        if(walkableDistricts && type==TypeId(FacilityType::ConstructionComponentsFactory) &&
           findLot(type,m_StartCity,m_StartX,m_StartY,64,2,true,-1,820+type*2))continue;
        findLot(type,m_StartCity,m_StartX,m_StartY,64,2,false,-1,820+type*2);
    }

    // Place at least one of each type before allocating optional street lots.
    // Large landmarks get first choice of lots that can hold their full yards.
    std::array<int,WorldContent::kSiteTypeCount> types={};
    for(int type=0;type<int(types.size());++type) types[type]=type;
    auto area=[](int type) {
        const auto box=WorldContent::FacilityReservation(type);
        return (box.x1-box.x0+1)*(box.y1-box.y0+1);
    };
    std::stable_sort(types.begin(),types.end(),[&](int a,int b){return area(a)>area(b);});
    for(int type:types) {
        if(counts[type] || !WorldContent::SiteAvailable(type,m_Layout)) continue;
        const int offset=int(WorldContent::UrbanHash(m_WorldSeed^unsigned(type*1009u))%m_Cities.size());
        for(bool honorAffinity:{true,false}) {
            for(int n=0;n<int(m_Cities.size()) && !counts[type];++n) {
                const int city=(n+offset)%int(m_Cities.size());
                const City& c=m_Cities[city];
                findLot(type,city,c.x,c.y,c.radius,2,honorAffinity,-1,1000+type*2);
            }
            if(counts[type]) break;
        }
        for(int city=0;city<int(m_Cities.size()) && !counts[type];++city) {
            const City& c=m_Cities[city];
            findLot(type,city,c.x,c.y,c.radius,1,false,-1,1000+type*2);
        }
    }

    // Keep the shelter, storage and food supply within reach of each inhabited core.
    const int shelter=TypeId(FacilityType::PublicShelter);
    const int communityTypes[]={shelter,TypeId(FacilityType::CommonStorage),TypeId(FacilityType::FoodProcessing),
        TypeId(FacilityType::HealthCenter),TypeId(FacilityType::EducationArchive),
        TypeId(FacilityType::SharedResidence),TypeId(FacilityType::DailySupplyShop)};
    for(int city=0;city<int(m_Cities.size());++city) {
        const City& c=m_Cities[city];
        int hubX=c.x,hubY=c.y;
        for(int type:communityTypes) {
            if(!WorldContent::SiteAvailable(type,m_Layout)) continue;
            const auto nearby=std::find_if(m_Facilities.begin(),m_Facilities.end(),[&](const Facility& site) {
                return site.type==type && MonitoringCityForDistrict(site.district)==city &&
                    std::abs(site.x-hubX)<=32 && std::abs(site.y-hubY)<=32;
            });
            if(nearby!=m_Facilities.end()) {
                if(type==shelter) {hubX=nearby->x;hubY=nearby->y;}
                continue;
            }
            if(findLot(type,city,hubX,hubY,76,2,false,-1,1500+type*2) && type==shelter) {
                hubX=m_Facilities.back().x;hubY=m_Facilities.back().y;
            }
        }
    }

    for(int city=0;city<int(m_Cities.size());++city) {
        const City& c=m_Cities[city];
        for(int local=0;local<c.districtCount;++local) {
            const int district=c.firstDistrict+local;
            const DistrictStreetGrid& d=centers[district];
            if(phaseOne) {
                for(int type:{textile,supply}) {
                    if((type==textile?textileCount[district]:supplyCount[district])==0)
                        findLot(type,city,d.x,d.y,c.radius,1,false,district,1800+type*2);
                }
            }
            int slot=0;
            for(int y:d.blocksY) for(int x:d.blocksX) {
                ++slot;
                const int zone=UrbanZoneAt(x,y,city);
                std::array<int,WorldContent::kSiteTypeCount> weights={};
                int total=0;
                for(int type:types) {
                    if((streetFronts && !WorldContent::SiteAvailable(type,m_Layout)) || !eligible(type,x,y,city)) continue;
                    const auto box=WorldContent::FacilityReservation(type);
                    if(!fits(x-(box.x0+box.x1)/2,y-(box.y0+box.y1)/2,city,type)) continue;
                    const auto& rule=WorldContent::kSiteBalance[type];
                    weights[type]=rule.weight*WorldContent::UrbanFacilityWeight(rule.basicType,zone);
                    total+=weights[type];
                }
                if(!total) continue;
                int roll=int(WorldContent::UrbanHash(m_WorldSeed^unsigned(district*1009+slot*7919))%unsigned(total));
                for(int type:types) {
                    roll-=weights[type];
                    if(roll>=0) continue;
                    // Retired types leave a vacant lot instead of increasing other building quotas.
                    if(!WorldContent::SiteAvailable(type,m_Layout)) break;
                    const auto box=WorldContent::FacilityReservation(type);
                    place(type,x-(box.x0+box.x1)/2,y-(box.y0+box.y1)/2,city,2000+slot*2+(y>=d.y?1:0));
                    break;
                }
            }
        }
    }

    // Small districts can run out of random field lots. Their residents still need
    // a renewable crop source within their own daily walking area.
    if(m_Layout>=WorldContent::LayoutVersion::Rebuild) {
        const int crop=TypeId(FacilityType::CropProduction);
        for(int district=0;district<int(centers.size());++district) {
            const bool hasField=std::any_of(m_Facilities.begin(),m_Facilities.end(),[&](const auto& site) {
                return site.type==crop && site.district==district;
            });
            if(hasField) continue;
            const int city=MonitoringCityForDistrict(district);
            findLot(crop,city,centers[district].x,centers[district].y,m_Cities[city].radius,1,false,district,1850);
        }
    }
}

void PrototypeWorld::ConnectFacilityEntrances()
{
    // Trace each entrance to the connected street graph around all reserved
    // footprints. A nearest-road shortcut can lead to an isolated alley.
    std::vector<unsigned char> blocked(kSide*kSide,0);
    for(const Facility& site:m_Facilities) {
        const auto box=WorldContent::FacilityReservation(site.type);
        for(int dy=box.y0;dy<=box.y1;++dy) for(int dx=box.x0;dx<=box.x1;++dx) {
            const int cell=(site.y+dy+kExtent)*kSide+site.x+dx+kExtent;
            if(WorldContent::FacilityGroundCell(site.type,dx,dy))blocked[cell]=1;
            else m_FacilityAccess[cell]=1;
        }
    }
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
    std::vector<int> parent(width*width,-1), visited;
    for(const Facility& site:m_Facilities)
    {
        const auto access=WorldContent::FacilityAccessOffset(site.type);
        const int doorX=site.x+access.x,doorY=site.y+access.y;
        const int start=radius*width+radius;
        auto findEntrance=[&](bool allowWater)
        {
            for(int cell:visited) parent[cell]=-1;
            visited.clear();
            parent[start]=start; visited.push_back(start);
            for(size_t head=0;head<visited.size();++head)
            {
                const int local=visited[head];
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
                    if(blocked[global] || WorldContent::WithinCoastalSetback(float(gx),float(gy),.75f,m_Layout) ||
                       (!allowWater && m_Terrain[global]==Terrain::Mountain) ||
                       (!allowWater && (m_Terrain[global]==Terrain::Water ||
                        IsRiverWater(float(gx)-0.50f,float(gy)-0.50f) ||
                        IsRiverWater(float(gx)+0.50f,float(gy)-0.50f) ||
                        IsRiverWater(float(gx)-0.50f,float(gy)+0.50f) ||
                        IsRiverWater(float(gx)+0.50f,float(gy)+0.50f)))) continue;
                    parent[next]=local; visited.push_back(next);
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
        const auto box=WorldContent::FacilityReservation(site.type);
        for(int dy=box.y0;dy<=box.y1;++dy) for(int dx=box.x0;dx<=box.x1;++dx)
        {
            const int cell=(site.y+dy+kExtent)*kSide+site.x+dx+kExtent;
            const bool ground=WorldContent::FacilityGroundCell(site.type,dx,dy);
            if(ground) {m_Terrain[cell]=Terrain::Ruin;m_FacilityFootprints[cell]=true;}
            else {
                m_Terrain[cell]=Terrain::Rubble;
                // The continuous yard remains walkable; only cells attached to
                // the street graph are advertised as grid navigation routes.
                m_FacilityAccess[cell]=connected[cell];
            }
        }
    }
    m_BuildingFootprints=std::move(blocked);
    m_BuildingAccess=std::move(connected);
}

void PrototypeWorld::PlaceOrdinaryBuildings(std::vector<unsigned char>& occupied,std::array<int,29>& textileCount)
{
    const bool neighborhoodBlocks=m_Layout>=WorldContent::LayoutVersion::NeighborhoodBlocks;
    const bool walkableDistricts=m_Layout>=WorldContent::LayoutVersion::WalkableDistricts;
    const bool streetFronts=m_Layout>=WorldContent::LayoutVersion::StreetFronts;
    const bool phaseOne=m_Layout>=WorldContent::LayoutVersion::PhaseOneShops;
    const int textile=TypeId(FacilityType::TextileWorkshop);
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
                   !WorldContent::CityContains(cityIndex,float(x),float(y),m_Layout) || GetTerrain(x,y)!=Terrain::Ruin) continue;
                if(WorldContent::UrbanFootprintClearance(cityIndex,float(x),float(y),m_Layout)<2.f ||
                   WorldContent::WithinCoastalSetback(float(x),float(y),3.f,m_Layout)) continue;
                const float prominence=Noise(x,y,390);
                const int zone=UrbanZoneAt(x,y,cityIndex);
                const float radialDistance=float((x-city.x)*(x-city.x)+(y-city.y)*(y-city.y))/float(city.radius*city.radius);
                const float density=zone==1?.43f:zone==2?.65f:.50f;
                const float fringe=WorldContent::WithinCoast(float(x),float(y),36.f,m_Layout)?
                    (36.f-WorldContent::CoastClearance(float(x),float(y),m_Layout))*.006f:0.f;
                const float infill=neighborhoodBlocks && zone!=2?.18f:0.f;
                if(prominence<density-infill+radialDistance*.08f+fringe) continue;
                if(!streetFronts) {
                    bool landmark=true;
                    for(int oy=-1;oy<=1 && landmark;++oy)
                        for(int ox=-1;ox<=1;++ox)
                            if((ox!=0 || oy!=0) && Noise(x+ox,y+oy,390)>prominence)
                            {landmark=false;break;}
                    if(!landmark) continue;
                }
                int facingX=0,facingY=0,distance=0;
                const int localDistrict=WorldContent::DistrictLocalAt(cityIndex,float(x),float(y),m_Layout);
                // 0 residential, 1 commercial, 2 industrial, 3 riverfront.
                const float choice=Noise(x,y,96);
                FacilityType type;
                if(walkableDistricts && zone==0)
                    type=choice<.84f?FacilityType::DetachedResidence:FacilityType::DailySupplyShop;
                else if(walkableDistricts && zone==1)
                    type=choice<.55f?FacilityType::DailySupplyShop:choice<.80f?FacilityType::TextileWorkshop:
                        choice<.90f?FacilityType::DetachedResidence:FacilityType::PublicWash;
                else if(zone==0) type=choice<.55f?FacilityType::DetachedResidence:
                    choice<.80f?FacilityType::SharedResidence:FacilityType::DailySupplyShop;
                else if(zone==1) type=choice<.45f?FacilityType::DailySupplyShop:
                    choice<.72f?FacilityType::TextileWorkshop:
                    choice<.86f?FacilityType::TradeMarket:FacilityType::PublicWash;
                else if(zone==2) type=choice<.36f?FacilityType::FabricationRepairWorkshop:
                    choice<.65f?FacilityType::PrecisionPartsWorks:
                    choice<.85f?FacilityType::CommonStorage:FacilityType::ConstructionComponentsFactory;
                else type=choice<.50f?FacilityType::DetachedResidence:
                    choice<.76f?FacilityType::PublicWash:FacilityType::DailySupplyShop;
                const int appearance=TypeId(type);
                if(!WorldContent::SiteAvailable(appearance,m_Layout)) continue;
                const unsigned architectureSeed=WorldContent::UrbanHash(m_WorldSeed^unsigned(x*73856093u)^unsigned(y*19349663u));
                const int model=ModularBuildings::ForStreetParcel(appearance,walkableDistricts);
                const auto frontage=WorldContent::OrdinaryFrontageRange(model,walkableDistricts);
                if(!FindBuildingFrontage(x,y,&facingX,&facingY,&distance,frontage.first,frontage.second))continue;
                const int damage=(std::min)(2,int(Noise(x,y,97)*3.f));
                BuildingParcel parcel={x,y,facingX,facingY,distance,appearance,zone,damage};
                parcel.model=model;
                parcel.district=city.firstDistrict+localDistrict;
                parcel.architectureSeed=architectureSeed;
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
    auto& reserved=occupied;
    // Give repeated ordinary premises a local catchment. Fixed facilities and
    // premises in another district never displace a district's own services.
    const int bucketSize=walkableDistricts?8:neighborhoodBlocks?6:(streetFronts?10:24);
    const int bucketsPerSide=(kSide+bucketSize-1)/bucketSize;
    std::vector<std::vector<int>> nearbyParcels(bucketsPerSide*bucketsPerSide);
    for(const BuildingParcel& parcel:candidates)
    {
        if(phaseOne && parcel.appearance==textile && textileCount[parcel.district]>=WorldContent::kPhaseOneTextileLimitPerDistrict) continue;
        const int bx=(parcel.x+kExtent)/bucketSize,by=(parcel.y+kExtent)/bucketSize;
        const int spacing=walkableDistricts?(parcel.zone==2?8:parcel.model==0?5:4):bucketSize;
        auto sameUseNearby=[&]() {
            for(int y=(std::max)(0,by-1);y<=(std::min)(bucketsPerSide-1,by+1);++y)
                for(int x=(std::max)(0,bx-1);x<=(std::min)(bucketsPerSide-1,bx+1);++x)
                    for(int index:nearbyParcels[y*bucketsPerSide+x]) {
                        const auto& previous=m_Buildings[index];
                        const int dx=previous.x-parcel.x,dy=previous.y-parcel.y;
                        if(previous.district==parcel.district && previous.appearance==parcel.appearance &&
                           dx*dx+dy*dy<spacing*spacing) return true;
                    }
            return false;
        };
        if(CompactLayout() && sameUseNearby()) continue;
        bool clear=true;
        const auto bounds=WorldContent::OrdinaryBuildingReservation(parcel.model,parcel.facingX,parcel.facingY);
        const int x0=int(std::floor(bounds.minimum.x/WorldContent::kTileMetres+.5f)),x1=int(std::ceil(bounds.maximum.x/WorldContent::kTileMetres-.5f));
        const int y0=int(std::floor(bounds.minimum.y/WorldContent::kTileMetres+.5f)),y1=int(std::ceil(bounds.maximum.y/WorldContent::kTileMetres-.5f));
        const int radius=(std::max)((std::max)(-x0,x1),(std::max)(-y0,y1));
        const int city=MonitoringCityForDistrict(parcel.district);
        if(std::abs(parcel.x)>=kExtent-radius-1 || std::abs(parcel.y)>=kExtent-radius-1 ||
            WorldContent::UrbanFootprintClearance(city,float(parcel.x),float(parcel.y),m_Layout)<radius+.5f ||
            WorldContent::WithinCoastalSetback(float(parcel.x),float(parcel.y),1.42f*(radius+.5f),m_Layout))continue;
        for(int oy=y0;oy<=y1 && clear;++oy)
            for(int ox=x0;ox<=x1;++ox) {
                const int cell=(parcel.y+oy+kExtent)*kSide+parcel.x+ox+kExtent;
                if(reserved[cell] || m_FacilityFootprints[cell] || m_FacilityAccess[cell] ||
                   m_ProtectedRoads[cell] || m_RiverRoadLandings[cell] ||
                   GetBaseTerrain(parcel.x+ox,parcel.y+oy)==Terrain::Water ||
                   GetBaseTerrain(parcel.x+ox,parcel.y+oy)==Terrain::Mountain) {clear=false;break;}
            }
        for(int step=1;step<parcel.roadDistance && clear;++step)
            if(reserved[(parcel.y+parcel.facingY*step+kExtent)*kSide+
                parcel.x+parcel.facingX*step+kExtent]) clear=false;
        if(!clear) continue;
        const int center=(parcel.y+kExtent)*kSide+parcel.x+kExtent;
        m_BuildingCenters[center]=int(m_Buildings.size());
        if(CompactLayout()) nearbyParcels[by*bucketsPerSide+bx].push_back(int(m_Buildings.size()));
        m_Buildings.push_back(parcel);
        if(parcel.appearance==textile) ++textileCount[parcel.district];
        m_Buildings.back().number=10001+int(m_Buildings.size()-1)*2;
        for(int oy=y0;oy<=y1;++oy)
            for(int ox=x0;ox<=x1;++ox)
            {
                const int cell=(parcel.y+oy+kExtent)*kSide+
                    parcel.x+ox+kExtent;
                reserved[cell]=1;
                if(WorldContent::OrdinaryBuildingContainsPoint(parcel.model,parcel.facingX,parcel.facingY,
                    WorldContent::TilesToMetres(float(ox)),WorldContent::TilesToMetres(float(oy)),WorldContent::kTileMetres*.5f))
                    m_BuildingFootprints[cell]=1;
                else {m_BuildingAccess[cell]=1;m_Terrain[cell]=Terrain::Rubble;}
            }
        const int entranceStep=WorldContent::OrdinaryAccessStep(parcel.model);
        for(int step=entranceStep;step<parcel.roadDistance;++step)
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
}

bool PrototypeWorld::IsPaintableRoad(int x,int y) const
{
        return abs(x)<kExtent && abs(y)<kExtent &&
            (GetTerrain(x,y)==Terrain::Road || GetTerrain(x,y)==Terrain::Bridge) &&
            m_RoadClasses[(y+kExtent)*kSide+x+kExtent]>0;
}

// Remove dangling branches on the centreline graph, not the asphalt
// footprint: even a single dead-end street has multiple adjacent lanes.
// Do this after parcel placement so existing addresses and doors stay fixed.
void PrototypeWorld::RemoveRoadStubs(const std::vector<unsigned char>& occupied)
{
    auto index=[](const RoadCorridor& road) {
        return (road.y+kExtent)*kSide+road.x+kExtent;
    };
    std::vector<unsigned char> axis(kSide*kSide,0);
    for(const auto& road:m_RoadCorridors) axis[index(road)]=1;
    auto degree=[&](int at) {
        return axis[at-1]+axis[at+1]+axis[at-kSide]+axis[at+kSide];
    };
    // Close a block along its free outer margin before pruning. Reserve
    // the complete three-cell strip first, including the two end corners.
    const size_t original=m_RoadCorridors.size();
    for(size_t i=0;i<original;++i) {
        const int tip=index(m_RoadCorridors[i]);
        if(degree(tip)!=1) continue;
        int inward=0;
        for(int d:{1,-1,kSide,-kSide}) if(axis[tip+d]) inward=d;
        const int across=abs(inward)==1?kSide:1;
        bool joined=false;
        for(int back=0;back<=8 && !joined;++back) {
            const int start=tip+back*inward;
            if(!axis[start] || axis[start+across] || axis[start-across]) break;
            for(int step:{across,-across}) {
                int length=1;
                while(length<=26 && start+length*step>=0 && start+length*step<kSide*kSide &&
                      !axis[start+length*step]) ++length;
                if(length<9 || length>26) continue;
                const int finish=start+length*step;
                if(finish<=kSide || finish>=kSide*kSide-kSide || !axis[finish] ||
                   !axis[finish+inward]) continue;
                bool clear=true;
                for(int n=-1;n<=length+1 && clear;++n) for(int side=-1;side<=1;++side) {
                    const int at=start+n*step+side*inward;
                    const int x=at%kSide-kExtent,y=at/kSide-kExtent;
                    if(at<0 || at>=kSide*kSide || abs(x)>=kExtent-2 || abs(y)>=kExtent-2 || occupied[at] ||
                       m_BuildingFootprints[at] || m_FacilityFootprints[at] ||
                       m_BuildingAccess[at] || m_FacilityAccess[at] || m_RailTiles[at] ||
                       m_RiverRoadLandings[at] || m_Terrain[at]==Terrain::Bridge ||
                       m_Terrain[at]==Terrain::Water || m_Terrain[at]==Terrain::Chasm ||
                       m_Terrain[at]==Terrain::Mountain ||
                       WorldContent::WithinCoastalSetback(float(x),float(y),4.f,m_Layout)) {
                        clear=false;break;
                    }
                }
                if(!clear) continue;
                for(int n=0;n<=length;++n) {
                    const int at=start+n*step;
                    if(!axis[at]) m_RoadCorridors.push_back({at%kSide-kExtent,at/kSide-kExtent,1,2});
                    axis[at]=1;
                    for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                        const int cell=at+dy*kSide+dx;
                        m_Terrain[cell]=Terrain::Road;
                        m_ProtectedRoads[cell]=1;
                        if(!m_RoadClasses[cell]) m_RoadClasses[cell]=1;
                    }
                }
                joined=true;break;
            }
        }
    }
    // Two parallel centrelines whose carriageways touch would be measured
    // as one wider road. Keep the wider route (lower coordinate on ties)
    // and the transverse connections, then prune any leftover ends.
    std::vector<unsigned char> widths(axis.size(),0);
    for(const auto& road:m_RoadCorridors) {
        auto& width=widths[index(road)];
        width=(std::max)(int(width),road.halfWidth);
    }
    for(int along:{1,kSide}) {
        const int across=along==1?kSide:1;
        for(const auto& road:m_RoadCorridors) {
            const int start=index(road);
            if(!axis[start] || axis[start-along]) continue;
            int end=start;
            while(axis[end]) end+=along;
            // A short transverse connector is not a parallel street.
            if(end-start<7*along) continue;
            for(int sign:{-1,1}) for(int gap=1;gap<=6;++gap) {
                const int step=sign*across,offset=gap*step;
                auto overlaps=[&](int p) {
                    const int q=p+offset;
                    if(!axis[p] || !axis[q] || gap>widths[p]+widths[q]) return false;
                    return widths[q]>widths[p] || (widths[q]==widths[p] && sign<0);
                };
                for(int p=start;p<end;) {
                    if(!overlaps(p)) {p+=along;continue;}
                    const int first=p;
                    while(p<end && overlaps(p)) p+=along;
                    if(p-first<7*along) continue;
                    for(int cell=first;cell<p;cell+=along) {
                        if(m_Terrain[cell]!=Terrain::Road || m_RiverRoadLandings[cell]) continue;
                        if(axis[cell-step] && axis[cell-2*step]) continue;
                        axis[cell]=0;
                    }
                }
            }
        }
    }
    std::queue<int> ends;
    for(const auto& road:m_RoadCorridors)
        if(degree(index(road))<2) ends.push(index(road));
    while(!ends.empty()) {
        const int at=ends.front();ends.pop();
        if(!axis[at]) continue;
        axis[at]=0;
        for(int next:{at-1,at+1,at-kSide,at+kSide})
            if(axis[next] && degree(next)<2) ends.push(next);
    }
    m_RoadCorridors.erase(std::remove_if(m_RoadCorridors.begin(),m_RoadCorridors.end(),
        [&](const RoadCorridor& road){return !axis[index(road)];}),m_RoadCorridors.end());

    // A stamp at a T must end at the far edge of the through street.
    // Recover each arm's width from its own centreline, not from the
    // widest overlapping stamp at the junction.
    for(const auto& road:m_RoadCorridors) {
        const int at=index(road);
        axis[at]=(std::max)(int(axis[at]),road.halfWidth);
    }
    // Reclaimed paving remains available to pedestrians and old save migration.
    std::vector<unsigned char> kept(axis.size(),0);
    for(const auto& road:m_RoadCorridors) {
        const int at=index(road),r=road.halfWidth;
        for(int dy=-r;dy<=r;++dy) for(int dx=-r;dx<=r;++dx)
            kept[at+dy*kSide+dx]=1;
    }
    for(const auto& road:m_RoadCorridors) {
        const int at=index(road);
        for(int outward:{1,-1,kSide,-kSide}) {
            const int along=abs(outward)==1?kSide:1;
            if(axis[at+outward] || !axis[at-outward] ||
               !axis[at-along] || !axis[at+along]) continue;
            // Even-width roads use one fewer cell on the positive side.
            const int through=(std::max)(axis[at-along],axis[at+along])-(outward>0);
            const int branch=(std::max)(axis[at],axis[at-outward]);
            if(branch<=through) continue;
            for(int offset=-branch;offset<=branch;++offset) {
                const int base=at+offset*along;
                // Do not cut another through road or a bridge landing.
                if(!axis[base] || axis[base+outward]) continue;
                // Pavement touching the next street is not proof of a
                // connection. Reserve only the next centreline's own lanes.
                int limit=branch;
                for(int n=1;n<=branch+3;++n) {
                    const int other=base+n*outward;
                    if(!axis[other]) continue;
                    limit=(std::min)(limit,n-int(axis[other])-1);
                    break;
                }
                for(int depth=through+1;depth<=limit;++depth) {
                    const int cell=base+depth*outward;
                    if(axis[cell] || m_Terrain[cell]!=Terrain::Road) break;
                    kept[cell]=0;
                }
            }
        }
    }
    // At an elbow, join the two lane strips with a rectangle. A square
    // end cap on the wider approach protrudes past the narrower curb.
    for(const auto& road:m_RoadCorridors) {
        const int at=index(road);
        if(bool(axis[at-1])==bool(axis[at+1]) ||
           bool(axis[at-kSide])==bool(axis[at+kSide])) continue;
        const int sx=axis[at+1]?1:-1,sy=axis[at+kSide]?1:-1;
        const int h=axis[at+sx],v=axis[at+sy*kSide];
        const int radius=(std::max)({int(axis[at]),h,v});
        for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
            const int cell=at+y*kSide+x;
            if(!kept[cell] || m_Terrain[cell]!=Terrain::Road) continue;
            const bool inRow=y>=-h && y<h,inColumn=x>=-v && x<v;
            if(axis[cell] || (inRow && (x*sx>=0 || inColumn)) || (inColumn && y*sy>=0)) {
                // This strip is already even. A short run to a nearby
                // junction can otherwise trigger the straight-road trim.
                kept[cell]=2;
                continue;
            }
            // Preserve lanes belonging to another nearby street.
            bool shared=false;
            for(int step:{1,kSide}) for(int d=-3;d<=3;++d) {
                const int p=cell-d*step,along=step==1?kSide:1;
                if(p!=at && d>=-axis[p] && d<axis[p] &&
                   (axis[p-along] || axis[p+along])) shared=true;
            }
            if(!shared) kept[cell]=0;
        }
    }
    for(int at=0;at<int(kept.size());++at) {
        if(!m_RoadClasses[at] || kept[at] || m_Terrain[at]!=Terrain::Road) continue;
        m_RoadClasses[at]=0;
        if(!m_RailTiles[at]) m_SidewalkTiles[at]=1;
        m_FormerRoadEdges.push_back(at);
    }
    const auto reclaimed=m_FormerRoadEdges.size();
    for(int y=-kExtent+17;y<kExtent-17;++y) for(int x=-kExtent+17;x<kExtent-17;++x) {
        const int at=(y+kExtent)*kSide+x+kExtent;
        if(!m_RoadClasses[at] || kept[at]==2 || !IsPaintableRoad(x,y)) continue;
        auto trim=[&](int dx,int dy) {
            if(IsPaintableRoad(x+dx,y+dy)) return false;
            int width=1;
            while(width<=11 && IsPaintableRoad(x-width*dx,y-width*dy)) ++width;
            if(width<3 || width>11 || !(width&1)) return false;
            int length=1;
            for(int sign:{-1,1}) for(int n=1;n<=width+2;++n) {
                if(!IsPaintableRoad(x+sign*n*dy,y+sign*n*dx)) break;
                if(++length>width+2) return true;
            }
            return false;
        };
        if(trim(1,0) || trim(0,1)) m_FormerRoadEdges.push_back(at);
    }
    // At a crossing the two original strips overlap at their outer corner.
    // Neither axis can measure that corner until both adjoining edges are known.
    std::vector<int> corners;
    const auto trimmed=m_FormerRoadEdges.begin()+reclaimed;
    for(auto it=trimmed;it!=m_FormerRoadEdges.end();++it) {
        const int edge=*it;
        const int at=edge-1;
        if(m_RoadClasses[at] && kept[at]!=2 &&
           std::binary_search(trimmed,m_FormerRoadEdges.end(),at+kSide) &&
           !std::binary_search(trimmed,m_FormerRoadEdges.end(),at))
            corners.push_back(at);
    }
    m_FormerRoadEdges.insert(m_FormerRoadEdges.end(),corners.begin(),corners.end());
    std::sort(m_FormerRoadEdges.begin(),m_FormerRoadEdges.end());
    for(int at:m_FormerRoadEdges) {
        m_RoadClasses[at]=0;
        if(m_Terrain[at]==Terrain::Road && !m_RailTiles[at]) m_SidewalkTiles[at]=1;
    }
}

void PrototypeWorld::GenerateStreetSurfaces(const std::vector<unsigned char>& occupied)
{
    // Pedestrian paving is generated from the completed streets and parcels.
    // It never crosses building/facility footprints or the river.
    m_SidewalkTiles.assign(kSide*kSide,0);
    // Keep the parcel layout and addresses stable. Collapse the unoccupied
    // middle cell by shifting the positive carriageway one cell inward.
    // Measure both axes before changing anything, so intersections stay linked.
    m_FormerRoadEdges.clear();
    RemoveRoadStubs(occupied);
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
                    !WorldContent::WithinCoastalSetback(float(x),float(y),.75f,m_Layout) &&
                    !m_BuildingFootprints[cell] &&
                    !m_FacilityFootprints[cell] &&
                    !IsRiverWater(float(x),float(y)))
                    m_SidewalkTiles[cell]=1;
            }
    // Derive paint from the final asphalt footprint, including merged streets.
    // The canonical centre is the lower of the two middle cells for even widths.
    m_RoadPaintSegments.clear();

    auto run=[&](int x,int y,int dx,int dy) {
        int length=0;
        while(length<16 && IsPaintableRoad(x+dx*(length+1),y+dy*(length+1))) ++length;
        return length;
    };
    for(int y=-kExtent+17;y<kExtent-17;++y)
        for(int x=-kExtent+17;x<kExtent-17;++x) {
            const int cell=(y+kExtent)*kSide+x+kExtent;
            if(!IsPaintableRoad(x,y) || !m_RoadClasses[cell]) continue;
            const int left=run(x,y,-1,0),right=run(x,y,1,0);
            const int back=run(x,y,0,-1),front=run(x,y,0,1);
            const int widthX=left+right+1,widthY=back+front+1;
            const bool alongX=widthY>=2 && widthY<=11 && widthX>widthY+2;
            const bool alongY=widthX>=2 && widthX<=11 && widthY>widthX+2;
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
                    if(!IsPaintableRoad(tx,ty)) break;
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
    // Measure T and four-arm junction interiors; no road paint belongs here.
    m_JunctionTiles.assign(kSide*kSide,0);
    {
        std::vector<int> xPaint(kSide*kSide,-1),yPaint(kSide*kSide,-1);
        for(size_t i=0;i<m_RoadPaintSegments.size();++i) {
            const auto& road=m_RoadPaintSegments[i];
            // Even streets are centred half a cell below the original axis.
            const int cell=(int(ceilf(road.y))+kExtent)*kSide+int(ceilf(road.x))+kExtent;
            (road.alongX?xPaint:yPaint)[cell]=int(i);
        }
        std::vector<unsigned char> done(kSide*kSide,0);
        for(const RoadCorridor& corridor:m_RoadCorridors) {
            const int x=corridor.x,y=corridor.y,cell=(y+kExtent)*kSide+x+kExtent;
            if(done[cell] || !IsPaintableRoad(x,y)) continue;done[cell]=1;
            auto arm=[&](int dx,int dy) {
                for(int step=2;step<=16;++step) {
                    const int ax=x+dx*step,ay=y+dy*step;
                    if(abs(ax)>=kExtent-1 || abs(ay)>=kExtent-1 || !IsPaintableRoad(ax,ay)) return -1;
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
            for(int dy=-int(floorf(halfY));dy<int(ceilf(halfY));++dy)
                for(int dx=-int(floorf(halfX));dx<int(ceilf(halfX));++dx) {
                    const int tx=x+dx,ty=y+dy;
                    if(IsPaintableRoad(tx,ty)) m_JunctionTiles[(ty+kExtent)*kSide+tx+kExtent]=1;
                }
        }
    }
    m_CrosswalkTiles.assign(kSide*kSide,0);
    for(auto& paint:m_RoadPaintSegments) {
        const int x=int(floorf(paint.x+.5f)),y=int(floorf(paint.y+.5f));
        const int cell=(y+kExtent)*kSide+x+kExtent;
        if(m_JunctionTiles[cell]) {
            paint.nearJunction=true;paint.crossingDirection=0;
        }
        if(paint.crossingDirection)
            m_CrosswalkTiles[(int(floorf(paint.y))+kExtent)*kSide+int(floorf(paint.x))+kExtent]=1;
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
}

void PrototypeWorld::GenerateBridgeSpans()
{
    // Convert connected water crossings into continuous deck bands.
    // The terrain tiles remain authoritative for navigation; spans are the
    // visual surface and railing path, including smoothed diagonal edges.
    m_BridgeRunTiles.assign(kSide*kSide,0);
    m_BridgeApproachPaving.assign(kSide*kSide,0);
    m_BridgeSpans.clear();
    struct RoadSection { float center=0.f,halfWidth=0.f; };
    std::vector<std::vector<size_t>> roadPaintByStation[2] = {
        std::vector<std::vector<size_t>>(kSide),std::vector<std::vector<size_t>>(kSide)};
    for(size_t i=0;i<m_RoadPaintSegments.size();++i) {
        const auto& paint=m_RoadPaintSegments[i];
        const int station=int(paint.alongX?paint.x:paint.y);
        roadPaintByStation[paint.alongX][station+kExtent].push_back(i);
    }
    std::vector<unsigned char> replacedBridgePaint(m_RoadPaintSegments.size(),0);
    std::vector<RoadPaintSegment> bridgePaint;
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
            std::vector<int> roadLow(count,kExtent),roadHigh(count,-kExtent),roadClass(count,0);
            for(int cell:component)
            {
                const int px=cell%kSide-kExtent,py=cell/kSide-kExtent;
                const int index=(alongX?px:py)-first;
                const float lateral=float(alongX?py:px);
                low[index]=(std::min)(low[index],lateral-0.5f);
                high[index]=(std::max)(high[index],lateral+0.5f);
                if(m_RoadClasses[cell]) {
                    roadLow[index]=(std::min)(roadLow[index],int(lateral));
                    roadHigh[index]=(std::max)(roadHigh[index],int(lateral));
                    roadClass[index]=(std::max)(roadClass[index],int(m_RoadClasses[cell]));
                }
                m_BridgeRunTiles[cell]=1;
            }
            const auto roadAt=[&](int station,int lateral) {
                return alongX?IsPaintableRoad(station,lateral):IsPaintableRoad(lateral,station);
            };
            const auto tileAt=[&](int station,int lateral) {
                return alongX?GetTerrain(station,lateral):GetTerrain(lateral,station);
            };
            const auto bridgeCell=[&](int station,int lateral) {
                const int x=alongX?station:lateral,y=alongX?lateral:station;
                return (y+kExtent)*kSide+x+kExtent;
            };
            const auto supportsRoadSection=[&](int station,const RoadSection& section) {
                const int low=int(std::ceil(section.center-section.halfWidth));
                const int high=int(std::floor(section.center+section.halfWidth));
                for(int lateral=low;lateral<=high;++lateral)
                    if(!roadAt(station,lateral)) return false;
                return true;
            };
            std::vector<RoadSection> sections(count);
            for(int begin=0;begin<count;) {
                if(!roadClass[begin]) { ++begin;continue; }
                int end=begin;
                while(end+1<count && roadClass[end+1]) ++end;
                int wetLow=roadLow[begin],wetHigh=roadHigh[begin];
                for(int index=begin;index<=end;++index) {
                    wetLow=(std::min)(wetLow,roadLow[index]);
                    wetHigh=(std::max)(wetHigh,roadHigh[index]);
                }
                const RoadSection wetSection={(wetLow+wetHigh)*.5f,(wetHigh-wetLow+1)*.5f};
                struct Approach { RoadSection section;int distance; };
                std::vector<Approach> approaches[2];
                for(int bank=0;bank<2;++bank) for(int distance=1;distance<=8;++distance) {
                    const int approachStation=first+(bank==0?begin-distance:end+distance);
                    if(std::abs(approachStation)>=kExtent) break;
                    for(size_t paintIndex:roadPaintByStation[alongX][approachStation+kExtent]) {
                        const auto& paint=m_RoadPaintSegments[paintIndex];
                        if(paint.nearJunction || paint.crossingDirection) continue;
                        const float center=alongX?paint.y:paint.x;
                        if(center-paint.halfWidth>wetLow-.5f || center+paint.halfWidth<wetHigh+.5f) continue;
                        const int middle=int(floorf(center+.5f));
                        if(tileAt(approachStation,middle)!=Terrain::Road) continue;
                        bool connected=true;
                        for(int along=(std::min)(first+begin,approachStation);
                            along<=(std::max)(first+end,approachStation);++along) {
                            if(!roadAt(along,middle)) { connected=false;break; }
                        }
                        const RoadSection section={center,paint.halfWidth};
                        for(int index=begin;connected && index<=end;++index)
                            connected=supportsRoadSection(first+index,section);
                        if(connected) approaches[bank].push_back({section,distance});
                    }
                }
                RoadSection deck=wetSection;
                float bestCost=(std::numeric_limits<float>::max)();
                for(int bank=0;bank<2;++bank) for(const auto& approach:approaches[bank]) {
                    int oppositeDistance=10;
                    for(const auto& opposite:approaches[1-bank]) {
                        if(approach.section.center!=opposite.section.center ||
                           approach.section.halfWidth!=opposite.section.halfWidth) continue;
                        oppositeDistance=opposite.distance;
                        break;
                    }
                    // Prefer the continuous cross-section recorded on both banks.
                    const float cost=approach.distance+oppositeDistance+
                        std::abs(approach.section.center-wetSection.center)*2.f+
                        std::abs(approach.section.halfWidth-wetSection.halfWidth);
                    if(cost<bestCost) { deck=approach.section;bestCost=cost; }
                }
                for(int index=begin;index<=end;++index) sections[index]=deck;
                // Carry the road section through each straight land approach.
                // Surplus pavement becomes sidewalk up to the next crossing or junction.
                for(int direction:{-1,1}) for(int station=first+(direction<0?begin:end)+direction;
                    std::abs(station)<kExtent;station+=direction) {
                    if(std::abs(station)>=kExtent || tileAt(station,int(floorf(deck.center+.5f)))!=Terrain::Road ||
                       !supportsRoadSection(station,deck)) break;
                    size_t match=m_RoadPaintSegments.size();
                    float closest=deck.halfWidth;
                    for(size_t paintIndex:roadPaintByStation[alongX][station+kExtent]) {
                        const auto& paint=m_RoadPaintSegments[paintIndex];
                        const float lateral=std::abs((alongX?paint.y:paint.x)-deck.center);
                        if(lateral<closest) {match=paintIndex;closest=lateral;}
                    }
                    if(match==m_RoadPaintSegments.size()) break;
                    const auto& paint=m_RoadPaintSegments[match];
                    if(paint.nearJunction || paint.crossingDirection || replacedBridgePaint[match]) break;
                    if(closest==0.f && paint.halfWidth==deck.halfWidth) continue;
                    const float center=alongX?paint.y:paint.x;
                    const int firstPaved=int(std::ceil(center-paint.halfWidth));
                    const int lastPaved=int(std::floor(center+paint.halfWidth));
                    const float lowEdge=deck.center-deck.halfWidth,highEdge=deck.center+deck.halfWidth;
                    bool ordinaryStreet=true;
                    // Crossing and stop-line polygons extend beyond the marked row.
                    for(int adjacent:{station-1,station+1}) {
                        for(size_t paintIndex:roadPaintByStation[alongX][adjacent+kExtent]) {
                            const auto& stripe=m_RoadPaintSegments[paintIndex];
                            const float stripeCenter=alongX?stripe.y:stripe.x;
                            if(stripe.crossingDirection && std::abs(stripeCenter-center)<paint.halfWidth) {
                                ordinaryStreet=false;
                                break;
                            }
                        }
                    }
                    if(!ordinaryStreet) break;
                    for(int lateral=firstPaved;lateral<=lastPaved;++lateral) {
                        const int cell=bridgeCell(station,lateral);
                        if(tileAt(station,lateral)!=Terrain::Road || m_JunctionTiles[cell] || m_RailTiles[cell]) {
                            ordinaryStreet=false;
                            break;
                        }
                    }
                    if(!ordinaryStreet) break;
                    for(int lateral=firstPaved;lateral<=lastPaved;++lateral)
                        if(lateral<lowEdge || lateral>highEdge)
                            m_BridgeApproachPaving[bridgeCell(station,lateral)]=1;
                    replacedBridgePaint[match]=1;
                    bridgePaint.push_back({alongX?float(station):deck.center,
                        alongX?deck.center:float(station),deck.halfWidth,alongX,false,0,false,true});
                }
                begin=end+1;
            }
            for(int index=0;index<count;++index)
            {
                // A four-connected component cannot skip an axis column.
                float lowerA=index==0?low[index]:
                    (low[index-1]+low[index])*0.5f-0.30f;
                float upperA=index==0?high[index]:
                    (high[index-1]+high[index])*0.5f+0.30f;
                float lowerB=index==count-1?low[index]:
                    (low[index]+low[index+1])*0.5f-0.30f;
                float upperB=index==count-1?high[index]:
                    (high[index]+high[index+1])*0.5f+0.30f;
                const float axisA=float(first+index)-0.5f;
                const float axisB=float(first+index)+0.5f;
                BridgeSpan span={};
                span.vehicle=roadClass[index]!=0;
                span.shoulderSides=3u;
                if(span.vehicle) {
                    const auto profile=sections[index];
                    lowerA=lowerB=profile.center-profile.halfWidth;
                    upperA=upperB=profile.center+profile.halfWidth;
                    const int station=first+index;
                    // Keep deck rails and optical strips out of live road arms.
                    const int outerLow=int(std::ceil(lowerA-.5f));
                    const int outerHigh=int(std::floor(upperA+.5f));
                    for(int step=-1;step<=1;++step) {
                        if(roadAt(station+step,outerHigh) && !m_BridgeApproachPaving[bridgeCell(station+step,outerHigh)])
                            span.shoulderSides&=~1u;
                        if(roadAt(station+step,outerLow) && !m_BridgeApproachPaving[bridgeCell(station+step,outerLow)])
                            span.shoulderSides&=~2u;
                    }
                    const float paintX=alongX?float(station):profile.center;
                    const float paintY=alongX?profile.center:float(station);
                    const int paintCell=(int(floorf(paintY+.5f))+kExtent)*kSide+
                        int(floorf(paintX+.5f))+kExtent;
                    bool nearJunction=m_JunctionTiles[paintCell]!=0;
                    bool crossing=false;
                    for(size_t paintIndex:roadPaintByStation[alongX][station+kExtent]) {
                        const auto& paint=m_RoadPaintSegments[paintIndex];
                        const float center=alongX?paint.y:paint.x;
                        if(std::abs(center-profile.center)>=(std::min)(paint.halfWidth,profile.halfWidth)) continue;
                        if(paint.crossingDirection) { crossing=true;continue; }
                        nearJunction=nearJunction || paint.nearJunction;
                        replacedBridgePaint[paintIndex]=1;
                    }
                    if(!crossing) bridgePaint.push_back({paintX,paintY,profile.halfWidth,alongX,nearJunction,0,true});
                }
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
    if(!bridgePaint.empty()) {
        size_t retained=0;
        for(size_t i=0;i<m_RoadPaintSegments.size();++i)
            if(!replacedBridgePaint[i]) m_RoadPaintSegments[retained++]=m_RoadPaintSegments[i];
        m_RoadPaintSegments.resize(retained);
        m_RoadPaintSegments.insert(m_RoadPaintSegments.end(),bridgePaint.begin(),bridgePaint.end());
    }
}

void PrototypeWorld::PopulateStartingSettlements()
{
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
            if(site.type==TypeId(FacilityType::PublicShelter) && distance<best) {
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
            if(site.type==TypeId(FacilityType::CommonStorage) && distance<best) {best=distance;village.storage=i;}
        }
        best=1e30f;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const Facility& site=m_Facilities[i];
            if(site.district<m_Cities[city].firstDistrict ||
               site.district>=m_Cities[city].firstDistrict+m_Cities[city].districtCount) continue;
            const float dx=float(site.x-village.hubX),dy=float(site.y-village.hubY);
            const float distance=dx*dx+dy*dy;
            if(site.type==TypeId(FacilityType::FoodProcessing) && distance<best) {best=distance;village.kitchen=i;}
        }
        m_Villages.push_back(village);
        for(int role=0;role<3;++role) {
            ResidentNpc resident={};
            resident.village=city;resident.role=role;
            resident.isLegacy=city==m_StartCity && role==2;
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
    for(auto& npc:m_Residents) {
        float houseDistance=1e30f;
        for(int i=0;i<int(m_Buildings.size());++i) {
            const auto& b=m_Buildings[i];
            if(b.appearance!=TypeId(FacilityType::DetachedResidence) || MonitoringCityForDistrict(b.district)!=npc.village) continue;
            const float distance=std::hypot(npc.worldX-b.x,npc.worldY-b.y);
            if(distance>=houseDistance) continue;
            const int address=int(m_Facilities.size())+i;
            if(std::any_of(m_Residents.begin(),m_Residents.end(),[&](const ResidentNpc& other){return other.home==address;})) continue;
            houseDistance=distance; npc.home=address;
        }
    }
    // Populate occupied districts at separate, existing addresses. Preserve starter NPC indices.
    std::array<bool,sizeof(kDistricts)/sizeof(kDistricts[0])> inhabited{};
    for(const auto& npc:m_Residents) if(npc.home>=0) inhabited[GetWorkSite(npc.home).district]=true;
    for(int i=0;i<int(m_Buildings.size());++i) {
        const auto& b=m_Buildings[i];
        if(inhabited[b.district] || b.appearance!=TypeId(FacilityType::DetachedResidence)) continue;
        ResidentNpc npc{};
        npc.home=int(m_Facilities.size())+i;
        const auto door=GetWorkSite(npc.home).access;
        if(!CanWalk(float(door[0]),float(door[1]))) continue;
        npc.village=MonitoringCityForDistrict(b.district);
        npc.role=b.number%3;
        npc.worldX=npc.goalX=float(door[0]);
        npc.worldY=npc.goalY=float(door[1]);
        m_Residents.push_back(npc);
        inhabited[b.district]=true;
    }
    for(auto& npc:m_Residents) {
        const bool localLife=m_Layout>=WorldContent::LayoutVersion::Rebuild && npc.home>=0;
        WalkTile origin={{int(std::lround(npc.worldX)),int(std::lround(npc.worldY))}};
        int homeDistrict=-1;
        if(localLife) {
            const auto home=GetWorkSite(npc.home);
            origin=home.access;
            homeDistrict=home.district;
            if(npc.village!=m_StartCity) {
                npc.worldX=npc.goalX=float(origin[0]);
                npc.worldY=npc.goalY=float(origin[1]);
            }
        }
        std::vector<std::pair<float,int>> fields;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const auto& f=m_Facilities[i];
            if(f.type!=TypeId(FacilityType::CropProduction) || MonitoringCityForDistrict(f.district)!=npc.village) continue;
            const float distance=std::hypot(float(origin[0]-f.x),float(origin[1]-f.y))+
                (localLife && f.district!=homeDistrict?float(kSide):0.f);
            fields.emplace_back(distance,i);
        }
        std::sort(fields.begin(),fields.end());
        for(const auto& candidate:fields) {
            const auto door=GetWorkSite(candidate.second).access;
            if(localLife && VillagePath(origin,door).empty() && VillagePath(origin,door,100).empty()) continue;
            npc.field=candidate.second;
            break;
        }
    }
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

void PrototypeWorld::OpenStreetMap()
{
    if(m_MapOpen) {DismissDialogue();return;}
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_Recipe>=0) return;
    SetDialogue(L"생활권 지도");
    m_MapOpen=true;
    auto& map=m_StreetMap;
    map.first=0;map.choosing=false;
    map.x=m_PlayerX;map.y=m_PlayerY;
    BuildPlaces(map.places);
    map.records=map.places;
    ChangeMapPage(0);
}

bool PrototypeWorld::SiteInspected(int index) const
{
    const int count=int(m_Facilities.size());
    if(index<0 || index>=count+int(m_Buildings.size())) return false;
    return index<count?m_Facilities[index].inspected:m_Buildings[index-count].inspected;
}

void PrototypeWorld::LearnAddress(int resident)
{
    if(resident<0 || resident>=int(m_Residents.size())) return;
    auto& n=m_Residents[resident];
    if(n.home<0 || n.addressKnown) return;
    n.addressKnown=true;
    m_MapDirty=true;
}

void PrototypeWorld::BuildPlaces(std::vector<MapPlace>& places)
{
    places.clear();
    const auto wide=[](const std::string& text) {
        const int size=MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,nullptr,0);
        std::wstring result(size,L'\0');
        if(size) {
            MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,&result[0],size);
            result.pop_back();
        }
        return result;
    };
    const auto add=[&](WalkTile p,const std::wstring& name,const std::wstring& address,MapKind kind,int site=-1) {
        const float x=float(p[0]),y=float(p[1]);
        places.push_back({x,y,WorldContent::TilesToMetres(std::hypot(x-m_PlayerX,y-m_PlayerY)),name,address,kind,site});
    };
    const int home=PlayerHome();
    std::map<int,int> furnitureTotals;
    for(const auto& box:m_Containers)
        for(int n:box.second.items) furnitureTotals[box.first.first/17]+=n;
    const auto storedAt=[&](int site) {
        const auto found=m_PlayerLockers.find(site);
        int total=0;
        if(found!=m_PlayerLockers.end()) for(int n:found->second) total+=n;
        auto at=furnitureTotals.find(site);
        if(at!=furnitureTotals.end()) total+=at->second;
        return total>0?L"보관 "+std::to_wstring(total)+L"개 · ":std::wstring{};
    };
    if(home>=0) add(WorkAccess(home),L"내 거처",storedAt(home)+wide(WorkSiteAddress(home)),Residence,home);
    add(m_WaterPoint,L"공동 급수 설비",L"시작 생활권",WaterSource);
    const auto firstLocal=places.size();
    // A moving vehicle is never offered as a stationary destination.
    if(!TransitOpen()) {
        int closest=-1;
        float best=1.e9f;
        for(int i=0;i<int(m_Cars.size());++i) {
            const auto& car=m_Cars[i];
            if(car.passenger!=EmptyCar) continue;
            const float distance=std::hypot(m_PlayerX-car.X(),m_PlayerY-car.Y());
            if(distance<best) {best=distance;closest=i;}
        }
        if(closest>=0) add(m_Cars[closest].tile,L"공공 자율주행차",
            L"주행 가능 "+std::to_wstring(int(m_Cars[closest].fuel))+L" m",Shuttle);
    }
    for(const auto& o:m_NeighborhoodWater)
        if(o.placed && std::hypot(o.access[0]-m_PlayerX,o.access[1]-m_PlayerY)<=kNeighborhoodWaterRange)
            add(o.access,L"동네 급수소",wide(DistrictName(o.district)),WaterSource);
    const int count=int(m_Facilities.size());
    std::map<int,int> homes;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& n=m_Residents[i];
        if(n.home>=0 && n.home!=home && n.IsAutonomous() && (n.addressKnown || SiteInspected(n.home)))
            homes[n.home]=i;
    }
    for(const auto& entry:homes)
        add(WorkAccess(entry.first),wide(ResidentGivenName(entry.second))+L"의 집",wide(WorkSiteAddress(entry.first)),Neighbor,entry.first);
    for(int i=0;i<count+int(m_Buildings.size());++i) {
        if(i==home) continue;
        const bool known=SiteInspected(i);
        if(homes.count(i)) continue;
        const auto stock=storedAt(i);
        const bool identified=known || i==m_LocalWorkshop || i==m_LocalField;
        if(!identified && stock.empty()) continue;
        const auto site=GetWorkSite(i);
        add(site.access,identified?wide(kSites[site.type].name):L"개인 보관함",stock+wide(WorkSiteAddress(i)),known?Survey:Landmark,i);
    }
    std::stable_sort(places.begin()+firstLocal,places.end(),
        [](const auto& a,const auto& b){return a.metres<b.metres;});
}

bool PrototypeWorld::UpdateMiniMap()
{
    auto& m=m_MiniMap;
    if(!m_MapDirty && !m.pixels.empty() && std::abs(m.x-m_PlayerX)<.23f && std::abs(m.y-m_PlayerY)<.23f)
        return false;
    // Refresh the POI list only when the record changes or the player leaves its catchment.
    if(m_MapDirty || m.places.empty() || std::hypot(m_PlayerX-m.originX,m_PlayerY-m.originY)>10.f) {
        BuildPlaces(m.places);
        m.originX=m_PlayerX;m.originY=m_PlayerY;
    }
    m_MapDirty=false;
    m.x=m_PlayerX;m.y=m_PlayerY;
    DrawMapRaster(m.pixels,MiniMap::Width,MiniMap::Height,m.x,m.y,m.scale);
    return true;
}

void PrototypeWorld::ChangeMapPage(int step)
{
    if(!m_MapOpen) return;
    auto& map=m_StreetMap;
    using M=StreetMap;
    if(map.choosing) return;
    const int first=map.first+step*M::Rows;
    if(first<0 || first>=int(map.places.size())) return;
    map.first=first;
    // Each page starts around the player, independent of the previous pan.
    map.x=m_PlayerX;map.y=m_PlayerY;
    float span=42.f;
    for(int i=first;i<(std::min)(int(map.places.size()),first+M::Rows);++i) {
        const float dx=map.places[i].x-map.x,dy=map.places[i].y-map.y;
        span=fmaxf(span,fmaxf(fabsf(dx+dy),fabsf(dx-dy)*M::Height/M::Width));
    }
    map.tileScale=(M::Height*.5f-18.f)/span;
    if(!TransitOpen()) RefreshMapCanvas();
    else ++m_BagRevision;
}

void PrototypeWorld::RefreshMapCanvas()
{
    if(!MapCanvasOpen()) return;
    auto& m=m_StreetMap;
    m.x=fmaxf(-float(kWorldExtent),fminf(float(kWorldExtent),m.x));
    m.y=fmaxf(-float(kWorldExtent),fminf(float(kWorldExtent),m.y));
    if(TransitOpen()) {
        ShowTransitMap(MapZoom::Refresh);
        return;
    }
    DrawMapRaster(m.pixels,StreetMap::Width,StreetMap::Height,m.x,m.y,m.tileScale);
    DrawBuildingLayer(m_Destination);
    DrawMapPin(m_Destination);
    ++m_BagRevision;
}

void PrototypeWorld::MoveMap(float du,float dv)
{
    if(!MapCanvasOpen() || (du==0.f && dv==0.f)) return;
    auto& m=m_StreetMap;
    // Inverse of the two isometric pixel axes. The map follows the drag.
    const float right=du*StreetMap::Width*.5f/m.tileScale;
    const float down=dv*StreetMap::Height*.5f/m.tileScale;
    m.x+=down-right;m.y+=down+right;
    RefreshMapCanvas();
}

void PrototypeWorld::ZoomMapAt(float u,float v,float steps)
{
    if(!MapCanvasOpen() || steps==0.f || u<0 || u>=1 || v<0 || v>=1) return;
    auto& m=m_StreetMap;
    const float overview=(StreetMap::Height/2-6.f)/(2*kWorldExtent);
    const float next=fmaxf(overview,fminf(16.f,m.tileScale*std::exp2(steps/3.f)));
    if(next==m.tileScale) return;
    const float delta=.5f*(1.f/m.tileScale-1.f/next);
    const float right=(u-.5f)*StreetMap::Width*delta,up=(.5f-v)*StreetMap::Height*delta;
    m.x+=up+right;m.y+=up-right;
    m.tileScale=next;
    RefreshMapCanvas();
}

void PrototypeWorld::CenterMap()
{
    if(!MapCanvasOpen()) return;
    m_StreetMap.x=m_PlayerX;m_StreetMap.y=m_PlayerY;
    m_StreetMap.tileScale=3.f;
    RefreshMapCanvas();
}

void PrototypeWorld::DrawMapRaster(std::vector<unsigned>& pixels,int width,int height,float cx,float cy,float scale) const
{
    pixels.resize(width*height);
    for(int v=0;v<height;++v) for(int u=0;u<width;++u) {
        const float right=(u-width/2)*.5f/scale,up=(height/2-v)*.5f/scale;
        const int x=int(std::lround(cx+up+right)),y=int(std::lround(cy+up-right));
        unsigned color=0x27393c;
        switch(GetTerrain(x,y)) {
            case Terrain::Bridge:
            case Terrain::Road: {
                const int at=(y+kExtent)*kSide+x+kExtent;
                if(!m_RoadClasses[at] || m_BridgeApproachPaving[at]) color=0x394649;
                else color=m_Terrain[at]==Terrain::Bridge?0x94a397:0x5a7073;
                break;
            }
            case Terrain::Water: color=0x194f6c;break;
            case Terrain::Field: color=0x515941;break;
            case Terrain::Forest: color=0x23483e;break;
            case Terrain::Ruin: color=0x394649;break;
            case Terrain::Mountain: color=0x484746;break;
            default: break;
        }
        pixels[v*width+u]=color;
    }
    // Keep narrow streets visible at overview scale on every map.
    if(scale<1.f) for(const auto& r:m_RoadPaintSegments) {
        const int u=width/2+int(std::lround((r.x-r.y-cx+cy)*scale));
        const int v=height/2-int(std::lround((r.x+r.y-cx-cy)*scale));
        if(u>=0 && v>=0 && u<width && v<height)
            pixels[v*width+u]=r.bridgeDeck?0x94a397:0x5a7073;
    }
}

// Draw and pick the same projected floor geometry. No nearest-building fallback:
// an alley, an open courtyard or a street remains a free waypoint.
void PrototypeWorld::DrawBuildingLayer(const MapPlace& selected)
{
    auto& m=m_StreetMap;
    constexpr int w=StreetMap::Width,h=StreetMap::Height;
    m.buildingAt.assign(w*h,-1);
    const int facilities=int(m_Facilities.size()),count=facilities+int(m_Buildings.size());
    std::vector<unsigned> colors(count,0);
    for(const auto& p:m.records) if(p.site>=0 && p.site<count)
        colors[p.site]=p.kind==Residence?0x60e6c4:p.kind==Neighbor?0x91c9ec:0xe3d9b8;
    const float nearby=float(VisibleTileRadius());
    for(int i=0;i<count;++i) {
        const bool facility=i<facilities;
        const auto site=GetWorkSite(i);
        if(!colors[i] && i!=selected.site &&
           (fabsf(site.x-m_PlayerX)>nearby || fabsf(site.y-m_PlayerY)>nearby)) continue;
        const int model=facility?ModularBuildings::ForFacility(site.type):m_Buildings[i-facilities].model;
        if(model<0) continue;
        const int fx=facility?0:m_Buildings[i-facilities].facingX;
        const int fy=facility?-1:m_Buildings[i-facilities].facingY;
        const auto size=ModularBuildings::Envelope(model);
        const float radius=(size.x+size.y)*.5f/WorldContent::kTileMetres*m.tileScale+1.f;
        const float cx=w/2+((site.x-m.x)-(site.y-m.y))*m.tileScale;
        const float cy=h/2-((site.x-m.x)+(site.y-m.y))*m.tileScale;
        const int x0=(std::max)(0,int(floorf(cx-radius))),x1=(std::min)(w-1,int(ceilf(cx+radius)));
        const int y0=(std::max)(0,int(floorf(cy-radius))),y1=(std::min)(h-1,int(ceilf(cy+radius)));
        const float factor=WorldContent::kTileMetres*.5f/m.tileScale;
        for(int v=y0;v<=y1;++v) for(int u=x0;u<=x1;++u) {
            const float dx=((cy-v)+(u-cx))*factor,dy=((cy-v)-(u-cx))*factor;
            if(!WorldContent::OrdinaryBuildingContainsPoint(model,fx,fy,dx,dy)) continue;
            m.buildingAt[v*w+u]=i;
        }
    }
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        const int k=y*w+x,id=m.buildingAt[k];
        if(id<0) continue;
        const bool border=x==0 || x==w-1 || y==0 || y==h-1 || m.buildingAt[k-1]!=id ||
            m.buildingAt[k+1]!=id || m.buildingAt[k-w]!=id || m.buildingAt[k+w]!=id;
        const unsigned fill=id==selected.site?0xffbb61:colors[id]?colors[id]:0x94a8af;
        m.pixels[k]=border?((fill>>1)&0x7f7f7f):fill;
    }
}

PrototypeWorld::MapPlace PrototypeWorld::BuildingPin(int site)
{
    for(const auto& known:m_StreetMap.records) if(known.site==site) return known;
    const auto entry=WorkAccess(site);
    return {float(entry[0]),float(entry[1]),WorldContent::TilesToMetres(std::hypot(m_PlayerX-entry[0],m_PlayerY-entry[1])),
        L"미확인 건물",L"출입구까지 안내",Landmark,site};
}

void PrototypeWorld::DrawMapPin(const MapPlace& selected)
{
    if(selected.name.empty()) return;
    auto& m=m_StreetMap;
    constexpr int w=StreetMap::Width,h=StreetMap::Height;
    float x=selected.x,y=selected.y;
    if(selected.site>=0) {
        const auto s=GetWorkSite(selected.site);
        x=float(s.x);y=float(s.y);
    }
    const int cx=w/2+int(std::lround(((x-m.x)-(y-m.y))*m.tileScale));
    const int cy=h/2-int(std::lround(((x-m.x)+(y-m.y))*m.tileScale));
    for(int v=-22;v<=1;++v) for(int u=-10;u<=10;++u) {
        if(cx+u<0 || cx+u>=w || cy+v<0 || cy+v>=h) continue;
        const int r=u*u+(v+12)*(v+12);
        const bool tip=v>=-10 && 3*abs(u)<=2*(1-v);
        if(r>100 && !tip) continue;
        const bool inner=r<=64 || (v>=-10 && 3*abs(u)<=2*(-v-2));
        m.pixels[(cy+v)*w+cx+u]=r<=10?0x233239:inner?0xffb654:0x142329;
    }
}

void PrototypeWorld::SelectMapPlace(int row)
{
    if(!m_MapOpen || row<-1 || row>=StreetMap::Rows) return;
    if(TransitOpen()) {SelectTransit(row);return;}
    const int index=m_StreetMap.first+row;
    if(index>=int(m_StreetMap.places.size())) return;
    m_Destination=row<0?MapPlace{}:m_StreetMap.places[index];
    m_MapDirty=true;
    DismissDialogue();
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
std::string PrototypeWorld::ResourceStatus(const HarvestStock& site,const ResourceRule& rule) const
{
    if(rule.item<0) return "\n[채집] 입구에서 회수 가능한 기본 자원이 없다.";
    const bool renewed=rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt;
    const int remaining=renewed?rule.stock:(std::max)(0,rule.stock-site.resourceTaken);
    std::string status="\n[자원] "+std::string(kResourceNames[rule.item])+" "+std::to_string(remaining)+"/"+std::to_string(rule.stock);
    if(remaining==0)
        return status+(rule.renewal>0?" · 재생 대기 "+std::to_string(int(std::ceil((std::max)(0.f,site.resourceReadyAt-m_WorldSeconds))))+"초":" · 고갈, 자동 재생 없음");
    return status+(rule.tool?" · 기본 채굴 도구 필요":" · 맨손 수집 가능")+" · G 채집";
}
int PrototypeWorld::AvailableHarvest(HarvestStock& site,const ResourceRule& rule)
{
    if(rule.renewal>0 && site.resourceReadyAt>0 && m_WorldSeconds>=site.resourceReadyAt) {
        site.resourceTaken=0; site.resourceReadyAt=0.f;site.collected.fill(0);
    }
    return (std::min)(rule.amount,rule.stock-site.resourceTaken);
}

void PrototypeWorld::TakeHarvest(HarvestStock& site,const ResourceRule& rule,int amount)
{
    site.resourceTaken+=amount;
    if(rule.renewal>0 && site.resourceTaken>=rule.stock) site.resourceReadyAt=m_WorldSeconds+rule.renewal;
}

PrototypeWorld::CropAction PrototypeWorld::NextCropAction(const CropPlot& plot) const
{
    if(plot.stage==CropStage::Empty) return CropAction::Plant;
    if(m_WorldSeconds<plot.readyAt) return CropAction::Wait;
    return plot.stage==CropStage::Sprouting?CropAction::Water:CropAction::Harvest;
}

void PrototypeWorld::WaterCropPlot(CropPlot& plot,const ResourceRule& rule)
{
    plot.stage=plot.stage==CropStage::Empty?CropStage::Sprouting:CropStage::Growing;
    // Use the existing field's renewal duration as the total watered growth time.
    plot.readyAt=m_WorldSeconds+rule.renewal*.5f;
}

std::string PrototypeWorld::CropPlotStatus(const CropPlot& plot) const
{
    switch(NextCropAction(plot)) {
    case CropAction::Plant: return "빈 구획 · 종자와 물로 심기";
    case CropAction::Water: return "물 주기 필요";
    case CropAction::Harvest: return "수확 가능";
    case CropAction::Wait:
        return "성장 중 · " + std::to_string(int(std::ceil(plot.readyAt-m_WorldSeconds))) +
            (plot.stage==CropStage::Sprouting?"초 뒤 물 주기":"초 뒤 수확");
    }
    return {};
}

bool PrototypeWorld::TendPlayerCrop()
{
    const int index=FindNearbyFacility();
    if(index<0 || m_Facilities[index].type!=TypeId(FacilityType::CropProduction)) return false;
    auto& site=m_Facilities[index];
    const auto access=WorkAccess(index);
    const float dx=access[0]-m_PlayerX,dy=access[1]-m_PlayerY;
    bool reachable=m_Interior.model<0 && !m_PlayerUsesBuildingSurface &&
        std::hypot(dx,dy)<=WorldContent::MetresToTiles(1.5f);
    for(int step=1;step<=8 && reachable;++step)
        reachable=CanWalk(m_PlayerX+dx*step/8.f,m_PlayerY+dy*step/8.f);
    if(!reachable) {SetDialogue("[개인 재배] 재배 시설 입구로 이동하세요.");return true;}
    if(!site.inspected) {SetDialogue("[개인 재배] 먼저 Q로 재배 시설을 조사하세요.");return true;}

    auto& plot=site.playerCropPlot;
    const auto action=NextCropAction(plot);
    const auto rule=ResourceFor(site.type);
    if(action==CropAction::Wait) {SetDialogue("[개인 재배] "+CropPlotStatus(plot));return true;}
    if(action==CropAction::Water && DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds).rain>=.5f) {
        WaterCropPlot(plot,rule);
        SetDialogue("[빗물 관수] 빗물을 밭으로 흘려보냈습니다. 식수는 그대로입니다. "+CropPlotStatus(plot));
        return true;
    }
    if(action==CropAction::Harvest) {
        if(120-ResourceLoad()<rule.amount+1) {
            SetDialogue("[수확] 작물과 종자를 함께 담을 배낭 공간이 필요합니다.");
            return true;
        }
        m_Resources[ItemArt::Crop]+=rule.amount;
        ++m_Resources[ItemArt::Seed];
        plot={};
        SetDialogue("[수확] 작물 "+std::to_string(rule.amount)+"개와 종자 1개를 배낭에 넣었습니다.");
        m_FeedbackItem=ItemArt::Crop;
        return true;
    }
    if(action==CropAction::Plant && !m_Resources[ItemArt::Seed]) {
        if(site.seedCacheTaken) {SetDialogue("[파종] 종자가 없습니다. 작물 한 개에서 Ctrl+B로 종자를 골라낼 수 있습니다.");return true;}
        if(ResourceLoad()>=120) {SetDialogue("[종자 회수] 배낭이 가득 찼습니다.");return true;}
        site.seedCacheTaken=true;
        ++m_Resources[ItemArt::Seed];
        SetDialogue("[종자 회수] 종자 1개를 챙겼습니다. K로 재배 기록을 학습한 뒤 물과 함께 심으세요.");
        m_FeedbackItem=ItemArt::Seed;
        return true;
    }
    if(action==CropAction::Plant && !site.studied && !m_Knowledge[kSites[site.type].domain]) {
        SetDialogue("[파종] K로 재배 기록을 학습하세요.");
        return true;
    }
    const int water=m_Resources[ItemArt::RawWater]>0?ItemArt::RawWater:ItemArt::Water;
    if(!m_Resources[water]) {SetDialogue("[개인 재배] 원수 또는 식수 1회분이 필요합니다.");return true;}
    if(action==CropAction::Plant) --m_Resources[ItemArt::Seed];
    --m_Resources[water];
    if(water==ItemArt::Water) ++m_Resources[ItemArt::EmptyBottle];
    WaterCropPlot(plot,rule);
    SetDialogue((action==CropAction::Plant?"[파종] 종자 1개를 심고 물을 주었습니다. ":"[물 주기] 물 1회분을 사용했습니다. ")+
        CropPlotStatus(plot));
    return true;
}

namespace {
// The first slot is characteristic of the site. The others are drawn without
// replacement; the renewable harvest model has a separate, stable slot (1).
using SupplySet=std::array<int,6>;
SupplySet RoomStock(int type) {
    using namespace ItemArt;
    // Same order as FacilityCatalog. A room samples this list without replacement.
    static constexpr SupplySet stock[]={
        {{Ration,CleanCloth,Jacket,Pot,EmptyBottle,Battery}}, // DetachedResidence
        {{Fiber,Thread,Needle,Boots,Flashlight,Carrot}}, // SharedResidence
        {{Ration,Water,Battery,Flashlight,CleanCloth,Pot}}, // DailySupplyShop
        {{Crop,Potato,Carrot,Water,Grain,Pot}}, // TradeMarket
        {{Wood,BuildingMaterial,Scrap,Ration,Fiber,Water}}, // CommonStorage
        {{Medkit,Herb,Bandage,CleanCloth,Needle,Water}}, // HealthCenter
        {{Electronics,Record,Fiber,Cell,Water,Ration}}, // EducationArchive
        {{Herb,Grain,Potato,Carrot,Fiber,RawWater}}, // CropProduction
        {{Ration,Crop,Grain,Water,Potato,Carrot}}, // LivestockFood
        {{Ration,Flour,Bread,Pot,Fish,Grain}}, // FoodProcessing
        {{Water,CleanCloth,EmptyBottle,Workwear,Boots,RawWater}}, // PublicWash
        {{Record,Needle,Thread,CleanCloth,Workwear,Jacket}}, // TextileWorkshop
        {{MachinePart,Fuel,Scrap,Record,Water,Cell}}, // TransitTerminal
        {{Water,Ration,MedicalSupplies,Fiber,Record,Cell}}, // PublicShelter
        {{Electronics,Record,Fiber,Water,Ration,Cell}}, // CityAdministrationHall
        {{Cell,Electronics,Record,Fiber,Water,Ration}}, // CentralGovernmentOffice
        {{Electronics,Record,Cell,Water,Fiber,Wood}}, // NationalArchive
        {{Record,Cell,Electronics,MedicalSupplies,Water,Ration}}, // PoliceStation
        {{MedicalSupplies,Bandage,Flashlight,Battery,Boots,Water}}, // FireRescueStation
        {{Ration,Water,Fiber,MachinePart,Record,Cell}}, // PeacetimeGarrison
        {{MachinePart,Scrap,Wire,Electronics,Workwear,Cell}}, // FabricationRepairWorkshop
        {{Stone,Ore,BuildingMaterial,Scrap,Fuel,MachinePart}}, // MineralExtractionSorting
        {{Fiber,Wood,Scrap,Electronics,Stone,BuildingMaterial}}, // WasteResourceRecovery
        {{Ore,Scrap,MachinePart,Stone,Fuel,Record}}, // MetalRefiningAlloyPlant
        {{BuildingMaterial,Clay,Ore,Stone,Record,MachinePart}}, // AdvancedMaterialsPlant
        {{BuildingMaterial,Wood,Stone,Clay,MachinePart,Scrap}}, // ConstructionComponentsFactory
        {{MachinePart,Electronics,BuildingMaterial,Scrap,Record,Cell}}, // PrecisionPartsWorks
        {{MachinePart,BuildingMaterial,Scrap,Fuel,Cell,Electronics}}, // CivilAssemblyWorks
        {{Cell,Electronics,Wire,Glass,Flashlight,Battery}}, // ElectronicsOpticalWorks
        {{Electronics,Record,Cell,MachinePart,Scrap,BuildingMaterial}}, // MicrofabricationFactory
        {{Herb,Fiber,Water,Medkit,Record,Electronics}}, // BiomaterialsPharmaFactory
        {{Record,Electronics,Cell,MachinePart,Fiber,Scrap}}, // InformationElectronicsInstitute
        {{MachinePart,Record,Scrap,Electronics,BuildingMaterial,Cell}}, // MechanicalAppliedPhysicsInstitute
        {{Ore,Clay,Record,BuildingMaterial,MachinePart,Stone}}, // MaterialsNanotechnologyInstitute
        {{Record,Herb,RawWater,Crop,Fiber,Water}}, // LifeEnvironmentInstitute
        {{Fuel,Cell,Wire,Electronics,Battery,SpentBattery}}, // IntegratedPowerFacility
        {{Water,RawWater,EmptyBottle,Glass,Boots,Scrap}}, // IntegratedWaterFacility
        {{Record,Electronics,Cell,MachinePart,Scrap,Fiber}}, // TelecomExchangeControlStation
        {{Cell,Electronics,Record,Scrap,MachinePart,BuildingMaterial}}, // ComputeDataCenter
        {{Record,Electronics,Cell,Fiber,Scrap,MachinePart}}, // PublicBroadcastWarningStation
    };
    static_assert(sizeof(stock)/sizeof(*stock)==int(WorldContent::FacilityType::Count),"Supply coverage");
    return stock[type];
}

int SupplySurface(int type,int item) {
    using T=WorldContent::FacilityType;
    using namespace SupplyMesh;
    if(item==ItemArt::Medkit || item==ItemArt::MedicalSupplies || T(type)==T::HealthCenter ||
       T(type)==T::BiomaterialsPharmaFactory) return Clinic;
    if(item==ItemArt::Record) return Desk;
    if(T(type)==T::DetachedResidence || T(type)==T::SharedResidence) return Desk;
    if(T(type)>=T::FabricationRepairWorkshop || T(type)==T::TextileWorkshop) return Workbench;
    if(T(type)==T::DailySupplyShop || T(type)==T::TradeMarket ||
       (T(type)>=T::CommonStorage && T(type)<=T::FoodProcessing && T(type)!=T::EducationArchive)) return Counter;
    return Desk;
}

std::array<int,6> DecorPalette(int type)
{
    using T=WorldContent::FacilityType;
    using namespace SupplyMesh;
    switch(T(type)) {
    case T::HealthCenter: case T::BiomaterialsPharmaFactory:
        return {{Bed,Bed,Seats,Terminal,LockerBank,Bed}};
    case T::DailySupplyShop: case T::TradeMarket:
        return {{Register,Shelves,Shelves,Freight,Shelves,Planter}};
    case T::DetachedResidence: case T::SharedResidence:
        return {{Sofa,Books,ReadingTable,Terminal,LockerBank,Books}};
    case T::EducationArchive: case T::NationalArchive:
        return {{Books,Books,ReadingTable,Terminal,Books,ReadingTable}};
    case T::PublicShelter: case T::PeacetimeGarrison:
        return {{Bed,Bed,Freight,Seats,Shelves,Bed}};
    case T::PublicWash:
        return {{WashBasin,LockerBank,WashBasin,Seats,LockerBank,WashBasin}};
    case T::FoodProcessing:
        return {{Kitchen,Freight,Shelves,Kitchen,Freight,Kitchen}};
    case T::TransitTerminal:
        return {{Seats,Seats,Planter,Register,Planter,Seats}};
    case T::CommonStorage: case T::CropProduction: case T::LivestockFood:
        return {{Freight,Shelves,Freight,Freight,Register,Shelves}};
    case T::CityAdministrationHall: case T::CentralGovernmentOffice: case T::PoliceStation:
    case T::InformationElectronicsInstitute: case T::TelecomExchangeControlStation:
    case T::ComputeDataCenter: case T::PublicBroadcastWarningStation:
        return {{Terminal,Terminal,Books,Seats,Planter,Terminal}};
    default:
        return {{ToolDesk,ToolRack,Freight,ToolRack,ToolDesk,Terminal}};
    }
}
}

int PrototypeWorld::RoomKey() const
{
    const int site=HomeAddress(m_Interior);
    if(site<0 || m_PlayerFloor<0 || m_PlayerFloor>16) return -1;
    return site*17+m_PlayerFloor;
}

int PrototypeWorld::SupplyKey() const
{
    const int key=RoomKey();
    if(key<0 || IsPlayersHome(key/17) || HomeResident(key/17)>=0 || EstateAddress(key/17)) return -1;
    return key;
}

const std::vector<PrototypeWorld::RoomSupply>& PrototypeWorld::RoomSupplies() const
{
    PrepareRoom();
    return m_SupplyCache;
}

const std::vector<PrototypeWorld::RoomDecor>& PrototypeWorld::RoomDecorations() const
{
    PrepareRoom();
    return m_Decor;
}

void PrototypeWorld::PrepareRoom() const
{
    const int key=RoomKey();
    // A private address still has furniture even though its possessions cannot be looted.
    const bool occupied=key>=0 && SupplyKey()<0;
    const int cacheKey=occupied?key+0x10000000:key;
    if(cacheKey==m_DecorKey) return;
    m_DecorKey=cacheKey;
    BuildRoom(m_Interior,m_PlayerFloor,key,occupied,StarterItemsVisible(),
        m_Decor,m_SupplyCache,m_LootFixtures,m_ProductionDesk);
}

// Resident routing and the visible room use the same deterministic layout.
// Building a route must not replace the player's current furniture/pick cache.
void PrototypeWorld::BuildRoom(const InteriorTarget& room,int floorId,int key,bool occupied,bool starter,
    std::vector<RoomDecor>& decor,std::vector<RoomSupply>& supplies,
    std::vector<int>& fixtures,int& productionDesk) const
{
    productionDesk=-1;
    decor.clear();
    fixtures.clear();
    supplies.clear();
    if(key<0) return;
    const auto* layout=BuildingInterior::Get(room.model);
    const auto* model=ModularBuildings::Get(room.model);
    if(!layout || !model) return;
    using T=WorldContent::FacilityType;
    const int type=room.facility?m_Facilities[room.index].type:m_Buildings[room.index].appearance;
    const bool home=T(type)==T::DetachedResidence || T(type)==T::SharedResidence;
    const auto palette=DecorPalette(type);
    unsigned seed=WorldContent::UrbanHash(m_WorldSeed^unsigned(key+1)*2654435761u);
    auto draw=[&](unsigned bound) {
        seed=1664525u*seed+1013904223u;
        return (seed>>8)%bound;
    };
    const bool turned=room.facingX!=0;
    const float stepX=turned?1.95f:2.96f,stepY=turned?2.96f:1.95f;
    using namespace SupplyMesh;
    const int accent=palette[0]==Bed?WardCart:palette[0]==Sofa?SideTable:
        palette[0]==ToolDesk?Trolley:palette[0]==Register || palette[0]==Freight?Cartons:FileDrawers;
    // Fill rows first. Then search the remaining gaps for small supporting objects.
    // Occupancy is computed from the complete set of supplies, even after pickup.
    const auto fits=[&](CameraProjection::Point p,float wx,float wy,float w,float d,const RoomDecor* moving=nullptr) {
        const float hx=turned?d:w,hy=turned?w:d;
        if(starter && !StarterObjectsClear(p.x,p.y,hx,hy)) return false;
        if(T(type)==T::DetachedResidence) {
            // Keep the stairs, their landing and the path to the front door open.
            if(std::abs(p.x-.60f)<hx+.75f) return false;
            if(floorId==0 && p.x+hx>0 && p.x-hx<layout->entry.x &&
               std::abs(p.y+2.02f)<hy+.62f) return false;
        }
        if(std::abs(p.x-layout->entry.x)<hx+.66f && std::abs(p.y-layout->entry.y)<4.f) return false;
        for(const auto& s:supplies) {
            const float dx=std::abs(s.feet.x-p.x),dy=std::abs(s.feet.y-p.y);
            if(dx*dx+dy*dy<1.55f*1.55f) return false;
            if(dx<hx+(s.fixture>=0?1.32f:.84f) && dy<hy+(s.fixture>=0?1.15f:.84f)) return false;
        }
        const float gap=moving?.30f:.80f;
        for(const auto& s:decor)
            if(&s!=moving && std::abs(WorldContent::TilesToMetres(s.x-wx))<w+s.w+gap &&
               std::abs(WorldContent::TilesToMetres(s.y-wy))<d+s.d+gap) return false;
        for(int i=-2;i<=2;++i) for(int j=-2;j<=2;++j)
            if(!layout->IsFlatInteriorSpot({p.x+i*(hx+.31f)*.5f,p.y+j*(hy+.31f)*.5f,p.z},floorId)) return false;
        return true;
    };
    auto worldPoint=[&](CameraProjection::Point p) {
        const auto offset=ModularBuildings::Rotate(p,room.facingX,room.facingY);
        return CameraProjection::Point{room.x+WorldContent::MetresToTiles(offset.x),
            room.y+WorldContent::MetresToTiles(offset.y),p.z};
    };
    auto slab=[&](const ModularBuildings::Part& part) {
        return part.role==ModularBuildings::Floor && !part.visualOnly && !part.roofAttached &&
            part.name.find("walkway_")!=0 && (std::max)(0,part.floor)==floorId;
    };
    if(starter) {
        for(int i=0;i<4;++i) {
            const auto& left=m_Loot[i*2];
            const auto& right=m_Loot[i*2+1];
            decor.push_back({(left.worldX+right.worldX)*.5f,left.worldY,m_StarterElevation,.81f,.365f,Pantry+i});
        }
    }
    if(!floorId && (T(type)==T::FabricationRepairWorkshop || WorkshopCityAt(key/17)>=0)) {
        const auto p=WorkshopBench(room.model);
        const auto at=worldPoint(p);
        if(layout->IsFlatInteriorSpot(p,0)) {
            if(WorkshopCityAt(key/17)>=0) productionDesk=int(decor.size());
            decor.push_back({at.x,at.y,p.z,.97f,.44f,ToolDesk});
        }
    }
    if(floorId==0 && m_CisternSite>=0 && HomeAddress(room)==m_CisternSite) {
        bool installed=false;
        for(const auto& part:model->parts) {
            if(!slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            for(float y=b.y-1.2f;y>a.y+1.f && !installed;y-=.5f)
            for(float x=a.x+1.f;x<b.x-1.f && !installed;x+=.5f) {
                const CameraProjection::Point p{x,y,b.z};
                const auto at=worldPoint(p);
                if(!fits(p,at.x,at.y,.62f,.86f)) continue;
                decor.push_back({at.x,at.y,p.z,.62f,.86f,Cistern});
                installed=true;
            }
            if(installed) break;
        }
    }
    // The house perimeter is fitted before loot. Prioritize a bed even when the
    // address has no owner, and leave room beside it to stand and interact.
    if(home) {
        const auto style=draw(Styles);
        for(int asset:{HomeBed,Kitchen,Wardrobe,WashBasin,Sofa,ReadingTable}) {
            if(floorId>0 && (asset==Kitchen || asset==WashBasin)) continue;
            const int id=asset+int((style+draw(2))%Styles)*StyleSize;
            const auto& bounds=SupplyMesh::asset(id).bounds;
            const float w=(std::max)(-bounds.minimum.x,bounds.maximum.x);
            const float d=(std::max)(-bounds.minimum.y,bounds.maximum.y);
            const float hx=turned?d:w,hy=turned?w:d;
            const bool farSide=asset==HomeBed || asset==Wardrobe;
            const bool right=asset==Kitchen || asset==Sofa;
            bool placed=false;
            for(const auto& part:model->parts) {
                if(!slab(part)) continue;
                const auto a=part.bounds.minimum,b=part.bounds.maximum;
                if(b.x-a.x<.9f || b.y-a.y<.9f) continue;
                const float marginX=(std::min)(hx+.80f,(b.x-a.x)*.5f);
                const float marginY=(std::min)(hy+.80f,(b.y-a.y)*.5f);
                for(float dy=marginY;!placed && dy<=b.y-a.y-marginY+.001f;dy+=.48f)
                for(float dx=marginX;!placed && dx<=b.x-a.x-marginX+.001f;dx+=.48f) {
                    const CameraProjection::Point p{right?b.x-dx:a.x+dx,farSide?b.y-dy:a.y+dy,b.z};
                    const auto at=worldPoint(p);
                    if(!fits(p,at.x,at.y,w,d)) continue;
                    decor.push_back({at.x,at.y,p.z,w,d,id});
                    placed=true;
                }
                if(placed) break;
            }
        }
    }
    if(!occupied) {
        const auto rule=ResourceFor(type);
        const bool harvest=floorId==0 && rule.item>=0 && rule.stock>0;
        auto stock=RoomStock(type);
        // Vacant households need not all have the same first pantry item.
        if(home) std::swap(stock[0],stock[draw(unsigned(stock.size()))]);
        // Keep a signature find and shuffle the other distinct products.
        for(unsigned i=unsigned(stock.size()-1);i>1;--i) std::swap(stock[i],stock[1+draw(i)]);
        size_t next=0;
        auto nextItem=[&]() {
            if(harvest && supplies.size()==1) return rule.item;
            while(next<stock.size() && harvest && stock[next]==rule.item) ++next;
            return next==stock.size()?-1:stock[next++];
        };
        const unsigned target=home?2+draw(2):3+draw(4);
        // Select only reachable display surfaces. A smaller room can contain fewer
        // finds. Empty tables still stand after an item has been collected.
        int item=nextItem();
        for(int pass=0;pass<3 && item>=0;++pass) for(const auto& part:model->parts) {
            if(item<0 || !slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            if(b.x-a.x<.9f || b.y-a.y<.9f) continue;
            const bool loose=pass==2 && supplies.size()<(harvest?2u:1u);
            if(pass==2 && !loose) break;
            const float w=loose?.42f:.63f,d=loose?.30f:.40f;
            const float hx=turned?d:w,hy=turned?w:d;
            for(int attempt=0;attempt<44 && item>=0;attempt++) {
                const float u=.04f+.92f*(draw(1000)*.001f),v=.04f+.92f*(draw(1000)*.001f);
                float x=a.x+u*(b.x-a.x),y=a.y+v*(b.y-a.y);
                if(pass==0 && attempt<24) {
                    if(attempt%2) x=attempt%4==1?a.x+hx+.83f:b.x-hx-.83f;
                    else y=attempt%4==0?a.y+hy+.83f:b.y-hy-.83f;
                }
                if(b.x-a.x>12.f && std::abs(x-layout->entry.x)<hx+.67f) continue;
                if(b.y-a.y>14.f && std::abs(y-(a.y+b.y)*.5f)<hy+.70f) continue;
                const CameraProjection::Point p{x,y,b.z};
                const auto at=worldPoint(p);
                if(!layout->IsFlatInteriorSpot(p,floorId) || !fits(p,at.x,at.y,w,d)) continue;
                supplies.push_back({p,at.x,at.y,item,harvest && supplies.size()==1,
                    loose?-1:SupplySurface(type,item)});
                item=supplies.size()>=target?-1:nextItem();
                if(pass==0) break;
            }
        }
    }
    for(int pass=0;pass<3;++pass) {
        const bool compact=pass==2;
        const float w=compact?.37f:1.04f,d=compact?.39f:.50f;
        for(const auto& part:model->parts) {
            if(!slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            if(b.x-a.x<1.4f || b.y-a.y<1.4f) continue;
            const int cols=(std::max)(1,int((b.x-a.x)/(pass?.58f:stepX)));
            const int rows=(std::max)(1,int((b.y-a.y)/(pass?.58f:stepY)));
            const unsigned phase=(unsigned(key)+m_WorldSeed)%6;
            const int cells=rows*cols;
            // For very large slabs sample the full area rather than stopping at the first edge.
            const int checks=(std::min)(cells,pass?3400:600);
            for(int n=0;n<checks;++n) {
                const int cell=int((double(n)+.5)*cells/checks);
                const int row=cell/cols,col=cell%cols;
                const float x=a.x+(col+.5f)*(b.x-a.x)/cols;
                const float y=a.y+(row+.5f)*(b.y-a.y)/rows;
                // Two continuous aisles through large rooms. Leave the doorway approach clear.
                const float hx=turned?d:w,hy=turned?w:d;
                if(b.x-a.x>12.f && std::abs(x-layout->entry.x)<hx+.67f) continue;
                if(b.y-a.y>14.f && std::abs(y-(a.y+b.y)*.5f)<hy+.70f) continue;
                const CameraProjection::Point p{x,y,b.z};
                if(!layout->IsFlatInteriorSpot(p,floorId)) continue;
                const auto offset=ModularBuildings::Rotate(p,room.facingX,room.facingY);
                const float wx=room.x+WorldContent::MetresToTiles(offset.x);
                const float wy=room.y+WorldContent::MetresToTiles(offset.y);
                if(!fits(p,wx,wy,w,d)) continue;
                const int lane=turned?col:row;
                const unsigned bay=unsigned((turned?row:col)/3);
                const unsigned variation=WorldContent::UrbanHash(phase+bay*71u+lane*13u);
                if(!home && ((b.x-a.x)*(b.y-a.y)>300.f) &&
                   (variation%6==0 || (compact && variation%3!=0))) continue;
                int asset=palette[(lane+phase+bay)%palette.size()];
                const float u=(x-a.x)/(b.x-a.x),v=(y-a.y)/(b.y-a.y);
                // Group the public area by the entrance, with beds or stacks farther in.
                if(accent==WardCart) {
                    if(v<.26f) asset=u<.45f?Seats:Terminal;
                    else if(u<.13f || u>.87f) asset=LockerBank;
                    else asset=Bed;
                } else if(palette[0]==Books) {
                    asset=u<.42f?Books:v>.65f?Terminal:ReadingTable;
                } else if(palette[0]==Register) {
                    asset=v<.25f?Register:u<.8f?Shelves:Freight;
                }
                if(home) {
                    // One furnished household, not a repeating showroom.
                    const int detail[]={Books,Terminal,Planter,SideTable,FileDrawers};
                    asset=detail[(decor.size()+phase)%5];
                    if(decor.size()>=8 && !compact) continue;
                    if(decor.size()>=16) break;
                }
                if(decor.empty() && !home) asset=palette[0];
                if(compact) {
                    const unsigned variant=(col*7u+row*11u+phase)%9;
                    asset=variant<2?Planter:accent;
                    if(variant>=6) {
                        if(accent==WardCart) asset=v<.26f?FileDrawers:SideTable;
                        else if(accent==Trolley || accent==FileDrawers) asset=Cartons;
                        else if(accent==SideTable) asset=FileDrawers;
                    }
                }
                if(home && compact && std::hypot(x-layout->entry.x,y-layout->entry.y)<2.8f) asset=ShoeRack;
                if(home && asset==SideTable) {
                    int lamps=0;
                    for(const auto& f:decor) if(kind(f.asset)==SideTable) ++lamps;
                    if(lamps>=2) asset=(row+col)%2?FileDrawers:Planter;
                }
                const unsigned wear=WorldContent::UrbanHash(m_WorldSeed^unsigned(key)*2654435761u^
                    unsigned(cell+1)*15731u^unsigned(pass)*1013u);
                asset+=int(wear%Styles)*StyleSize;
                const auto& bounds=SupplyMesh::asset(asset).bounds;
                const float width=(std::max)(w,(std::max)(-bounds.minimum.x,bounds.maximum.x));
                const float depth=(std::max)(d,(std::max)(-bounds.minimum.y,bounds.maximum.y));
                if((width>w || depth>d) && !fits(p,wx,wy,width,depth)) continue;
                decor.push_back({wx,wy,b.z,width,depth,asset});
                if(!occupied && (wear>>8)%4==0) {
                    auto& group=decor.back();
                    const float dx=((wear>>15)%101*.01f-.5f)*width;
                    const float dy=(wear&128?1.f:-1.f)*(depth+.43f);
                    const auto local=ModularBuildings::InverseRotate({dx,dy,0},room.facingX,room.facingY);
                    if(layout->IsFlatInteriorSpot({p.x+local.x,p.y+local.y,b.z},floorId)) {
                        group.scatterX=wx+WorldContent::MetresToTiles(dx);
                        group.scatterY=wy+WorldContent::MetresToTiles(dy);
                        const bool chips=accent==Trolley || accent==Cartons || (wear&256);
                        group.scatter=Scatter+(chips?2:0)+int((wear>>22)&1);
                    }
                }
            }
        }
    }
    // Append fixed appliances without shifting legacy furniture or pickup IDs.
    if(home && !floorId) {
        RoomDecor appliance{};
        float best=1.e9f;
        auto kitchen=std::find_if(decor.begin(),decor.end(),[](const RoomDecor& d){return kind(d.asset)==Kitchen;});
        for(const auto& part:model->parts) {
            if(!slab(part)) continue;
            const auto a=part.bounds.minimum,b=part.bounds.maximum;
            for(float y=a.y+.70f;y<b.y-.65f;y+=.38f)
            for(float x=a.x+.70f;x<b.x-.65f;x+=.38f) {
                const float edge=(std::min)({x-a.x,b.x-x,y-a.y,b.y-y});
                if(edge>1.7f) continue;
                const CameraProjection::Point p{x,y,b.z};
                const auto at=worldPoint(p);
                const float score=edge+(kitchen==decor.end()?0.f:WorldContent::TilesToMetres(std::hypot(at.x-kitchen->x,at.y-kitchen->y)));
                if(score>=best || !fits(p,at.x,at.y,.36f,.40f,&appliance)) continue;
                best=score;appliance={at.x,at.y,b.z,.36f,.40f,Fridge};
            }
        }
        if(best<1.e9f) decor.push_back(appliance);
        else {
            for(auto& d:decor) if(d.w>=.36f && d.d>=.40f &&
                (kind(d.asset)==Terminal || kind(d.asset)==Books || kind(d.asset)==ReadingTable)) {
                d.asset=Fridge;break;
            }
        }
    }
    if(!occupied) {
        // Spread each room's stock across distant shelves rather than the first row.
        for(int i=0;i<int(decor.size());++i) {
            const auto& d=decor[i];
            if(isContainer(d.asset) && d.asset!=Fridge) fixtures.push_back(i);
        }
        // Small rooms may have no storage furniture in the original layout.
        if(fixtures.size()<2) for(int i=int(decor.size())-1;i>=0 && fixtures.size()<2;--i) {
            auto& d=decor[i];
            if(i==productionDesk || isContainer(d.asset) || isRest(d.asset) ||
               d.asset==Cistern || kind(d.asset)==ToolDesk || kind(d.asset)==Kitchen ||
               kind(d.asset)==WashBasin) continue;
            const auto& bounds=SupplyMesh::asset(Cartons).bounds;
            if(d.w<(std::max)(-bounds.minimum.x,bounds.maximum.x) ||
               d.d<(std::max)(-bounds.minimum.y,bounds.maximum.y)) continue;
            d.asset=Cartons;fixtures.push_back(i);
        }
        for(size_t k=0;k<fixtures.size() && k<4;++k) {
            float best=-1;
            for(size_t j=k;j<fixtures.size();++j) {
                const auto& d=decor[fixtures[j]];
                float dist=supplies.size()>1?std::hypot(d.x-supplies[1].x,d.y-supplies[1].y):std::hypot(d.x-room.x,d.y-room.y);
                for(size_t h=0;h<k;++h) {
                    const auto& other=decor[fixtures[h]];
                    dist=fminf(dist,std::hypot(d.x-other.x,d.y-other.y));
                }
                if(dist>best) {best=dist;std::swap(fixtures[k],fixtures[j]);}
            }
        }
        if(fixtures.size()>4) fixtures.resize(4);
    }
    // Replay in room order after generation so moving a chair never changes the seed layout.
    for(auto it=m_Placements.lower_bound({key,0});it!=m_Placements.end() && it->first.first==key;++it) {
        const int index=it->first.second;
        const auto& at=it->second;
        if(index<0 || index>=int(decor.size())) continue;
        auto& piece=decor[index];
        const auto local=InteriorLocalPosition(room,at.x,at.y,piece.z);
        if(piece.asset!=at.asset || !fits(local,at.x,at.y,piece.w,piece.d,&piece)) continue;
        piece.x=at.x;piece.y=at.y;
    }
}

bool PrototypeWorld::CanMoveDecor(int index) const
{
    if(!IsPlayersHome(HomeAddress(m_Interior)) || !CanReachFurniture(index,1.5f)) return false;
    const int kind=SupplyMesh::kind(m_Decor[index].asset);
    using namespace SupplyMesh;
    return kind==SideTable || kind==Seats || kind==ShoeRack || kind==Cartons ||
        kind==ReadingTable || kind==Books || kind==Sofa || kind==Wardrobe;
}

void PrototypeWorld::BeginPlacement(int slot)
{
    const int row=m_BagPage*4+slot;
    if(!m_BagOpen || slot<0 || slot>=4 || row<0 || row>=int(m_BagItems.size()) || !CanUseBackpack()) return;
    const int item=m_BagItems[row].item;
    if(!m_Resources[item] || (item>ItemArt::Chip && item<ItemArt::Shaft)) return;
    SetDialogue(std::wstring(ItemArt::Name(item))+L" · 놓을 바닥 클릭 · Esc 취소");
    m_PlaceItem=item;m_PlaceRoom=RoomKey();m_DialogueRemaining=15.f;
}

bool PrototypeWorld::PlaceAt(float x,float y)
{
    if(m_PlaceRoom!=RoomKey() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return false;
    const float dist=WorldContent::TilesToMetres(std::hypot(m_PlayerX-x,m_PlayerY-y));
    if(!(dist>=.36f && dist<=1.5f)) return false;
    MovementLocation ground{};
    if(m_PlaceItem>=0) {
        if(!CanUseBackpack() || m_Resources[m_PlaceItem]<=0 || m_Dropped.size()>=kDropLimit ||
           m_NextDrop==(std::numeric_limits<int>::max)() || !GroundClear(x,y,ground,true)) return false;
        PutDown(m_PlaceItem,ground);
        return true;
    }
    if(!CanMoveDecor(m_MoveDecor) || !TraceBackpackPath(x,y,ground)) return false;
    const auto before=m_Decor;
    const auto& piece=before[m_MoveDecor];
    auto overlaps=[&](float px,float py) {
        return fabsf(WorldContent::TilesToMetres(px-x))<piece.w+.26f &&
               fabsf(WorldContent::TilesToMetres(py-y))<piece.d+.26f;
    };
    if(overlaps(m_PlayerX,m_PlayerY)) return false;
    if(BackpackOnGround() && BackpackSurfaceMatches(ground,m_BackpackGround) &&
       overlaps(m_BackpackGround.x,m_BackpackGround.y)) return false;
    for(const auto& d:m_Dropped)
        if(BackpackSurfaceMatches(ground,d.location) && overlaps(d.location.x,d.location.y)) return false;
    for(const auto& n:m_Residents)
        if(n.IsAutonomous() && n.floor==m_PlayerFloor && HomeAddress(n.interior)==HomeAddress(m_Interior) &&
           overlaps(n.worldX,n.worldY)) return false;
    for(const auto& spot:m_HomeSpots) {
        if(spot.floor!=m_PlayerFloor) continue;
        const auto offset=ModularBuildings::Rotate(spot.feet,m_Interior.facingX,m_Interior.facingY);
        if(overlaps(m_Interior.x+WorldContent::MetresToTiles(offset.x),
            m_Interior.y+WorldContent::MetresToTiles(offset.y))) return false;
    }
    const auto old=m_Placements;
    m_Placements[{RoomKey(),m_MoveDecor}]={piece.asset,x,y};
    m_DecorKey=-1;PrepareRoom();
    for(int i=0;i<int(before.size());++i) {
        if(m_Decor[i].x==(i==m_MoveDecor?x:before[i].x) && m_Decor[i].y==(i==m_MoveDecor?y:before[i].y)) continue;
        m_Placements=old;m_DecorKey=-1;PrepareRoom();return false;
    }
    if(m_Renderer) m_Renderer->ForgetRoomMarks();
    return true;
}

bool PrototypeWorld::CanReachFurniture(int index,float range) const
{
    const auto& decor=RoomDecorations();
    if(index<0 || index>=int(decor.size()) || m_Interior.model<0) return false;
    const auto& item=decor[index];
    if(std::abs(m_PlayerElevation-item.z)>.30f) return false;
    const float dx=WorldContent::TilesToMetres(m_PlayerX-item.x);
    const float dy=WorldContent::TilesToMetres(m_PlayerY-item.y);
    const float ex=(std::max)(-item.w,(std::min)(item.w,dx));
    const float ey=(std::max)(-item.d,(std::min)(item.d,dy));
    if(std::hypot(dx-ex,dy-ey)>range) return false;
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    if(!layout) return false;
    const auto door=DoorProgress(m_Interior.facility,m_Interior.index);
    const auto from=InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation);
    const auto to=InteriorLocalPosition(m_Interior,item.x+WorldContent::MetresToTiles(ex),
        item.y+WorldContent::MetresToTiles(ey),item.z);
    for(int n=0;n<=16;++n) {
        const float t=n/16.f;
        if(layout->BlocksConversation({from.x+t*(to.x-from.x),from.y+t*(to.y-from.y),
            from.z+t*(to.z-from.z)},door)) return false;
    }
    return true;
}

int PrototypeWorld::NearbyRestFurniture() const
{
    if(m_Interior.model<0) return -1;
    const auto& decor=RoomDecorations();
    float best=1.51f;
    int nearest=-1;
    for(int i=0;i<int(decor.size());++i) {
        const auto& d=decor[i];
        if(!SupplyMesh::isRest(d.asset)) continue;
        const float dx=(std::max)(0.f,std::abs(WorldContent::TilesToMetres(m_PlayerX-d.x))-d.w);
        const float dy=(std::max)(0.f,std::abs(WorldContent::TilesToMetres(m_PlayerY-d.y))-d.d);
        const float dist=std::hypot(dx,dy);
        if(dist<best && CanReachFurniture(i,1.5f)) {
            nearest=i;
            best=dist;
        }
    }
    return nearest;
}

bool PrototypeWorld::FindBedApproach(CameraProjection::Point& localFeet) const
{
    if(m_Interior.model<0) return false;
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    if(!layout) return false;
    const auto& decor=RoomDecorations();
    for(const auto& bed:decor) {
        const int asset=SupplyMesh::kind(bed.asset);
        if(asset!=SupplyMesh::HomeBed && asset!=SupplyMesh::Bed) continue;
        for(int side:{0,1,2,3}) for(float along:{0.f,.55f,-.55f}) {
            const float sign=side%2?1.f:-1.f;
            const float x=bed.x+WorldContent::MetresToTiles(side<2?along*bed.w:sign*(bed.w+.40f));
            const float y=bed.y+WorldContent::MetresToTiles(side<2?sign*(bed.d+.40f):along*bed.d);
            const auto local=InteriorLocalPosition(m_Interior,x,y,bed.z);
            if(!layout->IsFlatInteriorSpot(local,m_PlayerFloor)) continue;
            bool clear=true;
            for(const auto& d:decor)
                if(std::abs(WorldContent::TilesToMetres(x-d.x))<d.w+.22f &&
                   std::abs(WorldContent::TilesToMetres(y-d.y))<d.d+.22f) clear=false;
            for(const auto& s:RoomSupplies())
                if(s.fixture>=0 && std::abs(WorldContent::TilesToMetres(x-s.x))<.85f &&
                   std::abs(WorldContent::TilesToMetres(y-s.y))<.62f) clear=false;
            if(!clear) continue;
            localFeet=local;
            return true;
        }
    }
    return false;
}

bool PrototypeWorld::CanShareFurniture(int address) const
{
    if(address<0) return false;
    const int owner=HomeResident(address);
    if(owner<0 || IsPlayersHome(address)) return true;
    const auto& host=m_Residents[owner];
    return m_GuestEntered && m_GuestHome==address && HomeAddress(host.interior)==address &&
        CanHost(host) && host.relationship>=0 && TrustedForPrivacy(host);
}

void PrototypeWorld::WashAtBasin(int address)
{
    if(m_Contamination<1.f) {SetDialogue("[세면] 이미 깨끗합니다.");return;}
    if(m_Bleeding) {SetDialogue("[세면] 먼저 지혈하세요.");return;}
    auto site=GetWorkSite(address);
    const auto rule=ResourceFor(site.type);
    const bool publicWater=site.type==TypeId(FacilityType::PublicWash) &&
        rule.item==ItemArt::RawWater && AvailableHarvest(site.stock,rule)>0;
    if(!publicWater && !RequireBackpack()) return;
    if(publicWater) TakeHarvest(site.stock,rule,1);
    else if(m_Resources[ItemArt::Water]>0) {
        --m_Resources[ItemArt::Water];
        ++m_Resources[ItemArt::EmptyBottle];
    } else {SetDialogue("[세면] 정수된 물 1개가 필요합니다. 공공위생시설에서는 남은 물을 쓸 수 있습니다.");return;}
    const float cleaned=fminf(m_Contamination,publicWater?55.f:38.f);
    m_Contamination-=cleaned;
    m_Stress=fmaxf(0.f,m_Stress-cleaned*.2f);
    SetDialogue(std::string("[세면] ")+(publicWater?"공공위생시설 물":"정수된 물")+" 1회 사용 · 위생 "+
        std::to_string(int(100.f-m_Contamination))+" · 스트레스 "+std::to_string(int(m_Stress)));
}

void PrototypeWorld::InteractFurniture(int index)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || m_BagOpen) return;
    const auto& decor=RoomDecorations();
    if(index<0 || index>=int(decor.size())) return;
    const int kind=SupplyMesh::kind(decor[index].asset);
    const bool work=kind==SupplyMesh::ToolDesk || kind==SupplyMesh::ToolRack;
    if(!CanReachFurniture(index,work?1.8f:1.5f)) {
        SetDialogue("[실내] 가구 앞까지 다가가세요.");
        return;
    }
    if(kind==SupplyMesh::Cistern) {
        if(NearWaterPoint()) {m_WaterInspected=true;Pickup();}
        return;
    }
    if(SupplyMesh::isRest(kind)) { ToggleSleep(index); return; }
    const int address=HomeAddress(m_Interior);
    if(m_PlayerFloor==0 && (kind==SupplyMesh::Wardrobe || kind==SupplyMesh::LockerBank ||
       kind==SupplyMesh::FileDrawers || kind==SupplyMesh::Cartons) && !IsPlayersHome(address) &&
       (HomeResident(address)>=0 || EstateAddress(address))) {
        InspectLocker();return;
    }
    if(!CanShareFurniture(address)) {
        SetDialogue("[개인 주거] 주인의 허락이 필요합니다.");
        return;
    }
    if(SupplyMesh::isContainer(decor[index].asset)) {
        if(!IsPlayersHome(address) && (HomeResident(address)>=0 || EstateAddress(address))) {
            InspectLocker();return;
        }
        OpenContainer(index);
    } else if(kind==SupplyMesh::WashBasin) WashAtBasin(address);
    else if(work || kind==SupplyMesh::Kitchen) {
        m_CraftPage=work?1:4;
        OpenCrafting();
    } else if(kind==SupplyMesh::ShoeRack) OpenWardrobe();
    else if(kind==SupplyMesh::Seats || kind==SupplyMesh::Books || kind==SupplyMesh::ReadingTable) {
        const bool reading=kind!=SupplyMesh::Seats;
        if(m_Stress<1.f || m_WorldSeconds<m_RecreationReady) {
            if(reading && HomeResident(address)<0 && !IsPlayersHome(address)) InspectFacility();
            else SetDialogue("지금은 충분히 쉬었습니다.");
            return;
        }
        m_Stress=fmaxf(0.f,m_Stress-(reading?12.f:8.f));
        m_RecreationReady=m_WorldSeconds+DayLighting::SecondsPerHour;
        SetDialogue(std::string(reading?"[독서] 책을 읽으며 마음을 가라앉혔습니다.":"[휴식] 잠시 앉아 숨을 돌렸습니다.")+
            " 스트레스 "+std::to_string(int(m_Stress)));
    } else if(kind==SupplyMesh::Terminal) InspectFacility();
    else SetDialogue("[실내] 살펴볼 물품이 없습니다.");
}

unsigned PrototypeWorld::TakenSupplies() const
{
    const auto it=m_TakenSupplies.find(SupplyKey());
    unsigned mask=it==m_TakenSupplies.end()?0:it->second;
    const auto& items=RoomSupplies();
    if(items.size()>1 && items[1].harvest) {
        const auto& stock=m_Interior.facility?m_Facilities[m_Interior.index].stock:m_Buildings[m_Interior.index].stock;
        const auto rule=ResourceFor(m_Interior.facility?m_Facilities[m_Interior.index].type:m_Buildings[m_Interior.index].appearance);
        if(!HarvestAt(stock,rule,0)) mask|=2u;
    }
    return mask;
}

bool PrototypeWorld::CanClickSupply(int index) const
{
    const auto& items=RoomSupplies();
    if(index<0 || index>=int(items.size()) || !CanUseBackpack()) return false;
    const auto& item=items[index];
    const float reach=item.fixture>=0?1.5f:1.3f;
    return WorldContent::TilesToMetres(std::hypot(item.x-m_PlayerX,item.y-m_PlayerY))<=reach &&
        NearbySupply(index)==index;
}

int PrototypeWorld::NearbySupply(int requested) const
{
    const auto& items=RoomSupplies();
    if(items.empty()) return -1;
    const unsigned taken=TakenSupplies();
    const auto from=InteriorLocalPosition(m_Interior,m_PlayerX,m_PlayerY,m_PlayerElevation);
    const auto* layout=BuildingInterior::Get(m_Interior.model);
    const float door=DoorProgress(m_Interior.facility,m_Interior.index);
    float best=requested<0?1.45f:1.501f;
    int nearest=-1;
    for(int i=0;i<int(items.size());++i) {
        if((requested>=0 && i!=requested) || (taken&(1u<<i))) continue;
        const auto to=items[i].feet;
        const float dx=to.x-from.x,dy=to.y-from.y,dz=to.z-from.z;
        const float distance=std::hypot(dx,dy);
        if(distance>=best || std::abs(dz)>.3f) continue;
        bool clear=true;
        for(int j=0;j<=16;++j) {
            const float t=j/16.f;
            if(layout->BlocksConversation({from.x+t*dx,from.y+t*dy,from.z+t*dz},door)) {clear=false;break;}
        }
        if(clear) {best=distance;nearest=i;}
    }
    return nearest;
}

std::string PrototypeWorld::SupplyStatus() const
{
    const auto& items=RoomSupplies();
    if(items.empty()) return "";
    int left=0;
    const auto taken=TakenSupplies();
    for(int i=0;i<int(items.size());++i) if(!(taken&(1u<<i))) ++left;
    return left?"진열 물품 "+std::to_string(left)+"개 · 가까이에서 F로 줍기":"진열 물품 없음 · 선반과 상자는 따로 확인하세요.";
}

void PrototypeWorld::CollectSupply(int index)
{
    if(!RequireBackpack()) return;
    if(index<0 || index!=NearbySupply(index) || IsIncapacitated() || BackpackBusy() || m_Sleeping) return;
    if(ResourceLoad()>=120) {SetDialogue("[배낭] 공간이 부족합니다. V로 물건을 보관하세요.");return;}
    if(RoomSupplies()[index].harvest) {
        if(!GetWorkSite(HomeAddress(m_Interior)).inspected) InspectFacility();
        GatherResource(index);
        return;
    }
    const int item=RoomSupplies()[index].item;
    ++m_Resources[item];
    m_TakenSupplies[SupplyKey()]|=1u<<index;
    Gesture(4);
    m_Sounds.emit(GameSound::Cue::Pickup);
    NotifyPickup(item);
}

void PrototypeWorld::GatherResource(int requestedSupply)
{
    if(!RequireBackpack()) return;
    const int index=FindNearbyFacility();
    auto* parcel=m_Interior.model>=0 && !m_Interior.facility?&m_Buildings[m_Interior.index]:nullptr;
    if(!parcel && index<0) { SetDialogue("[채집] 건물에 들어가거나 시설 입구로 이동하세요. Q 조사 / B 배낭"); return; }
    if(m_Interior.model>=0 && SupplyKey()<0) {
        SetDialogue("[개인 주거] 이곳에는 주민이 살고 있습니다. 물건은 직접 만나 인계받으세요."); return;
    }
    if(m_Interior.model>=0 && !RoomSupplies().empty()) {
        const int nearest=NearbySupply(requestedSupply);
        if(nearest<0) {SetDialogue(SupplyStatus());return;}
        if(!RoomSupplies()[nearest].harvest) {CollectSupply(nearest);return;}
    }
    auto& stock=parcel?parcel->stock:m_Facilities[index].stock;
    const auto rule=ResourceFor(parcel?parcel->appearance:m_Facilities[index].type);
    if(rule.item<0) { SetDialogue("[채집] 여기에는 회수 가능한 기본 자원이 없습니다. 채집장·적치장·텃밭을 찾아보세요."); return; }
    if(!(parcel?parcel->inspected:m_Facilities[index].inspected)) { SetDialogue("[채집] 먼저 Q로 입구와 자원의 상태를 조사하세요."); return; }
    if(rule.tool && m_HasGatheringTool && !m_ToolUses) {SetDialogue("채굴 도구가 마모되었습니다. 작업대에서 고철 1개로 수리하세요. (B → 도구)");return;}
    if(rule.tool && !m_HasGatheringTool) { SetDialogue("[채굴] 기본 채굴 도구가 필요합니다. 목재 6개와 석재 6개를 모아 개인 작업대 또는 목공 작업장에서 T로 제작하세요."); return; }
    if(m_WorldSeconds<m_GatherReadyAt) return;
    AvailableHarvest(stock,rule);
    const int available=HarvestAt(stock,rule,0);
    if(available<=0) {
        SetDialogue(stock.resourceTaken<rule.stock?"이 자리는 비었습니다. 실내의 다른 선반이나 상자를 살펴보세요.":"[채집]"+ResourceStatus(stock,rule));
        return;
    }
    const int amount=(std::min)(available,120-ResourceLoad());
    if(amount<=0) { SetDialogue("[배낭] 120개 한도에 도달했습니다. 제작·정비공방이나 물류창고에서 V로 보관하세요."); return; }
    const float effort=PhysicalEffort(2.f);
    if(m_Stamina<effort) { SetDialogue("[채집] 기력이 부족합니다. 잠시 쉬고 다시 시도하세요."); return; }
    m_Resources[rule.item]+=amount;
    stock.collected[0]+=amount;
    TakeHarvest(stock,rule,amount);
    Gesture(rule.tool?3:4);
    if(rule.tool) {
        --m_ToolUses;
        m_Contamination=fminf(100.f,m_Contamination+(m_Outfit==ItemArt::Workwear?1.f:2.f));
    }
    m_Stamina-=effort;
    m_GatherReadyAt=m_WorldSeconds+1.f;
    SetDialogue("[채집 완료] "+std::string(kResourceNames[rule.item])+" +"+std::to_string(amount)+
        "\n"+(parcel?BuildingAddress(*parcel):FacilityAddress(m_Facilities[index]))+"\n배낭 "+std::to_string(ResourceLoad())+"/120 · B 목록"+ResourceStatus(stock,rule)+
        (rule.item==4?"\n수자원시설에서 Enter로 내 원수를 정수해 마십니다.":""));
    m_FeedbackItem=rule.item;
    m_Sounds.emit(GameSound::Cue::Gather);
}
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
    m_Sounds.emit(GameSound::Cue::Craft);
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
    m_Sounds.emit(GameSound::Cue::Craft);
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
            m_FlashlightCharge=100.f;m_FlashlightOn=false;
        }
        m_FlashlightOn=!m_FlashlightOn;
        SetDialogue(std::wstring(m_FlashlightOn?L"[손전등 켜기] ":L"[손전등 끄기] ")+std::to_wstring(int(ceilf(m_FlashlightCharge)))+L"%");
        break;
    case Bread: case Soup: case Potato: case Carrot:
        if(m_Satiety>=100.f && (item!=Soup || m_Thirst>=100.f)) {SetDialogue("배가 부릅니다.");return;}
        m_Age.Move(item,m_Resources[item],1);
        --m_Resources[item];
        m_Satiety=fminf(100.f,m_Satiety+(item==Soup?45.f:item==Bread?32.f:9.f));
        if(item==Soup) m_Thirst=fminf(100.f,m_Thirst+20.f);
        Gesture(7);
        SetDialogue(std::wstring(L"[식사] ")+Name(item));
        break;
    default:
        m_CraftPage=0;
        for(int i=0;i<HouseholdRecipeCount();++i) {
            const auto& r=recipes[i];
            if(r.first==item || r.second==item || r.third==item || r.tool==item) {m_CraftPage=i/3;break;}
        }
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
        m_Sounds.emit(GameSound::Cue::Pickup);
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
    case Pick: case Drill: case Flashlight: case Battery: case SpentBattery: case Knife: case Pistol:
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
    if(!m_BagOpen) m_Sounds.emit(GameSound::Cue::Bag);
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
    if(m_Weapons.hasKnife) m_BagItems.push_back({ItemArt::Knife,1,0,L"근접 공격"});
    if(m_Weapons.hasGun) {
        m_BagItems.push_back({ItemArt::Pistol,m_Weapons.ammo,0,L"사격"});
        m_BagItems.push_back({ItemArt::Ammo,m_Weapons.reserve,0,L"장전"});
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
        Gesture(7);
        ++m_Resources[ItemArt::EmptyBottle];
        m_Thirst=fminf(100.f,m_Thirst+kWaterRecovery);
        break;
    case ItemArt::Ration:
        Gesture(7);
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
    m_Sounds.emit(item==ItemArt::Water?GameSound::Cue::Drink:GameSound::Cue::Use);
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
            m_Bleeding=false;m_Wrapped=true;
            SetDialogue("[지혈] 의료 소모품 1개를 사용했습니다. 실내에서 쉬면 상처가 회복됩니다.");
            m_FeedbackItem=i;
            return;
        }
        // When the player is not bleeding, medical supplies retain their basic healing use.
        // Fall through to basic treatment.
    case ItemArt::Herb:
        if(m_Health>=100.f) {SetDialogue("체력이 충분합니다.");return;}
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
    case ItemArt::Knife: MeleeAttack();return;
    case ItemArt::Pistol: RangedAttack();return;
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

bool PrototypeWorld::EstateAddress(int address) const
{
    if(address<0) return false;
    for(const auto& body:m_Remains) {
        if(body.resident>=0 && m_Residents[body.resident].home==address) return true;
        if(body.resident<0 && address==m_StarterHome) return true;
    }
    return false;
}

bool PrototypeWorld::NearLocker() const
{
    if(m_PlayerFloor!=0 || m_Interior.model<0) return false;
    const auto& room=RoomDecorations();
    for(int i=0;i<int(room.size());++i) {
        const int kind=SupplyMesh::kind(room[i].asset);
        if((kind==SupplyMesh::Wardrobe || kind==SupplyMesh::LockerBank || kind==SupplyMesh::FileDrawers ||
           kind==SupplyMesh::Cartons || kind==SupplyMesh::Kitchen || kind==SupplyMesh::Shelves) &&
           CanReachFurniture(i,1.5f)) return true;
    }
    return false;
}

bool PrototypeWorld::TakeEstateStock(int address,bool take)
{
    for(auto& body:m_Remains) {
        auto found=body.lockers.find(address);
        if(found==body.lockers.end()) continue;
        for(int item=0;item<int(found->second.size());++item) {
            int& count=found->second[item];
            if(count<=0) continue;
            std::wstring label=std::wstring(ItemArt::Name(item))+L" ×"+std::to_wstring(count);
            if(!take) {SetDialogue(L"[유품 보관함] "+label+L"\nCtrl+V 한 개 회수");return true;}
            if(ResourceLoad()>=120) {SetDialogue("[유품] 배낭에 자리가 없습니다.");return true;}
            if(ShelfDays(item)) {
                m_Age.Sync(item,m_Resources[item]);
                body.storedAge[address].Move(item,count,1,&m_Age);
            } else m_Age[item]=fmaxf(m_Age[item],body.storedAge[address][item]);
            if(item==ItemArt::Flashlight) ReceiveLamps(body.lockerLamps[address],1);
            --count;++m_Resources[item];
            Gesture(4);
            SetDialogue(std::wstring(L"[유품 회수] ")+ItemArt::Name(item)+L" +1 · Shift+V 남은 물품 확인");
            return true;
        }
    }
    return false;
}

void PrototypeWorld::ChangePrivateStock(int owner,bool take,bool restore)
{
    auto& n=m_Residents[owner];
    const int item=n.missingItem>=0?n.missingItem:n.homeWater?ItemArt::Water:n.pantry?ItemArt::Crop:
        n.homeSupplies[ItemArt::MedicalSupplies]?ItemArt::MedicalSupplies:n.homeSupplies[ItemArt::Wood]?ItemArt::Wood:
        n.homeSupplies[ItemArt::MachinePart]?ItemArt::MachinePart:n.homeSupplies[ItemArt::Scrap]?ItemArt::Scrap:-1;
    if(item<0) {SetDialogue("[개인 보관함] 꺼낼 물품이 없습니다.");return;}
    int& stored=item==ItemArt::Water?n.homeWater:item==ItemArt::Crop?n.pantry:n.homeSupplies[item];
    const auto label=std::string(ResidentGivenName(owner))+" · "+SocialItemName(item);
    if(restore) {
        if(n.missingItem<0) {SetDialogue("[반환] 돌려줄 물건이 없습니다.");return;}
        if(m_Resources[item]<=0) {SetDialogue("[반환] "+label+" 1개가 필요합니다.");return;}
        const int limit=item==ItemArt::Crop?n.personalCrates*12:kResidentStorageLimit;
        if(stored>=limit) {SetDialogue("[반환] 원래 보관함에 여유가 없습니다.");return;}
        m_Age.Move(item,m_Resources[item],1);
        --m_Resources[item];++stored;
        if(n.theftWitnessed) {
            n.social.grievance=SocialBound(n.social.grievance-12,0);
            n.social.caution=SocialBound(n.social.caution-8,0);
            n.social.trust=SocialBound(n.social.trust+5);
            RememberPlayer(owner,SocialEvent::Restitution,item,4);
        }
        n.missingItem=-1;n.theftWitnessed=n.noticedLoss=false;
        SetDialogue("[반환] "+label+" 1개를 제자리에 놓았습니다.");return;
    }
    if(n.missingItem>=0) {SetDialogue("[분실] "+label+" 1개 · Alt+V 반환");return;}
    if(!take) {
        SetDialogue("[개인 보관함] "+label+" "+std::to_string(stored)+"개\nV 사용 허락 요청 · Ctrl+V 무단 반출(절도) · Alt+V 반환");
        return;
    }
    if(ResourceLoad()>=120) {SetDialogue("[배낭] 빈자리가 필요합니다.");return;}
    --stored;++m_Resources[item];n.missingItem=item;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& person=m_Residents[i];
        if(!CanHost(person) || !PlayerCanReach(person)) continue;
        n.theftWitnessed=true;
        if(i==owner) continue;
        person.social.reputation=SocialBound(person.social.reputation-6);
        Remember(person.social,SocialEvent::Witness,item,m_WorldSeconds,-1);
    }
    if(n.theftWitnessed) {
        n.thefts=(std::min)(100,n.thefts+1);
        n.noticedLoss=true;
        n.social.grievance=SocialBound(n.social.grievance+22,0);
        n.social.caution=SocialBound(n.social.caution+20,0);
        n.social.trust=SocialBound(n.social.trust-18);
        RememberPlayer(owner,SocialEvent::Theft,item,n.thefts>1?-24:-12);
        m_GuestHome=-1;m_GuestBed=m_GuestEntered=false;
    }
    Gesture(4);
    SetDialogue("[절도] "+label+" 1개 · "+(n.theftWitnessed?"목격됨 · 거래와 출입 제한":"목격자 없음")+" · Alt+V 반환");
}

void PrototypeWorld::InspectLocker(bool take,bool restore)
{
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || !RequireBackpack()) return;
    const int address=HomeAddress(m_Interior);
    if(!take && !restore) {
        const int cabinet=NearbyContainer();
        if(cabinet>=0) {OpenContainer(cabinet);return;}
    }
    if(address<0 || !NearLocker()) {SetDialogue("[수납] 건물 1층 수납장 앞에서 확인하세요.");return;}
    const int owner=HomeResident(address);
    if(!IsPlayersHome(address) && owner>=0) {ChangePrivateStock(owner,take,restore);return;}
    if(restore) {SetDialogue("[반환] 원래 주인의 집에서 반환하세요.");return;}
    if(TakeEstateStock(address,take)) return;
    if(IsPlayersHome(address)) {ShowResources();return;}
    SetDialogue("[수납] 조사를 마쳤습니다. 남은 보관품이 없습니다.");
}

bool PrototypeWorld::CanStoreAt(int site) const
{
    if(site<0) return false;
    if(IsPlayersHome(site)) return true;
    if(HomeResident(site)>=0 || EstateAddress(site)) return false;
    const int type=site<int(m_Facilities.size())?m_Facilities[site].type:m_Buildings[site-int(m_Facilities.size())].appearance;
    return type==TypeId(FacilityType::CommonStorage) ||
           type==TypeId(FacilityType::FabricationRepairWorkshop) || WorkshopCityAt(site)>=0;
}

bool PrototypeWorld::FridgePowered() const
{
    for(const auto& site:m_Facilities)
        if(site.type==TypeId(FacilityType::IntegratedPowerFacility) && site.powerRestored) return true;
    return false;
}

bool PrototypeWorld::FridgeItem(int i)
{
    return ShelfDays(i)>0 || i==ItemArt::Ration || i==ItemArt::Water ||
        i==ItemArt::Grain || i==ItemArt::Flour || i==ItemArt::Herb;
}

int PrototypeWorld::NearbyContainer() const
{
    if(m_Interior.model<0) return -1;
    const int site=HomeAddress(m_Interior);
    if(!IsPlayersHome(site) && (HomeResident(site)>=0 || EstateAddress(site))) return -1;
    const auto& decor=RoomDecorations();
    float best=1.51f;
    int index=-1;
    for(int i=0;i<int(decor.size());++i) {
        const auto& d=decor[i];
        if(!SupplyMesh::isContainer(d.asset)) continue;
        const float x=fmaxf(0.f,std::abs(WorldContent::TilesToMetres(d.x-m_PlayerX))-d.w);
        const float y=fmaxf(0.f,std::abs(WorldContent::TilesToMetres(d.y-m_PlayerY))-d.d);
        const float distance=std::hypot(x,y);
        if(distance<best && CanReachFurniture(i,1.5f)) {best=distance;index=i;}
    }
    return index;
}

bool PrototypeWorld::StorageAccessible() const
{
    if(!CanUseBackpack() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return false;
    if(m_OpenBox.first<0) return InventoryLockerSite()==m_BagSite && CanStoreAt(m_BagSite);
    if(RoomKey()!=m_OpenBox.first || !CanReachFurniture(m_OpenBox.second,1.5f)) return false;
    const int site=HomeAddress(m_Interior);
    return site==m_BagSite && (IsPlayersHome(site) || SupplyKey()>=0) &&
        SupplyMesh::isContainer(m_Decor[m_OpenBox.second].asset);
}

void PrototypeWorld::OpenContainer(int index)
{
    if(!CanReachFurniture(index,1.5f) || !RequireBackpack() || IsIncapacitated() || m_Sleeping || BackpackBusy()) return;
    const int address=HomeAddress(m_Interior),asset=m_Decor[index].asset;
    if(!SupplyMesh::isContainer(asset) || (!IsPlayersHome(address) && SupplyKey()<0)) return;
    DismissDialogue();
    m_OpenBox={RoomKey(),index};
    m_BagSite=address;m_BagOpen=m_StorageOpen=true;m_BagFilter=AllItems;m_BagPage=0;
    m_BagItems.clear();m_BagResult.clear();
    m_Shelves[0].page=m_Shelves[1].page=0;
    m_DialogueRemaining=1.f;
    const int kind=SupplyMesh::kind(asset);
    m_DialogueText=asset==SupplyMesh::Fridge?
        (FridgePowered()?L"냉장고  ·  냉장 중  ·  식품 전용":L"냉장고  ·  전력 없음  ·  통합전력시설 복구 필요"):
        kind==SupplyMesh::Wardrobe?L"옷장":kind==SupplyMesh::Shelves?L"선반":
        kind==SupplyMesh::FileDrawers?L"서랍장":kind==SupplyMesh::LockerBank?L"사물함":L"보관 상자";
    m_Sounds.emit(GameSound::Cue::Bag);
    RefreshStorage();
}

// Keep one authoritative site total for residents and players. An unassigned
// withdrawal (NPC, washing, legacy save) consumes the earliest remaining lots.
int PrototypeWorld::HarvestAt(const HarvestStock& stock,const ResourceRule& rule,int slot) const
{
    const int n=int(m_LootFixtures.size());
    if(rule.item<0 || slot<0 || slot>n) return 0;
    const bool renewed=rule.renewal>0 && stock.resourceReadyAt>0 && m_WorldSeconds>=stock.resourceReadyAt;
    int used=renewed?0:stock.resourceTaken;
    if(!renewed) for(int amount:stock.collected) used-=amount;
    const int front=(std::min)(rule.amount,rule.stock),rest=rule.stock-front;
    for(int i=0;i<=slot;++i) {
        const int quota=!i?front:rest/n+(i<=rest%n?1:0);
        const int left=(std::max)(0,quota-(renewed?0:stock.collected[i]));
        if(i==slot) return (std::max)(0,left-(std::max)(0,used));
        used-=left;
    }
    return 0;
}

PrototypeWorld::PlayerInventory PrototypeWorld::ContainerFinds(int index)
{
    PlayerInventory result{};
    if(SupplyKey()<0 || index<0) return result;
    const auto it=std::find(m_LootFixtures.begin(),m_LootFixtures.end(),index);
    if(it==m_LootFixtures.end()) return result;
    const int slot=int(it-m_LootFixtures.begin());
    auto site=GetWorkSite(HomeAddress(m_Interior));
    const auto rule=ResourceFor(site.type);
    if(!m_PlayerFloor && rule.item>=0) result[rule.item]=HarvestAt(site.stock,rule,slot+1);
    // Slots 0..5 are loose props. Bits 6..11 remember unopened catalogue
    // entries independently, without putting a second copy on a shelf.
    const auto catalog=RoomStock(site.type);
    const unsigned taken=TakenSupplies();
    for(int i=0;i<int(catalog.size());++i) {
        if(i%int(m_LootFixtures.size())!=slot || (taken&(1u<<(6+i))) || catalog[i]==rule.item) continue;
        if(std::none_of(m_SupplyCache.begin(),m_SupplyCache.end(),[&](const RoomSupply& s){return s.item==catalog[i];}))
            result[catalog[i]]=1;
    }
    return result;
}

int PrototypeWorld::TakeFind(int item,int requested)
{
    const int index=m_OpenBox.second;
    const auto finds=ContainerFinds(index);
    const int n=(std::min)({requested,finds[item],120-ResourceLoad()});
    if(n<=0) return 0;
    auto site=GetWorkSite(m_BagSite);
    const auto rule=ResourceFor(site.type);
    if(item==rule.item) {
        if(rule.tool && (!m_HasGatheringTool || !m_ToolUses)) {
            m_BagResult=L"이 광물을 꺼내려면 사용 가능한 채굴 도구가 필요합니다.";return 0;
        }
        if(rule.tool) {
            const int uses=1+(n-1)/(std::max)(1,rule.amount);
            const float cost=uses*PhysicalEffort(2.f);
            if(m_ToolUses<uses) {m_BagResult=L"도구의 내구도가 부족합니다. 수량을 줄여 보세요.";return 0;}
            if(m_Stamina<cost) {m_BagResult=L"기력이 부족합니다.";return 0;}
            m_ToolUses-=uses;m_Stamina-=cost;
            m_Contamination=fminf(100.f,m_Contamination+uses*(m_Outfit==ItemArt::Workwear?1.f:2.f));
        }
        AvailableHarvest(site.stock,rule);
        const auto pos=std::find(m_LootFixtures.begin(),m_LootFixtures.end(),index);
        site.stock.collected[1+(pos-m_LootFixtures.begin())]+=n;
        TakeHarvest(site.stock,rule,n);
    } else {
        const auto catalog=RoomStock(site.type);
        const auto entry=std::find(catalog.begin(),catalog.end(),item);
        if(entry==catalog.end()) return 0;
        m_TakenSupplies[SupplyKey()]|=1u<<(6+(entry-catalog.begin()));
    }
    if(item==ItemArt::Flashlight) {
        std::vector<float> charge{0.f};
        ReceiveLamps(charge,n);
    }
    m_Age.Sync(item,m_Resources[item]);m_Age.Add(item,n,0.f);
    m_Resources[item]+=n;
    m_Sounds.emit(GameSound::Cue::Pickup);
    return n;
}

bool PrototypeWorld::NearStorage() const
{
    if(m_Interior.model<0) return false;
    const int address=HomeAddress(m_Interior);
    if(IsPlayersHome(address) && HasHomeSpot(HomeUse::Storage)) return CanUseHomeSpot(HomeUse::Storage);
    if(!CanStoreAt(address)) return false;
    const auto& decor=RoomDecorations();
    for(int i=0;i<int(decor.size());++i) {
        const int kind=SupplyMesh::kind(decor[i].asset);
        if((kind==SupplyMesh::LockerBank || kind==SupplyMesh::FileDrawers ||
            kind==SupplyMesh::Wardrobe || kind==SupplyMesh::Cartons) && CanReachFurniture(i,1.25f)) return true;
    }
    return false;
}

// Shared by the two-column view, bag shortcuts and the original bulk action.
// Validate the location again before mutating counts or per-item condition.
int PrototypeWorld::MoveStock(int site,int item,bool deposit,int requested)
{
    if(requested<=0 || item<0 || item>=ItemArt::Count || (item>ItemArt::Chip && item<ItemArt::Shaft) ||
       site<0 || !CanUseBackpack() || IsIncapacitated() || BackpackBusy() || m_Sleeping) return 0;
    const bool fixture=StorageOpen() && m_OpenBox.first>=0;
    if(fixture) {
        if(site!=m_BagSite || !StorageAccessible()) return 0;
        if(m_Decor[m_OpenBox.second].asset==SupplyMesh::Fridge && !FridgeItem(item)) return 0;
    } else if(InventoryLockerSite()!=site || !CanStoreAt(site)) return 0;
    if(fixture && !deposit && !m_Containers.count(m_OpenBox)) return 0;
    Container* box=fixture?&m_Containers[m_OpenBox]:nullptr;
    if(box) box->asset=m_Decor[m_OpenBox.second].asset;
    auto& items=box?box->items:m_PlayerLockers[site];
    const int stored=items[item];
    const int limit=item==ItemArt::Flashlight?100000:1000000; // WorldSave bounds
    const int amount=(std::min)({requested,deposit?m_Resources[item]:stored,
                                 deposit?limit-stored:120-ResourceLoad()});
    if(amount<=0) return 0;
    if(item==ItemArt::Flashlight) {
        auto& lamps=box?box->lamps:m_LockerLamps[site];
        if(deposit) {
            auto stack=RemoveLamps(amount);
            lamps.insert(lamps.end(),stack.begin(),stack.end());
        } else ReceiveLamps(lamps,amount);
    }
    TransferCondition(box?box->age:m_StoredAge[site],stored,item,deposit,amount);
    m_MapDirty=true;
    m_Resources[item]+=deposit?-amount:amount;
    items[item]+=deposit?amount:-amount;
    if(box && !deposit && std::none_of(items.begin(),items.end(),[](int count){return count>0;}))
        m_Containers.erase(m_OpenBox);
    if(!m_Resources[item] && m_Outfit==item) m_Outfit=-1;
    if(!m_Resources[item] && item==ItemArt::Boots) m_Boots=false;
    return amount;
}

void PrototypeWorld::OpenStorage(int focusItem)
{
    if(Riding()) return;
    if(IsIncapacitated() || m_Sleeping || BackpackBusy() || !RequireBackpack()) return;
    const int site=InventoryLockerSite();
    if(!CanStoreAt(site)) {
        if(IsPlayersHome(HomeAddress(m_Interior))) SetDialogue("[보관] "+HomeSpotDirections(HomeUse::Storage));
        else if(m_BagOpen) {m_BagResult=L"내 집, 공방 또는 물류창고에서 열 수 있습니다."; ++m_BagRevision;}
        else SetDialogue("내 집, 공방 또는 물류창고에서 개인 보관함을 열 수 있습니다.");
        return;
    }
    DismissDialogue();
    m_BagSite=site;m_BagOpen=m_StorageOpen=true;m_BagFilter=AllItems;m_BagPage=0;
    m_BagItems.clear();m_BagResult.clear();
    m_Shelves[0].page=m_Shelves[1].page=0;
    m_DialogueRemaining=1.f;
    m_DialogueText=IsPlayersHome(site)?L"내 집 보관함":
        (WorkshopCityAt(site)>=0 || GetWorkSite(site).type==TypeId(FacilityType::FabricationRepairWorkshop))?
        L"공방 개인 보관함":L"물류창고 개인 보관함";
    m_Sounds.emit(GameSound::Cue::Bag);
    RefreshStorage(focusItem);
}

void PrototypeWorld::RefreshStorage(int focusItem)
{
    const auto locker=m_PlayerLockers.find(m_BagSite);
    const bool fixture=m_OpenBox.first>=0;
    const bool fridge=fixture && m_Decor[m_OpenBox.second].asset==SupplyMesh::Fridge;
    const auto found=m_Containers.find(m_OpenBox);
    Container empty;
    auto& box=found==m_Containers.end()?empty:found->second;
    m_VisibleFinds=fixture?ContainerFinds(m_OpenBox.second):PlayerInventory{};
    for(int side=0;side<2;++side) {
        auto& shelf=m_Shelves[side];
        shelf.items.clear();shelf.total=0;
        if(side && !fixture && locker==m_PlayerLockers.end()) {shelf.page=0;continue;}
        const auto& items=side?(fixture?box.items:locker->second):m_Resources;
        auto& age=side?(fixture?box.age:m_StoredAge[m_BagSite]):m_Age;
        for(int i=0;i<ItemArt::Count;++i) {
            const int available=items[i]+(side?m_VisibleFinds[i]:0);
            if(!available || (i>ItemArt::Chip && i<ItemArt::Shaft)) continue;
            shelf.total+=available;
            if(fridge && !FridgeItem(i)) continue;
            if(i==focusItem) shelf.page=int(shelf.items.size())/StorageShelf::Rows;
            std::wstring detail;
            if(side && !items[i]) detail=L"발견한 물품";
            else if(ShelfDays(i)) {
                age.Sync(i,items[i]);
                const auto& lots=age.lots.at(i);
                auto percent=[](float t){return std::to_wstring(int(ceilf(100.f*(1.f-t))))+L"%";};
                detail=L"신선도 "+percent(lots.front().age);
                if(lots.size()>1) detail+=L" ~ "+percent(lots.back().age);
            } else if(!side && (m_Outfit==i || (i==ItemArt::Boots && m_Boots))) detail=L"착용 중";
            else if(i==ItemArt::Flashlight) {
                const auto lamps=m_LockerLamps.find(m_BagSite);
                const float charge=!side?m_FlashlightCharge:fixture?(box.lamps.empty()?0.f:box.lamps.back()):
                    lamps!=m_LockerLamps.end() && !lamps->second.empty()?lamps->second.back():0.f;
                detail=L"배터리 "+std::to_wstring(int(ceilf(charge)))+L"%";
            }
            shelf.items.push_back({i,available,std::move(detail)});
        }
        shelf.page=(std::min)(shelf.page,shelf.Pages()-1);
    }
    ++m_BagRevision;
}

void PrototypeWorld::TurnShelf(bool stored,int delta)
{
    if(!StorageOpen()) return;
    auto& s=m_Shelves[stored];
    s.page=(s.page+s.Pages()+(delta<0?-1:1))%s.Pages();
    ++m_BagRevision;
}

void PrototypeWorld::TransferStorage(bool stored,int item,bool whole)
{
    TransferQuantity(stored,item,whole?1000000:1);
}

void PrototypeWorld::TransferQuantity(bool stored,int item,int quantity)
{
    if(!StorageOpen() || quantity<=0) return;
    if(!StorageAccessible()) {DismissDialogue();return;}
    const auto& shelf=m_Shelves[stored];
    const int first=shelf.page*StorageShelf::Rows;
    for(int i=first;i<(std::min)(first+StorageShelf::Rows,int(shelf.items.size()));++i) {
        const auto& row=shelf.items[i];
        if(row.item!=item) continue;
        const int requested=(std::min)(row.count,quantity);
        m_BagResult.clear();
        int moved=MoveStock(m_BagSite,item,!stored,requested);
        if(stored && moved<requested && m_OpenBox.first>=0)
            moved+=TakeFind(item,requested-moved);
        if(!moved && m_BagResult.empty()) {
            if(!stored) m_BagResult=L"보관할 공간이 없습니다.";
            else m_BagResult=ResourceLoad()>=120?L"배낭이 가득 찼습니다.":L"남은 수량이 변경되었습니다.";
        } else if(moved) {
            const auto reason=m_BagResult;
            m_BagResult=std::wstring(ItemArt::Name(item))+L" "+std::to_wstring(moved)+(stored?L"개 꺼냄":L"개 보관");
            if(moved<requested) {
                if(!reason.empty()) m_BagResult+=L" · "+reason;
                else if(!stored) m_BagResult+=L" · 보관함 가득 참";
                else if(ResourceLoad()>=120) m_BagResult+=L" · 배낭 가득 참";
            }
        }
        RefreshStorage(item);
        return;
    }
}

void PrototypeWorld::StoreResources()
{
    if(!RequireBackpack()) return;
    const int owner=HomeResident(HomeAddress(m_Interior));
    if(owner>=0 && owner!=m_ControlledResident) {RequestGuestStorage(owner);return;}
    const int site=InventoryLockerSite();
    if(!CanStoreAt(site)) {OpenStorage();return;}
    const bool deposit=ResourceLoad()>0;
    const auto locker=m_PlayerLockers.find(site);
    for(int i=0;i<ItemArt::Count;++i) {
        const int n=deposit?m_Resources[i]:(locker==m_PlayerLockers.end()?0:locker->second[i]);
        if(n) MoveStock(site,i,deposit,n);
    }
    ShowResources();
}

void PrototypeWorld::CraftGatheringTool()
{
    if(!RequireBackpack()) return;
    if(IsPlayersHome(HomeAddress(m_Interior))) {
        if(!CanUseHomeSpot(HomeUse::Work)) {
            SetDialogue(HasHomeSpot(HomeUse::Work)?"[도구 제작] 지정한 작업 자리로 이동하세요. "+HomeSpotDirections(HomeUse::Work):
                "[도구 제작] 내 거처에서 Ctrl+Enter를 열고 3으로 작업 자리를 지정하세요.");
            return;
        }
    } else if(InteractionSiteType()!=TypeId(FacilityType::FabricationRepairWorkshop)) {
        SetDialogue("[도구 제작] 내 거처의 작업 자리나 제작·정비공방에서 T를 누르세요.");return;
    }
    if(m_HasGatheringTool) { SetDialogue("[도구 제작] 이미 기본 채굴 도구를 가지고 있습니다."); return; }
    if(m_Knowledge[0]<1 || m_Resources[0]<6 || m_Resources[1]<6) {
        SetDialogue("[도구 제작] 건축 기초 지식과 배낭의 목재 6개, 석재 6개가 필요합니다."); return;
    }
    m_Resources[0]-=6; m_Resources[1]-=6; m_HasGatheringTool=true;
    SetDialogue("[도구 제작 완료] 기본 채굴 도구를 만들었습니다.\n채굴·광물선별장 입구에서 G로 표층 광석을 얻을 수 있습니다.");
    m_FeedbackItem=ItemArt::Pick;
    m_Sounds.emit(GameSound::Cue::Craft);
}

namespace {
constexpr int Scrap=2, Ore=3, Electronics=10, MachineParts=11, EnergyCell=16;
}

int PrototypeWorld::PlayerCity() const
{
    if(m_Interior.model>=0) {
        const int district=m_Interior.facility?m_Facilities[m_Interior.index].district:m_Buildings[m_Interior.index].district;
        return MonitoringCityForDistrict(district);
    }
    return MonitoringCityForDistrict(MonitoringDistrictAt(m_PlayerX,m_PlayerY));
}

int PrototypeWorld::WorkshopCityAt(int site) const
{
    if(site>=0)
        for(int city=0;city<int(m_CityWorkshops.size());++city)
            if(m_CityWorkshops[city].site==site) return city;
    return -1;
}

bool PrototypeWorld::HasDrill() const
{
    return m_HasDrill;
}

CameraProjection::Point PrototypeWorld::WorkshopBench(int model)
{
    // The doorstep and the production floor can have different elevations.
    // Use the same supported location for AI, visuals and item picking.
    static thread_local std::array<CameraProjection::Point,ModularBuildings::ModelCount> desks{};
    static thread_local std::array<bool,ModularBuildings::ModelCount> ready{};
    if(model<0 || model>=ModularBuildings::ModelCount) return {};
    if(ready[model]) return desks[model];
    const auto door=ModularBuildings::MainEntry(model).position;
    const auto* layout=BuildingInterior::Get(model);
    const float sign=door.x>0.f?-1.f:1.f;
    if(layout) for(float depth:{2.2f,2.6f,1.8f,3.1f,3.6f,4.2f,5.f,5.7f})
        for(float offset:{1.8f,2.15f,2.5f,2.85f,3.2f}) {
            CameraProjection::Point p={door.x+sign*offset,door.y+depth,door.z};
            float z=0;int floor=0;
            if(!layout->TryMove(p.x,p.y,p.z,z,0.f,&floor) || floor!=0) continue;
            p.z=z;
            if(!layout->IsFlatInteriorSpot(p,0)) continue;
            if(!layout->TryMove(p.x-sign*1.15f,p.y,p.z,z,0.f,&floor) ||
               floor!=0 || std::abs(p.z-z)>.18f) continue;
            ready[model]=true;
            return desks[model]=p;
        }
    return {door.x+sign*1.8f,door.y+2.2f,door.z};
}

bool PrototypeWorld::WorkshopSafe(int site)
{
    const auto access=WorkAccess(site);
    for(const auto& guard:m_Guards) {
        if(guard.disabled) continue;
        const auto p=guard.Position();
        if(std::abs(p[0]-access[0])<=kGuardPursuitLimit &&
           std::hypot(p[0]-access[0],p[1]-access[1])<=kGuardPursuitLimit) return false;
    }
    return true;
}

bool PrototypeWorld::AtProductionBench(ResidentNpc& npc,int site,int task,float dt)
{
    if(site<0 || npc.threatWait>0.f || npc.machineRecovery>0.f || m_WorldSeconds<npc.nextShift) return false;
    const auto target=HomeEntrance(site);
    if(target.model<0 || !ModularBuildings::HasOperableMainDoor(target.model)) return false;
    if(npc.jobSite<0) {
        if((npc.workRoute.empty() || npc.workDestination!=site) && !WorkshopSafe(site)) {
            npc.nextShift=m_WorldSeconds+6.f;
            npc.goalX=npc.worldX; npc.goalY=npc.worldY;
            npc.workRoute.clear();
            return false;
        }
        if(!AtWorkStation(npc,site)) return false;
        if(!WorkshopSafe(site)) {
            npc.workRoute.clear();
            npc.nextShift=m_WorldSeconds+6.f;
            return false;
        }
        if(std::any_of(m_Residents.begin(),m_Residents.end(),[&](const ResidentNpc& other) {
            return other.IsAutonomous() && other.jobSite==site;
        })) {
            npc.rethinkAt=m_WorldSeconds+1.f;
            return false;
        }
        npc.jobSite=site;
        npc.jobTask=task;
        npc.jobProgress=0.f;
        npc.workRoute.clear();
        npc.rethinkAt=m_WorldSeconds;
    }
    if(npc.jobTask!=task || npc.jobSite!=site || npc.floor!=0) return false;
    const auto& door=ModularBuildings::MainEntry(target.model);
    const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
    if(npc.interior.model<0 || local.y<door.position.y+.85f) {
        WalkResidentThroughDoor(npc,target,true);
        return false;
    }
    if(npc.interior.index!=target.index || npc.interior.facility!=target.facility) return false;
    auto bench=WorkshopBench(target.model);
    bench.x+=door.position.x>0.f?1.15f:-1.15f;
    const auto point=ModularBuildings::Rotate(bench,target.facingX,target.facingY);
    npc.goalX=target.x+WorldContent::MetresToTiles(point.x);
    npc.goalY=target.y+WorldContent::MetresToTiles(point.y);
    if(std::hypot(local.x-bench.x,local.y-bench.y)>.09f) return false;
    npc.jobProgress+=dt;
    if(npc.jobProgress<kBenchDuration) return false;
    npc.jobProgress=0.f;
    npc.jobTask=LeavingShop;
    return true;
}

bool PrototypeWorld::LeaveWorkshop(ResidentNpc& npc)
{
    const auto target=HomeEntrance(npc.jobSite);
    npc.jobTask=LeavingShop; npc.jobProgress=0.f;
    if(target.model>=0) {
        // The threshold can be level with the ground while still inside the
        // frontage. Finish the exit before choosing the next street waypoint.
        const auto local=InteriorLocalPosition(target,npc.worldX,npc.worldY,npc.elevation);
        const auto door=ModularBuildings::MainEntry(target.model).position;
        const bool clearingDoor=std::abs(local.x-door.x)<1.4f &&
            local.y>door.y-2.4f && local.y<=door.y+.1f;
        if(npc.interior.model>=0 || npc.usesBuildingSurface || clearingDoor) {
            WalkResidentThroughDoor(npc,target,false);
            return true;
        }
    }
    npc.jobSite=-1;
    npc.workDestination=-1;
    npc.workRoute.clear();
    npc.rethinkAt=m_WorldSeconds;
    return false;
}

void PrototypeWorld::AssignCityWorkshops()
{
    for(int city=0;city<int(m_CityWorkshops.size());++city) {
        auto& shop=m_CityWorkshops[city];
        if(city==m_StartCity && m_LocalWorker>=0 && m_LocalWorkshop>=0) {
            shop.site=m_LocalWorkshop; shop.worker=m_LocalWorker;
            continue;
        }
        // Prefer an existing repair workshop with a short, walkable commute.
        // Reuse a local production bench or a supply shop service counter in sparse layouts.
        for(auto type:{FacilityType::FabricationRepairWorkshop,FacilityType::TextileWorkshop,FacilityType::DailySupplyShop}) {
            std::vector<std::tuple<int,int,int>> candidates;
            for(int site=0;site<int(m_Facilities.size()+m_Buildings.size());++site) {
                const auto lot=GetWorkSite(site);
                if(lot.type!=TypeId(type) || MonitoringCityForDistrict(lot.district)!=city) continue;
                for(int i=0;i<int(m_Residents.size());++i) {
                    const auto& npc=m_Residents[i];
                    if(npc.village!=city || npc.home<0) continue;
                    const auto door=GetWorkSite(npc.home).access;
                    candidates.emplace_back(abs(door[0]-lot.access[0])+abs(door[1]-lot.access[1]),site,i);
                }
            }
            std::sort(candidates.begin(),candidates.end());
            for(const auto& candidate:candidates) {
                const int site=std::get<1>(candidate), worker=std::get<2>(candidate);
                const auto home=GetWorkSite(m_Residents[worker].home).access,door=GetWorkSite(site).access;
                if(VillagePath(home,door).empty() && VillagePath(home,door,100).empty()) continue;
                shop.site=site; shop.worker=worker; break;
            }
            if(shop.site>=0) break;
        }
    }
}

std::string PrototypeWorld::PoweredWorkshopNote(int city) const
{
    if(city<0 || m_CityWorkshops[city].site<0) return "도시에서 F1로 현지 공방 주소를 확인하세요.";
    const auto& shop=m_CityWorkshops[city];
    const auto locker=m_PlayerLockers.find(shop.site);
    const int emptyCells=locker==m_PlayerLockers.end()?0:locker->second[ItemArt::EmptyCell];
    const std::string spent=emptyCells>0?" · 내 공방 보관함에 빈 셀 "+std::to_string(emptyCells)+"개":"";
    const std::string refining=shop.oreOrder==OreOrder::Ready?" · Enter 광석 가공품 수령":
        shop.oreOrder==OreOrder::Pending?" · 주민 광석 가공 대기":
        " · B 광석 직접 가공 · Shift+T 주민 가공 의뢰";
    switch(shop.stage) {
    case WorkshopStage::Idle: return "Enter 구동축 제작/장착 · Shift+T 주민에게 조립 의뢰";
    case WorkshopStage::ShaftOrdered: return "구동축 조립 대기 · 동력 지식, 고철 1·기계부품 1 · Enter 직접 제작 가능";
    case WorkshopStage::ShaftReady: return "구동축 준비 · 전자부품 1·충전된 셀 1로 Enter 또는 Shift+T 가동";
    case WorkshopStage::Powered: return "공작기계 가동 중 · Enter 착암기 직접 제작 · 지식과 고철 1·기계부품 1 필요"+refining;
    case WorkshopStage::DrillReady: return "착암기 완성 · Shift+T 착암기 수령"+refining+spent;
    case WorkshopStage::DrillCollected: return "착암기 보유 · 채굴장 Shift+G 암반 채굴"+refining+spent;
    }
    return {};
}

bool PrototypeWorld::CanOperateWorkSite(int site)
{
    if(m_PlayerFloor!=0) return false;
    if(m_Interior.model>=0) return site==HomeAddress(m_Interior);
    if(m_PlayerUsesBuildingSurface) return false;

    const auto access=WorkAccess(site);
    const float dx=access[0]-m_PlayerX,dy=access[1]-m_PlayerY;
    if(std::hypot(dx,dy)>WorldContent::MetresToTiles(1.5f)) return false;
    for(int step=1;step<=8;++step) {
        if(!CanWalk(m_PlayerX+dx*step/8.f,m_PlayerY+dy*step/8.f)) return false;
    }
    return true;
}

bool PrototypeWorld::ActivateWorkshop(CityWorkshop& shop,bool usePlayerShaft)
{
    const auto locker=m_PlayerLockers.find(shop.site);
    const auto partsAvailable=[&](int item) {
        return m_Resources[item]>0 || (locker!=m_PlayerLockers.end() && locker->second[item]>0);
    };
    if(!partsAvailable(Electronics) || !partsAvailable(EnergyCell)) {
        SetDialogue("[동력 공방] 배낭이나 이 공방의 개인 보관함에 전자부품 1개와 충전된 셀 1개가 필요합니다.");
        return false;
    }

    if(usePlayerShaft) --m_Resources[ItemArt::Shaft];
    --(m_Resources[Electronics]>0?m_Resources[Electronics]:locker->second[Electronics]);
    --(m_Resources[EnergyCell]>0?m_Resources[EnergyCell]:locker->second[EnergyCell]);
    shop.stage=WorkshopStage::Powered;
    shop.cellOwner=m_ControlledResident;
    RecordMonitorEvent(WorkshopCityAt(shop.site),"workshop_powered",
        "공방의 동력 공작기계가 가동됐습니다.",GetWorkSite(shop.site).district);
    return true;
}

void PrototypeWorld::FinishWorkshopDrill(CityWorkshop& shop,bool player)
{
    // The stage already records the one installed cell and prevents a second payout.
    shop.stage=player?WorkshopStage::DrillCollected:WorkshopStage::DrillReady;
    if(player) m_HasDrill=true;
    if(shop.cellOwner==m_ControlledResident) ++m_PlayerLockers[shop.site][ItemArt::EmptyCell];
    else {
        const auto owner=std::find_if(m_Remains.begin(),m_Remains.end(),[&](const auto& remains) {
            return remains.resident==shop.cellOwner;
        });
        if(owner!=m_Remains.end()) ++owner->lockers[shop.site][ItemArt::EmptyCell];
    }
}

bool PrototypeWorld::UsePlayerWorkshop()
{
    const int city=WorkshopCityAt(CurrentWorkSite());
    if(city<0) return false;
    auto& shop=m_CityWorkshops[city];
    if(!CanOperateWorkSite(shop.site)) {
        SetDialogue("[동력 공방] 공방 입구나 작업대 앞으로 이동하세요.");
        return true;
    }
    if(shop.oreOrder==OreOrder::Ready) {
        CollectRefinedOre(shop);
        return true;
    }
    if(shop.stage==WorkshopStage::DrillReady) {
        OperatePoweredWorkshop();
        return true;
    }
    if(shop.stage==WorkshopStage::DrillCollected) {
        if(m_Resources[ItemArt::Ore]>0) RefineOreDirectly(shop);
        else SetDialogue("[동력 공방] "+PoweredWorkshopNote(city));
        return true;
    }

    const bool shaft=shop.stage==WorkshopStage::Idle || shop.stage==WorkshopStage::ShaftOrdered;
    if(shop.stage==WorkshopStage::ShaftReady || (shaft && m_Resources[ItemArt::Shaft]>0)) {
        if(ActivateWorkshop(shop,shaft)) {
            SetDialogue("[동력 공방] 구동축과 충전된 셀로 공작기계를 가동했습니다. Enter로 착암기를 제작할 수 있습니다.");
            m_FeedbackItem=ItemArt::Shaft;
        }
        return true;
    }
    if(!shaft && HasDrill()) {
        if(m_Resources[ItemArt::Ore]>0) RefineOreDirectly(shop);
        else SetDialogue("[동력 공방] "+PoweredWorkshopNote(city));
        return true;
    }
    if(m_PlayerDiscovery<=0) {
        SetDialogue("[동력 공방] 정비서를 학습하고 P로 동력 원리를 먼저 연구하세요.");
        return true;
    }
    if(m_Resources[Scrap]<kWorkshopMaterialCost || m_Resources[MachineParts]<kWorkshopMaterialCost) {
        SetDialogue("[동력 공방] 배낭에 고철 1개와 기계부품 1개가 필요합니다.");
        return true;
    }
    m_Resources[Scrap]-=kWorkshopMaterialCost;
    m_Resources[MachineParts]-=kWorkshopMaterialCost;
    if(shaft) {
        ++m_Resources[ItemArt::Shaft];
        shop.stage=WorkshopStage::Idle;
        SetDialogue("[구동축 제작] 구동축을 배낭에 넣었습니다. Enter로 공방에 장착하세요.");
        m_FeedbackItem=ItemArt::Shaft;
    } else {
        FinishWorkshopDrill(shop,true);
        SetDialogue("[착암기 제작] 착암기를 장비했습니다. 사용한 빈 셀은 이 공방의 개인 보관함에 있습니다.");
        m_FeedbackItem=ItemArt::Drill;
    }
    RecordMonitorEvent(city,shaft?"shaft_assembled":"drill_built",
        shaft?"플레이어가 구동축을 조립했습니다.":"플레이어가 착암기를 제작했습니다.",GetWorkSite(shop.site).district);
    return true;
}

void PrototypeWorld::OperatePoweredWorkshop()
{
    if(!RequireBackpack()) return;
    const int city=WorkshopCityAt(CurrentWorkSite());
    if(city<0 && m_ConversingResident>=0) {
        const int resident=FindResidentForAction();
        if(resident<0) {SetDialogue("[가공 의뢰] 공방 주민에게 가까이 가세요.");return;}
        auto& workshop=m_CityWorkshops[m_Residents[resident].village];
        if(workshop.worker!=resident) {SetDialogue("[가공 의뢰] 이 도시의 동력 공방 담당자를 찾으세요.",resident);return;}
        OrderOreRefining(workshop,resident);
        return;
    }
    if(city<0) {
        SetDialogue("[동력 공방] 이 도시의 동력 공방에서 조작하세요. F1로 주소를 확인하세요."); return;
    }
    auto& shop=m_CityWorkshops[city];
    const auto previous=shop.stage;
    if(shop.stage==WorkshopStage::Idle) {
        if(shop.worker<0) { SetDialogue("[동력 공방] 조립을 맡을 공방 주민이 없습니다."); return; }
        shop.stage=WorkshopStage::ShaftOrdered;
    } else if(shop.stage==WorkshopStage::ShaftReady) {
        if(!ActivateWorkshop(shop,false)) return;
    } else if(shop.stage==WorkshopStage::DrillReady) {
        shop.stage=WorkshopStage::DrillCollected;
        m_HasDrill=true;
    } else if(shop.stage>=WorkshopStage::Powered) {
        if(!CanOperateWorkSite(shop.site)) {SetDialogue("[가공 의뢰] 공방 입구나 작업대 앞으로 이동하세요.");return;}
        if(shop.oreOrder==OreOrder::Ready) CollectRefinedOre(shop);
        else {
            const int speaker=m_ConversingResident>=0?FindResidentForAction():-1;
            OrderOreRefining(shop,speaker==shop.worker?speaker:-1);
        }
        return;
    }
    SetDialogue("[동력 공방] "+PoweredWorkshopNote(city)+"\n배낭의 전자부품·셀은 V로 보관하고, 고철·기계부품은 공방 주민 앞에서 Shift+Y로 건네세요.");
    if(previous==WorkshopStage::DrillReady) m_FeedbackItem=ItemArt::Drill;
    else if(previous==WorkshopStage::ShaftReady) m_FeedbackItem=ItemArt::Shaft;
}

void PrototypeWorld::RefineOreDirectly(CityWorkshop& shop)
{
    if(!CanOperateWorkSite(shop.site) || shop.stage<WorkshopStage::Powered) {
        SetDialogue("[광석 가공] 복구한 동력 공방의 작업대나 입구에서 가공하세요.");return;
    }
    if(m_PlayerDiscovery<=0) {
        SetDialogue("[광석 가공] 먼저 공방의 동력 원리를 연구하세요.");return;
    }
    if(m_Resources[ItemArt::Ore]<kOreBatchSize || m_Resources[ItemArt::Cell]<=0) {
        SetDialogue("[광석 가공] 배낭에 광석 "+std::to_string(kOreBatchSize)+"개와 충전 셀 1개가 필요합니다.");return;
    }
    m_Resources[ItemArt::Ore]-=kOreBatchSize;
    --m_Resources[ItemArt::Cell];
    ++m_Resources[ItemArt::MachinePart];
    ++m_Resources[ItemArt::EmptyCell];
    RecordMonitorEvent(WorkshopCityAt(shop.site),"ore_refined","플레이어가 광석을 기계부품으로 가공했습니다.",GetWorkSite(shop.site).district);
    SetDialogue("[광석 가공] 기계부품 1개와 빈 셀 1개를 배낭에 넣었습니다.");
    m_FeedbackItem=ItemArt::MachinePart;
}

void PrototypeWorld::OrderOreRefining(CityWorkshop& shop,int speaker)
{
    if(shop.stage<WorkshopStage::Powered) {
        SetDialogue("[가공 의뢰] 공방의 공작기계를 먼저 복구하세요.",speaker);return;
    }
    if(shop.oreOrder!=OreOrder::None) {
        SetDialogue(shop.oreOrder==OreOrder::Ready?"[가공 의뢰] 공방에서 Enter로 기계부품과 빈 셀을 받으세요.":
            "[가공 의뢰] 이미 맡긴 광석이 있습니다. 공방 담당자가 가공할 차례를 기다립니다.",speaker);
        return;
    }
    if(shop.worker<0 || !m_Residents[shop.worker].IsAutonomous() || m_Residents[shop.worker].personalKnowledge<=0) {
        SetDialogue("[가공 의뢰] 동력 원리를 배운 현지 공방 담당자가 필요합니다.",speaker);return;
    }
    if(m_Residents[shop.worker].relationship<0 || m_Residents[shop.worker].social.trust< -5) {
        SetDialogue("[가공 의뢰] 공방 담당자가 의뢰를 맡지 않겠다고 합니다.",speaker);return;
    }
    if(m_Resources[ItemArt::Ore]<kOreBatchSize || m_Resources[ItemArt::Cell]<=0) {
        SetDialogue("[가공 의뢰] 배낭에 광석 "+std::to_string(kOreBatchSize)+"개와 충전 셀 1개가 필요합니다.",speaker);return;
    }
    m_Resources[ItemArt::Ore]-=kOreBatchSize;
    --m_Resources[ItemArt::Cell];
    shop.oreOrder=OreOrder::Pending;
    ReconsiderResidentWork(shop.worker);
    SetDialogue("[가공 의뢰] 광석과 충전 셀을 맡겼습니다. 주민이 공방에서 가공을 마치면 Enter로 받으세요.",speaker);
}

// Ready orders already own their output. Rendering them never creates a
// second inventory item or a second save record.
bool PrototypeWorld::HasBenchOutput(int item) const
{
    const int city=WorkshopCityAt(HomeAddress(m_Interior));
    if(city<0 || m_PlayerFloor!=0) return false;
    const auto& shop=m_CityWorkshops[city];
    return (item==ItemArt::Shaft && shop.stage==WorkshopStage::ShaftReady) ||
           (item==ItemArt::Drill && shop.stage==WorkshopStage::DrillReady) ||
           (item==ItemArt::MachinePart && shop.oreOrder==OreOrder::Ready);
}

bool PrototypeWorld::CanCollectBenchOutput(int item) const
{
    if(!HasBenchOutput(item) || IsIncapacitated() || m_Sleeping || BackpackBusy()) return false;
    PrepareRoom();
    return m_ProductionDesk>=0 && CanReachFurniture(m_ProductionDesk,1.5f);
}

void PrototypeWorld::CollectBenchOutput(int item)
{
    if(!HasBenchOutput(item)) return;
    if(!CanCollectBenchOutput(item)) {SetDialogue("[공방] 완성품이 놓인 작업대 앞으로 이동하세요.");return;}
    if(!RequireBackpack()) return;
    auto& shop=m_CityWorkshops[WorkshopCityAt(HomeAddress(m_Interior))];
    if(item==ItemArt::MachinePart) CollectRefinedOre(shop);
    else if(item==ItemArt::Drill) OperatePoweredWorkshop();
    else SetDialogue("[공방] 조립한 구동축입니다. 전자부품 1개와 충전 셀 1개를 준비하고 Enter로 가동하세요.");
}

void PrototypeWorld::CollectRefinedOre(CityWorkshop& shop)
{
    if(120-ResourceLoad()<2) {
        SetDialogue("[가공품 수령] 기계부품과 빈 셀을 함께 담을 배낭 공간 2개가 필요합니다.");return;
    }
    SettleOreOrder(shop,m_Resources);
    SetDialogue("[가공품 수령] 기계부품 1개와 빈 셀 1개를 배낭에 넣었습니다.");
    m_FeedbackItem=ItemArt::MachinePart;
}

void PrototypeWorld::UpdateOreOrder(ResidentNpc& npc,CityWorkshop& shop,float dt)
{
    if(shop.stage<WorkshopStage::Powered || !AtProductionBench(npc,shop.site,RefineOre,dt)) return;
    shop.oreOrder=OreOrder::Ready;
    auto& social=npc.social;
    if(social.lastReward<0.f || m_WorldSeconds-social.lastReward>=DayLighting::SecondsPerDay) {
        social.lastReward=m_WorldSeconds;
        social.respect=SocialBound(social.respect+1,0);
        RememberPlayer(shop.worker,SocialEvent::Cooperative,ItemArt::MachinePart,0);
    }
    RecordMonitorEvent(npc.village,"ore_refined","공방 주민이 의뢰받은 광석을 기계부품으로 가공했습니다.",GetWorkSite(shop.site).district);
    FinishResidentWork(npc);
}

void PrototypeWorld::SettleOreOrder(CityWorkshop& shop,PlayerInventory& destination)
{
    if(shop.oreOrder==OreOrder::None) return;
    if(shop.oreOrder==OreOrder::Pending) {
        destination[ItemArt::Ore]+=kOreBatchSize;
        ++destination[ItemArt::Cell];
    } else {
        ++destination[ItemArt::MachinePart];
        ++destination[ItemArt::EmptyCell];
    }
    shop.oreOrder=OreOrder::None;
}

void PrototypeWorld::UpdatePoweredWork(ResidentNpc& npc,CityWorkshop& shop,float dt)
{
    const bool shaft=shop.stage==WorkshopStage::ShaftOrdered;
    if((!shaft && shop.stage!=WorkshopStage::Powered) || npc.personalKnowledge<=0 ||
       npc.belongings[Scrap]<kWorkshopMaterialCost || npc.belongings[MachineParts]<kWorkshopMaterialCost ||
       !AtProductionBench(npc,shop.site,shaft?MakeShaft:MakeDrill,dt)) return;
    npc.belongings[Scrap]-=kWorkshopMaterialCost;
    npc.belongings[MachineParts]-=kWorkshopMaterialCost;
    if(shaft) shop.stage=WorkshopStage::ShaftReady;
    else FinishWorkshopDrill(shop,false);
    RecordMonitorEvent(npc.village,shaft?"shaft_assembled":"drill_built",
        shaft?"주민이 구동축을 조립했습니다.":"주민이 동력 공작기계로 착암기를 제작했습니다.",GetWorkSite(shop.site).district);
    FinishResidentWork(npc);
}

int PrototypeWorld::RemainingPowerCharges(const Facility& site) const
{
    const int capacity=WorldContent::kSiteBalance[site.type].restoredPerDay;
    return capacity-(site.powerChargeDay==DayLighting::WorldDay(m_WorldSeconds)?site.powerChargesToday:0);
}

std::string PrototypeWorld::PowerStationNote(const Facility& site) const
{
    if(!site.powerRestored) return "발전 정지 · Q 조사 및 K 학습 · Enter 전자부품 1·기계부품 1로 복구";
    return "독립 발전 가동 · 오늘 충전 가능 "+std::to_string(RemainingPowerCharges(site))+"회 · Enter 빈 셀 충전";
}

bool PrototypeWorld::UsePowerStation(bool allowRepair)
{
    const int index=FindNearbyFacility();
    if(index<0 || m_Facilities[index].type!=TypeId(FacilityType::IntegratedPowerFacility)) return false;
    auto& site=m_Facilities[index];
    if(!CanOperateWorkSite(index)) {
        SetDialogue("[전력시설] 전력시설 입구나 제어 설비 앞으로 이동하세요.");
        return true;
    }
    if(!site.powerRestored) {
        if(!allowRepair) {
            SetDialogue("[충전] Enter로 독립 발전기를 먼저 복구하세요.");
            return true;
        }
        if(!site.inspected || !site.studied) {
            SetDialogue("[전력시설] Q로 조사하고 K로 운전 자료를 학습하세요.");
            return true;
        }
        if(m_Resources[Electronics]<1 || m_Resources[MachineParts]<1) {
            SetDialogue("[전력시설] 발전기 복구에 전자부품 1개와 기계부품 1개가 필요합니다.");
            return true;
        }
        --m_Resources[Electronics];
        --m_Resources[MachineParts];
        site.powerRestored=true;
        RecordMonitorEvent(MonitoringCityForDistrict(site.district),"power_restored",
            "통합전력시설의 독립 발전기가 복구됐습니다.",site.district);
        SetDialogue("[전력시설] "+PowerStationNote(site));
        return true;
    }
    if(m_Resources[ItemArt::EmptyCell]<=0) {
        SetDialogue("[충전] 배낭에 빈 에너지 셀이 필요합니다.");
        return true;
    }
    if(RemainingPowerCharges(site)<=0) {
        SetDialogue("[충전] 오늘 발전량을 모두 썼습니다. 다음 날 충전할 수 있습니다.");
        return true;
    }
    const float day=DayLighting::WorldDay(m_WorldSeconds);
    if(site.powerChargeDay!=day) {
        site.powerChargeDay=day;
        site.powerChargesToday=0;
    }
    --m_Resources[ItemArt::EmptyCell];
    ++m_Resources[EnergyCell];
    ++site.powerChargesToday;
    SetDialogue("[충전] 에너지 셀 1개를 충전했습니다. 오늘 남은 충전 "+std::to_string(RemainingPowerCharges(site))+"회.");
    m_FeedbackItem=EnergyCell;
    return true;
}

void PrototypeWorld::DrillBedrock()
{
    if(!RequireBackpack()) return;
    const int index=FindNearbyFacility();
    if(index<0 || m_Facilities[index].type!=TypeId(FacilityType::MineralExtractionSorting)) {
        SetDialogue("[암반 채굴] 채굴·광물선별장 입구에서 암반을 찾으세요."); return;
    }
    auto& site=m_Facilities[index];
    if(!site.inspected) { SetDialogue("[암반 채굴] Q로 광맥을 조사하세요."); return; }
    if(site.bedrockMined) { SetDialogue("[암반 채굴] 이 암반 광맥의 광석은 모두 회수했습니다."); return; }
    if(HasDrill() && !m_DrillUses) {SetDialogue("착암기가 마모되었습니다. 작업대에서 기계부품 1개로 수리하세요. (B → 착암기)");return;}
    if(!HasDrill()) {
        SetDialogue("[암반 채굴] 휴대용 착암기가 필요합니다. 표층 광석은 기본 채굴 도구로 G 채집."); return;
    }
    const int amount=ResourceFor(site.type).amount;
    if(120-ResourceLoad()<amount) { SetDialogue("[암반 채굴] 광석을 담을 배낭 공간이 부족합니다."); return; }
    if(m_WorldSeconds<m_GatherReadyAt) return;
    const float effort=PhysicalEffort(2.f);
    if(m_Stamina<effort) { SetDialogue("[암반 채굴] 기력이 부족합니다. 잠시 쉬고 다시 시도하세요."); return; }
    m_Resources[Ore]+=amount;
    site.bedrockMined=true;
    Gesture(6);
    --m_DrillUses;
    m_Contamination=fminf(100.f,m_Contamination+(m_Outfit==ItemArt::Workwear?2.f:4.f));
    m_Stamina-=effort;
    m_GatherReadyAt=m_WorldSeconds+1.f;
    SetDialogue("[암반 채굴] 착암기로 단단한 암반을 뚫어 광석 "+std::to_string(amount)+"개를 회수했습니다.");
}

// Derive the optional guide from world state, including earlier saves and
// supplies gathered before the player learned about the pump.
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

std::string PrototypeWorld::PumpNote() const
{
    switch(m_PumpState) {
    case PumpState::Broken:
        if(m_LocalWorkshop>=0 && m_Facilities[m_LocalWorkshop].studied)
            return "공방 기록 확보 · 급수대에서 Enter로 펌프 손잡이를 점검하세요.";
        return "보충 펌프 고장 · F1로 정비공방 위치 확인 후 Q 조사 · K 정비 기록 읽기";
    case PumpState::Diagnosed:
        if(m_Resources[ItemArt::Wood]>=2) return "손잡이 균열 확인 · Enter로 목재 2개를 사용해 교체하세요.";
        return "손잡이 균열 확인 · 공방에서 G로 목재를 모아 배낭에 2개를 넣고 급수대에서 Enter로 교체하세요.";
    case PumpState::Repaired:
        return "손잡이 교체 완료 · 탱크에 빈자리가 있을 때 Enter로 시험 가동하세요.";
    case PumpState::Operational:
        if(!m_PumpReserve) return "비축조가 비었습니다. 탱크에 남은 식수만 이용할 수 있습니다.";
        if(m_WaterServings==8) return "탱크가 가득 찼습니다. 비축조 잔량 "+std::to_string(m_PumpReserve)+"회분.";
        return "보충 펌프 정상 · Enter로 비축 식수를 옮깁니다. 비축조 잔량 "+std::to_string(m_PumpReserve)+"회분.";
    }
    return {};
}

void PrototypeWorld::ServiceWaterPump()
{
    if(!NearWaterPoint() && InteractionSiteType()==TypeId(FacilityType::IntegratedWaterFacility)) {
        if(!m_Resources[4]) {SetDialogue("[정수] 시설에서 F로 원수를 확보하세요.");return;}
        if(m_Thirst>=99.f) {SetDialogue("[정수] 지금은 물이 충분합니다.");return;}
        --m_Resources[4];
        m_Thirst=fminf(100.f,m_Thirst+kWaterRecovery);
        SetDialogue("[정수] 수자원시설에서 내 원수 한 개를 정수해 마셨습니다.");return;
    }
    if(!NearWaterPoint()) { SetDialogue("[급수 설비] 시작 마을의 청록 수도전 곁에서 점검합니다."); return; }
    if(!m_WaterInspected) { SetDialogue("[급수 설비] Q로 설비 표지를 조사하세요."); return; }
    if(m_PumpState==PumpState::Broken) {
        if(m_LocalWorkshop>=0 && m_Facilities[m_LocalWorkshop].studied) m_PumpState=PumpState::Diagnosed;
        SetDialogue(PumpNote()); return;
    }
    if(m_PumpState==PumpState::Diagnosed) {
        if(m_Resources[0]<2) { SetDialogue(PumpNote()); return; }
        m_Resources[0]-=2;
        m_PumpState=PumpState::Repaired;
        m_Sounds.emit(GameSound::Cue::Repair);
        SetDialogue(PumpNote()); return;
    }
    const int amount=(std::min)(2,(std::min)(8-m_WaterServings,m_PumpReserve));
    if(amount==0) {
        SetDialogue(m_PumpReserve==0?"[급수 설비] 비축조가 비었습니다.":"[급수 설비] 탱크가 가득 찼습니다. 식수 사용 후 가동하세요.");
        return;
    }
    const int before=m_WaterServings;
    m_WaterServings+=amount;
    m_PumpReserve-=amount;
    const bool first=m_PumpState==PumpState::Repaired;
    m_PumpState=PumpState::Operational;
    m_Sounds.emit(GameSound::Cue::Pump);
    if(first) m_Sounds.emit(GameSound::Cue::Restored);
    m_PumpFlowUntil=m_WorldSeconds+4.f;
    m_LastPumpVisitor=-1;
    if(first) RecordMonitorEvent(m_StartCity,"pump_restored","급수 펌프 시험 가동 완료");
    SetDialogue(std::string(first?"[복구 완료] 급수 펌프가 작동합니다. 주민도 식수를 이용합니다.\n":"[급수 설비 가동] ")+
                "탱크 "+std::to_string(before)+" → "+
                std::to_string(m_WaterServings)+"회분. "+PumpNote());
}

// The guard follows the last traversable approach segment and never leaves the supply site.
std::array<float,2> PrototypeWorld::DistrictGuard::Position() const
{
    return {{home[0]+(approach[0]-home[0])*offset,
             home[1]+(approach[1]-home[1])*offset}};
}

int PrototypeWorld::GuardStrip(float x)
{
    return (std::max)(0,(std::min)(kWorldSide/32,(int(std::floor(x))+kWorldExtent)/32));
}

void PrototypeWorld::IndexGuardCandidates()
{
    for(auto& strip:m_GuardCandidates) strip.clear();
    // The widest guard radius is four tiles. Exact range and line of sight remain in consider().
    for(int i=0;i<int(m_Residents.size());++i) {
        if(!m_Residents[i].IsAutonomous()) continue;
        const float x=m_Residents[i].worldX;
        for(int strip=GuardStrip(x-4.f);strip<=GuardStrip(x+4.f);++strip)
            m_GuardCandidates[strip].push_back(i);
    }
}

void PrototypeWorld::UpdateSupplyGuard(DistrictGuard& guard,float dt)
{
    guard.impactRemaining=fmaxf(0.f,guard.impactRemaining-dt);
    if(guard.disabled) {
        guard.collapseRemaining=fmaxf(0.f,guard.collapseRemaining-dt);
        return;
    }
    if(guard.state==GuardState::Recovering && guard.timer>0.f) {
        guard.timer=fmaxf(0.f,guard.timer-dt);
        return;
    }
    const auto& home=guard.home;
    const auto pos=guard.Position();
    int selected=NoTarget;
    float best=100.f, targetX=0.f, targetY=0.f;
    auto consider=[&](int id,float x,float y) {
        const float ox=guard.patrol?pos[0]:float(home[0]),oy=guard.patrol?pos[1]:float(home[1]);
        const float radius=guard.patrol?4.f:3.f;
        if(std::abs(x-ox)>radius || std::abs(y-oy)>radius || hypotf(x-ox,y-oy)>radius) return;
        const float dx=x-pos[0],dy=y-pos[1],distance=dx*dx+dy*dy;
        if(distance>=best) return;
        for(int i=1;i<=12;++i)
            if(!CanWalk(pos[0]+dx*i/12.f,pos[1]+dy*i/12.f)) return;
        selected=id; best=distance; targetX=x; targetY=y;
    };
    // Commit the warning and strike to one target; losing sight cancels that attack.
    if(guard.state==GuardState::Windup) {
        if(guard.target==PlayerTarget && m_Interior.model<0 && !IsIncapacitated()) consider(PlayerTarget,m_PlayerX,m_PlayerY);
        if(guard.target>=0) {
            const auto& npc=m_Residents[guard.target];
            if(npc.IsAutonomous() && npc.interior.model<0) consider(guard.target,npc.worldX,npc.worldY);
        }
    } else {
        if(m_Interior.model<0 && !IsIncapacitated()) consider(PlayerTarget,m_PlayerX,m_PlayerY);
        for(int i:m_GuardCandidates[GuardStrip(guard.patrol?pos[0]:float(home[0]))]) {
            const auto& npc=m_Residents[i];
            if(npc.IsAutonomous() && npc.interior.model<0 && npc.machineRecovery<=0.f) consider(i,npc.worldX,npc.worldY);
        }
    }
    if(selected==NoTarget) {
        guard.target=NoTarget;
        guard.state=GuardState::Idle;
        guard.timer=0.f;
        if(guard.patrol) {
            // Survey units pause to scan at regular intervals while idle.
            // Their route, warning time and encounter reach remain unchanged.
            const bool scan=guard.Surveyor() && std::fmod(m_WorldSeconds+float(std::abs(guard.home[0])%8),8.f)<1.25f;
            const float stride=scan?0.f:guard.Surveyor()?.166f:.14f;
            guard.offset=(std::max)(0.f,(std::min)(1.f,guard.offset+(guard.outbound?1.f:-1.f)*dt*stride));
            if(guard.offset<=0.f || guard.offset>=1.f) guard.outbound=guard.offset<=0.f;
        } else guard.offset=fmaxf(0.f,guard.offset-dt*.5f);
        return;
    }
    if(selected!=guard.target) guard.state=GuardState::Idle;
    guard.target=selected;
    const float homeDistance=hypotf(targetX-home[0],targetY-home[1]);
    const float dx=targetX-pos[0],dy=targetY-pos[1];
    guard.timer=fmaxf(0.f,guard.timer-dt);
    if(guard.state==GuardState::Idle) {
        guard.state=GuardState::Warning;
        guard.timer=kGuardWarningSeconds;
        if(selected==PlayerTarget) SetDialogue("[경비 로봇] 감지등이 켜지고 경고음이 울립니다.");
        return;
    }
    if(guard.timer>0.f) return;
    const float reach=.85f;
    const float distance=hypotf(dx,dy);
    if(guard.state==GuardState::Windup) {
        if(distance<=reach) {
            if(selected==PlayerTarget) {
                m_InjurySite=1+int((unsigned(guard.district)+unsigned(m_WorldSeconds))%3u);
                m_Wrapped=false;
                m_WoundRestRemaining=kWoundRestSeconds;
                m_Bleeding=true;
                m_Sleeping=false;m_WakeAt=0.f;
                ApplyPlayerDamage(8.f);
                if(!IsIncapacitated())
                    SetDialogue("[부상] 출혈이 시작됐습니다. 안전한 곳에서 의료 소모품으로 지혈하세요.");
            } else {
                ApplyResidentHit(selected);
            }
        }
        guard.state=GuardState::Recovering;
        guard.timer=2.f;
        return;
    }
    if(!guard.patrol && homeDistance>kGuardPursuitLimit) {
        guard.state=GuardState::Warning;
        guard.offset=fmaxf(0.f,guard.offset-dt*.5f);
        return;
    }
    if(distance<=reach) {
        guard.state=GuardState::Windup;
        guard.timer=1.2f;
        if(selected==PlayerTarget) SetDialogue("[경비 로봇] 작동음이 높아지고 타격 암을 듭니다. 왼쪽 Ctrl로 막거나 Shift와 이동 키로 달려서 거리를 벌리세요.");
        return;
    }
    guard.state=GuardState::Pursuit;
    const auto& approach=guard.approach;
    const float along=(targetX-home[0])*(approach[0]-home[0])+(targetY-home[1])*(approach[1]-home[1]);
    const float length2=float((approach[0]-home[0])*(approach[0]-home[0])+(approach[1]-home[1])*(approach[1]-home[1]));
    const float target=fmaxf(0.f,fminf(1.f,along/(std::max)(1.f,length2)));
    const float step=dt*.6f/std::sqrt((std::max)(1.f,length2));
    guard.offset+=fmaxf(-step,fminf(step,target-guard.offset));
}

void PrototypeWorld::SelectResidentThreat(size_t guardIndex)
{
    const auto& guard=m_Guards[guardIndex];
    if(guard.disabled || guard.target<0 || guard.state==GuardState::Idle || guard.state==GuardState::Recovering) return;
    const auto& npc=m_Residents[guard.target];
    if(guard.state!=GuardState::Windup) {
        const auto position=guard.Position();
        const float centreX=guard.patrol?position[0]:float(guard.home[0]);
        const float centreY=guard.patrol?position[1]:float(guard.home[1]);
        // Distant detection can keep a narrow passage blocked even as the patrol moves away.
        // The first actionable warning is enough to reroute. React again if the guard can strike.
        if(npc.threatWait<=0.f && npc.retreatGuard==int(guardIndex)) return;
        if(std::hypot(npc.worldX-centreX,npc.worldY-centreY)>kGuardPursuitLimit) return;
    }

    const auto distance=[&](const DistrictGuard& enemy) {
        const auto position=enemy.Position();
        return std::hypot(npc.worldX-position[0],npc.worldY-position[1]);
    };
    int& closest=m_ResidentThreats[guard.target];
    if(closest<0 || distance(guard)<distance(m_Guards[closest])) closest=int(guardIndex);
}

void PrototypeWorld::ChooseResidentRetreat(ResidentNpc& npc,const DistrictGuard& guard)
{
    const auto position=guard.Position();
    const float ox=guard.patrol?position[0]:float(guard.home[0]);
    const float oy=guard.patrol?position[1]:float(guard.home[1]);
    const auto clearance=[&](float x,float y) {return std::hypot(x-ox,y-oy);};
    const float fromGuard=std::hypot(npc.worldX-position[0],npc.worldY-position[1]);
    float best=clearance(npc.worldX,npc.worldY);
    npc.goalX=npc.worldX;
    npc.goalY=npc.worldY;
    constexpr float d=.70710678f;
    const float directions[][2]={{1,0},{0,1},{-1,0},{0,-1},{d,d},{-d,d},{-d,-d},{d,-d}};
    for(const auto& dir:directions) {
        const float x=npc.worldX+dir[0],y=npc.worldY+dir[1];
        const float distance=clearance(x,y);
        if(distance<=best || std::hypot(x-position[0],y-position[1])<fromGuard) continue;
        bool clear=true;
        for(int step=1;step<=25 && clear;++step) {
            const float t=step*.04f;
            const float nextX=npc.worldX+dir[0]*t,nextY=npc.worldY+dir[1]*t;
            clear=CanWalk(nextX,nextY-dir[1]*.04f) && CanWalk(nextX,nextY);
        }
        if(clear) {
            npc.goalX=x;
            npc.goalY=y;
            best=distance;
        }
    }
    npc.rethinkAt=m_WorldSeconds+kGuardWarningSeconds;
}

bool PrototypeWorld::UpdateResidentThreat(ResidentNpc& npc,int guardIndex,float dt)
{
    if(guardIndex>=0 || npc.machineRecovery>0.f) {
        if(npc.threatWait<=0.f) {
            // Keep the work order and inventory. Rebuild the route and validate the source on return.
            npc.workRoute.clear();
            npc.workDestination=-1;
            npc.supplyItem=-1;
            npc.supplySite=-1;
            npc.waterToCarry=0;
            npc.rethinkAt=m_WorldSeconds;
        }
        npc.threatWait=kGuardWarningSeconds;
        if(npc.machineRecovery>0.f) {
            npc.goalX=npc.worldX;
            npc.goalY=npc.worldY;
            return true;
        }
        npc.rest=ResidentRest::Awake;
        const bool reached=npc.walking && std::hypot(npc.goalX-npc.worldX,npc.goalY-npc.worldY)<.003f;
        if(npc.retreatGuard!=guardIndex || reached || m_WorldSeconds>=npc.rethinkAt) {
            ChooseResidentRetreat(npc,m_Guards[guardIndex]);
            npc.retreatGuard=guardIndex;
        }
        return true;
    }
    if(npc.threatWait<=0.f) return false;
    npc.threatWait=fmaxf(0.f,npc.threatWait-dt);
    if(npc.threatWait>0.f) return true;

    npc.goalX=npc.worldX;
    npc.goalY=npc.worldY;
    npc.rethinkAt=m_WorldSeconds;
    return false;
}

void PrototypeWorld::BlockSupplyGuard()
{
    for(auto& guard:m_Guards) {
        if(guard.target!=PlayerTarget || guard.state!=GuardState::Windup) continue;
        guard.state=GuardState::Recovering;
        Gesture(7);
        guard.timer=5.f;
        SetDialogue("[방어] 공격을 막았습니다. 로봇이 멈춘 동안 물자를 챙기거나 물러나세요.");
    }
}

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
    text+="\n부품 탐색 · 고철은 자원재생공장, 기계부품은 금속제련·합금공장, 전자부품은 통신교환·관제국, 에너지 셀은 통합전력시설 등에서 회수합니다.";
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
    const float door=DoorProgress(m_Interior.facility,m_Interior.index);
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
    m_Sounds.emit(GameSound::Cue::Drink);
    return true;
}

const PrototypeWorld::HomeRoutes& PrototypeWorld::RoutesForHome(int address)
{
    auto result=m_HomeRoutes.try_emplace(address);
    auto& paths=result.first->second;
    if(!result.second) return paths;
    const auto home=HomeEntrance(address);
    const auto* layout=BuildingInterior::Get(home.model);
    if(!layout) return paths;
    std::vector<RoomDecor> decor;
    std::vector<RoomSupply> supplies;
    std::vector<int> fixtures;
    int desk;
    BuildRoom(home,0,address*17,true,false,decor,supplies,fixtures,desk);
    bool bed=false,sofa=false;
    for(const auto& d:decor) if(SupplyMesh::isRest(d.asset)) {
        if(SupplyMesh::kind(d.asset)==SupplyMesh::Sofa) sofa=true;
        else bed=true;
    }
    // One flood from the front landing. The same path is walked in reverse
    // before handing control back to the outdoor route planner.
    constexpr int side=161, origin=side*(side/2)+side/2;
    constexpr float step=.25f;
    const auto entry=layout->entry;
    auto local=[&](int cell) {
        return CameraProjection::Point{entry.x+step*(cell%side-side/2),
            entry.y+1.60f+step*(cell/side-side/2),entry.z};
    };
    auto world=[&](CameraProjection::Point p) {
        const auto q=ModularBuildings::Rotate(p,home.facingX,home.facingY);
        return CameraProjection::Point{home.x+WorldContent::MetresToTiles(q.x),
            home.y+WorldContent::MetresToTiles(q.y),p.z};
    };
    std::vector<int> parent(side*side,-1),queue{origin};
    parent[origin]=origin;
    for(size_t head=0;head<queue.size() && (bed || sofa);++head) {
        const int cell=queue[head];
        const auto p=local(cell),at=world(p);
        for(const auto& d:decor) {
            if(!SupplyMesh::isRest(d.asset)) continue;
            const bool seat=SupplyMesh::kind(d.asset)==SupplyMesh::Sofa;
            if(!(seat?sofa:bed)) continue;
            const float x=std::abs(WorldContent::TilesToMetres(at.x-d.x))-d.w;
            const float y=std::abs(WorldContent::TilesToMetres(at.y-d.y))-d.d;
            if((std::max)(x,y)>.52f || (std::min)(x,y)>0.f || std::abs(at.z-d.z)>.3f) continue;
            auto& path=seat?paths.sofa:paths.bed;
            path.furniture=d;
            for(int k=cell;;k=parent[k]) {
                path.steps.push_back(world(local(k)));
                if(k==origin) break;
            }
            std::reverse(path.steps.begin(),path.steps.end());
            (seat?sofa:bed)=false;
        }
        if(cell%side==0 || cell%side==side-1 || cell/side==0 || cell/side==side-1) continue;
        for(int delta:{1,-1,side,-side}) {
            const int next=cell+delta;
            if(parent[next]>=0) continue;
            parent[next]=cell;
            const auto feet=local(next);
            if(feet.y<entry.y+1.55f || !layout->IsFlatInteriorSpot(feet,0)) continue;
            const auto q=world(feet);
            const bool blocked=std::any_of(decor.begin(),decor.end(),[&](const auto& d){
                return std::abs(WorldContent::TilesToMetres(q.x-d.x))<d.w+.21f &&
                       std::abs(WorldContent::TilesToMetres(q.y-d.y))<d.d+.21f;
            });
            if(!blocked) queue.push_back(next);
        }
    }
    return paths;
}

bool PrototypeWorld::FollowRestRoute(ResidentNpc& npc,const RestRoute& route,bool leaving)
{
    const auto& path=route.steps;
    if(path.empty()) return false;
    // Derive progress from the saved feet rather than persisting a grid cursor.
    int k=0;
    float best=1.e9f;
    for(int i=0;i<int(path.size());++i) {
        const float x=path[i].x-npc.worldX,y=path[i].y-npc.worldY;
        if(x*x+y*y<best) {best=x*x+y*y;k=i;}
    }
    const int last=leaving?0:int(path.size())-1;
    const int dir=leaving?-1:1;
    const float tolerance=WorldContent::MetresToTiles(.055f);
    if(k==last && best<=tolerance*tolerance) {
        npc.goalX=npc.worldX;npc.goalY=npc.worldY;
        return true;
    }
    if(k!=last && (best<=tolerance*tolerance ||
        (npc.worldX-path[k].x)*(path[k+dir].x-path[k].x)+(npc.worldY-path[k].y)*(path[k+dir].y-path[k].y)>0.f)) {
        const auto start=path[k];
        k+=dir;
        while(k!=last && (path[k+dir].x==start.x || path[k+dir].y==start.y)) k+=dir;
    }
    npc.goalX=path[k].x;npc.goalY=path[k].y;
    return false;
}

bool PrototypeWorld::UpdateResidentRest(ResidentNpc& npc)
{
    using R=ResidentRest;
    if(npc.home<0) return false;
    const auto home=ResidentHomeEntrance(npc);
    if(home.model<0) return false;
    const bool inside=HomeAddress(npc.interior)==npc.home && npc.floor==0;
    // A daytime break should not eliminate nightly sleep. Stagger bedtimes
    // using the resident's existing fatigue preference, without new RNG.
    const float hour=DayLighting::WorldHour(m_WorldSeconds);
    const float offset=(npc.restThreshold-55.f)/20.f;
    const bool night=hour>=21.5f+offset || hour<5.f+offset;
    const bool hungry=npc.hunger>=ResidentNpc::MealHunger && npc.mealsToday<2;
    const bool urgent=hungry || npc.hydration<35.f;
    const bool bedtime=night && !urgent && npc.jobSite<0 && !npc.waterToCarry;
    // A pending nighttime entry may have been interrupted before the doorstep.
    // Re-evaluate it on waking hours before moving directly toward a distant door.
    if(npc.rest==R::Entering && npc.interior.model<0 && !npc.usesBuildingSurface &&
       (urgent || (!night && npc.fatigue<npc.restThreshold))) {
        npc.rest=R::Awake;
        npc.rethinkAt=0.f;
        npc.workRoute.clear();
    }
    if(npc.rest==R::Awake) {
        if((npc.fatigue<npc.restThreshold && !bedtime) || urgent) return false;
        npc.rest=inside?R::Entering:R::Returning;
    }
    if(npc.rest==R::Returning) {
        if(urgent) {npc.rest=R::Awake;npc.rethinkAt=0.f;return false;}
        if(inside || AtWorkStation(npc,npc.home)) npc.rest=R::Entering;
        else return true;
    }
    const bool lounge=npc.rest==R::ToSofa || npc.rest==R::Sitting || npc.rest==R::LeavingSofa;
    if(npc.rest==R::Sleeping && (urgent || (!night && npc.fatigue<=0.f))) npc.rest=R::LeavingBed;
    if(lounge && npc.rest!=R::LeavingSofa) {
        const auto& shop=m_CityWorkshops[npc.village];
        const bool work=npc.crateOrderPending || (shop.worker>=0 && shop.worker<int(m_Residents.size()) && &npc==&m_Residents[shop.worker] &&
            (shop.oreOrder==OreOrder::Pending || HasResidentPowerOrder(shop.worker)));
        if(urgent || bedtime || work ||
           npc.woundAge>0.f || npc.fatigue>=npc.restThreshold ||
           (npc.rest==R::Sitting && m_WorldSeconds>=npc.rethinkAt)) npc.rest=R::LeavingSofa;
    }
    if(npc.rest==R::LeavingBed || npc.rest==R::LeavingSofa) {
        if(!inside && !npc.usesBuildingSurface) {
            npc.rest=R::Awake;npc.rethinkAt=0.f;npc.workRoute.clear();
            return false;
        }
        if(inside) {
            const auto& routes=RoutesForHome(npc.home);
            const auto& route=lounge?routes.sofa:routes.bed;
            const auto feet=InteriorLocalPosition(home,npc.worldX,npc.worldY,npc.elevation);
            const auto entry=ModularBuildings::MainEntry(home.model).position;
            if(!route.steps.empty() && (feet.y>entry.y+1.66f || std::abs(feet.x-entry.x)>.10f) &&
               !FollowRestRoute(npc,route,true)) return true;
            if(lounge && bedtime && !routes.bed.steps.empty()) {
                npc.rest=R::Entering;
                npc.goalX=npc.worldX;npc.goalY=npc.worldY;
                return true;
            }
        }
        WalkResidentThroughDoor(npc,home,false);
        return true;
    }
    if(!inside) {
        WalkResidentThroughDoor(npc,home,true);
        return true;
    }
    const auto& routes=RoutesForHome(npc.home);
    const auto& route=lounge?routes.sofa:routes.bed;
    if(route.steps.empty()) {
        npc.rest=lounge?R::LeavingSofa:R::LeavingBed;
        return true;
    }
    if(!FollowRestRoute(npc,route,false)) return true;
    if(npc.rest==R::Entering || npc.rest==R::ToSofa) {
        npc.rest=lounge?R::Sitting:R::Sleeping;
        if(lounge) npc.rethinkAt=m_WorldSeconds+45.f;
        else RecordMonitorEvent(npc.village,"resident_rest","주민이 자기 집 침대에서 잠들었습니다.",
            GetWorkSite(npc.home).district);
    }
    return true;
}

int PrototypeWorld::ResidentAffinity(int first,int second) const
{
    const auto known=m_PeerMemories.find({first,second});
    return known==m_PeerMemories.end()?0:known->second.liking;
}

bool PrototypeWorld::HasPersonalBond(const PeerMemory& memory)
{
    // Greetings build familiarity. Trust requires actual exchanges or help.
    const auto& s=memory.social;
    return memory.liking>0 && s.trust>=3 && s.trust>s.grievance &&
        (s.lastTrade>=0.f || s.lastReward>=0.f);
}

bool PrototypeWorld::CanBuyMeal(int requester,int donor) const
{
    const auto& buyer=m_Residents[requester];
    const auto& seller=m_Residents[donor];
    // Water in a distant pantry cannot pay for a meal in the street.
    return buyer.drinkingWater>=2 && buyer.hydration>=35.f &&
           seller.drinkingWater==0 && (seller.homeWater==0 || seller.hydration<35.f) && seller.waterToCarry==0 &&
           seller.hunger<ResidentNpc::MealHunger && ResidentAffinity(donor,requester)>=0 &&
           ResidentAffinity(requester,donor)>=0;
}

// Only surplus carried by two awake residents can change hands in the street.
bool PrototypeWorld::TryClaimDrop(int index)
{
    auto& npc=m_Residents[index];
    if(!CanHost(npc)) return false;
    for(auto it=m_Dropped.begin();it!=m_Dropped.end();++it) {
        const int item=it->item;
        const auto& loc=it->location;
        if(item!=ItemArt::Crop && item!=ItemArt::Ration && item!=ItemArt::Water && item!=ItemArt::Wood &&
           item!=ItemArt::MachinePart && item!=ItemArt::Scrap) continue;
        const float reach=WorldContent::MetresToTiles(1.5f);
        if(std::abs(loc.x-npc.worldX)>reach || std::abs(loc.y-npc.worldY)>reach ||
           std::hypot(loc.x-m_PlayerX,loc.y-m_PlayerY)<WorldContent::MetresToTiles(5.f) ||
           IsPlayersHome(HomeAddress(loc.interior))) continue;
        const int owner=HomeResident(HomeAddress(loc.interior));
        if(owner>=0 && owner!=index) continue;
        const float gap=std::hypot(loc.x-npc.worldX,loc.y-npc.worldY);
        if(gap>reach || !CanReachResident(loc,npc,gap) ||
           ResidentNeed(index,item==ItemArt::Ration?ItemArt::Crop:item)<3) continue;
        int& stock=item==ItemArt::Water?npc.drinkingWater:item==ItemArt::Ration?npc.meals:npc.belongings[item];
        if(stock>=kResidentStorageLimit) continue;
        ++stock;
        m_Dropped.erase(it);
        RecordMonitorEvent(npc.village,"found_supplies",std::string(ResidentGivenName(index))+"이 남겨진 "+SocialItemName(item)+"을 주웠습니다.");
        return true;
    }
    return false;
}

void PrototypeWorld::MeetNeighbor(int first,int second)
{
    for(int actor:{first,second}) {
        const int other=actor==first?second:first;
        const int old=ResidentAffinity(actor,other);
        auto& record=m_PeerMemories[{actor,other}];
        auto& s=record.social;
        if(s.lastTalk>=0.f && m_WorldSeconds-s.lastTalk<DayLighting::SecondsPerDay) continue;
        const bool firstTalk=s.lastTalk<0.f;
        s.lastTalk=m_WorldSeconds;
        // Only the original witness can pass on news during an actual meeting.
        if(HasPersonalBond(record)) {
            auto& listener=m_Residents[actor].social;
            for(const auto& e:m_Residents[other].social.history) {
                if(e.event!=SocialEvent::Witness || !e.change || m_WorldSeconds-e.at>=DayLighting::SecondsPerDay) continue;
                const bool known=std::any_of(listener.history.begin(),listener.history.end(),[&](const Encounter& h){
                    return h.at>=e.at && (h.event==SocialEvent::Witness || h.event==SocialEvent::Rumor);
                });
                if(!known) {
                    const int delta=e.change>0?1:-1;
                    listener.reputation=SocialBound(listener.reputation+delta);
                    Remember(listener,SocialEvent::Rumor,e.item,m_WorldSeconds,delta);
                }
                break;
            }
        }
        const bool overdue=s.cropDebt && s.lastGift>=0.f &&
            m_WorldSeconds-s.lastGift>=2.f*DayLighting::SecondsPerDay &&
            m_Residents[other].belongings[ItemArt::Crop]>1;
        const bool dispute=overdue || (old< -30 && m_Residents[actor].generosity<40);
        if(overdue && !s.grievance)
            RecordMonitorEvent(m_Residents[actor].village,"unpaid_crop",
                std::string(ResidentGivenName(actor))+" · "+ResidentGivenName(other)+" 사이에 빌린 작물로 다툼이 생겼습니다.");
        const bool mediate=!overdue && !firstTalk && old<0 && m_Residents[other].generosity>=70;
        const int delta=mediate?2:dispute?-1:0;
        record.liking=SocialBound(old+delta);
        if(dispute && !mediate) s.grievance=SocialBound(s.grievance+1,0);
        else if(mediate) s.grievance=SocialBound(s.grievance-2,0);
        else s.closeness=(std::max)(s.closeness,(std::min)(6,s.closeness+1));
        Remember(s,mediate?SocialEvent::Apology:dispute?SocialEvent::Interrupted:
            firstTalk?SocialEvent::Greeting:SocialEvent::Reunion,-1,m_WorldSeconds,record.liking-old);
        if(mediate && old<0 && record.liking>=0)
            RecordMonitorEvent(m_Residents[actor].village,"neighbor_reunion",
                std::string(ResidentGivenName(actor))+" · "+ResidentGivenName(other)+" 사이의 갈등이 풀렸습니다.");
    }
}

bool PrototypeWorld::TryLocalExchange(int index)
{
    auto& a=m_Residents[index];
    a.nextEncounter=m_WorldSeconds+6.f+float(index%7);
    const auto available=[&](int i) {
        const auto& p=m_Residents[i];
        return CanHost(p) && p.jobSite<0 && p.woundAge<=0.f && i!=m_ConversingResident &&
            i!=m_HomeVisitor.resident && (size_t(i)>=m_ResidentThreats.size() || m_ResidentThreats[i]<0);
    };
    if(!available(index)) return false;
    if(!m_Dropped.empty() && TryClaimDrop(index)) return true;
    const auto offered=[&](const ResidentNpc& giver,const ResidentNpc& receiver,int giverIndex) {
        using namespace ItemArt;
        if(!receiver.drinkingWater && !receiver.waterToCarry && receiver.hydration<75.f &&
           giver.drinkingWater>1 && giver.hydration>=35.f && !giver.waterToCarry) return int(Water);
        if(!receiver.meals && !receiver.belongings[Crop] && giver.hunger<ResidentNpc::MealHunger) {
            if(giver.belongings[Crop]>1) return int(Crop);
            if(giver.meals>1) return int(Ration);
        }
        for(int item:{MedicalSupplies,Wood,ItemArt::Scrap,MachinePart}) {
            if(receiver.belongings[item] || receiver.homeSupplies[item] || giver.belongings[item]<2) continue;
            if(item==Wood && (receiver.personalCrates || (giver.crateOrderPending && giver.belongings[item]<=kCrateWood))) continue;
            if((item==ItemArt::Scrap || item==MachinePart) && (receiver.personalKnowledge<=0 || HasResidentPowerOrder(giverIndex))) continue;
            return item;
        }
        return -1;
    };
    const auto stock=[](ResidentNpc& p,int item)->int& {
        return item==ItemArt::Water?p.drinkingWater:item==ItemArt::Ration?p.meals:p.belongings[item];
    };
    const float reach=WorldContent::MetresToTiles(3.f);
    for(int j=0;j<int(m_Residents.size());++j) {
        auto& b=m_Residents[j];
        if(index==j || b.village!=a.village || std::abs(a.worldX-b.worldX)>reach ||
           std::abs(a.worldY-b.worldY)>reach || !available(j)) continue;
        auto prior=m_PeerMemories.find({index,j});
        const float distance=std::hypot(a.worldX-b.worldX,a.worldY-b.worldY);
        if(distance>reach) continue;
        const bool talk=index<j && !a.running && !b.running &&
            (prior==m_PeerMemories.end() || prior->second.social.lastTalk<0.f ||
            m_WorldSeconds-prior->second.social.lastTalk>=DayLighting::SecondsPerDay);
        if(talk && CanReachResident({a.worldX,a.worldY,a.elevation,a.floor,
                a.usesBuildingSurface,a.interior},b,distance)) {
            MeetNeighbor(index,j);
            prior=m_PeerMemories.find({index,j});
        }
        const auto reverse=m_PeerMemories.find({j,index});
        // Offer only a spare that is being carried, and only within reach.
        if(m_WorldSeconds>=DayLighting::SecondsPerDay && a.generosity+ResidentAffinity(index,j)>=45 &&
           a.hydration>=50.f && a.drinkingWater>=2 && !a.waterToCarry && b.hydration<35.f &&
           !b.drinkingWater && !b.waterToCarry && !b.homeWater &&
           CanReachResident({a.worldX,a.worldY,a.elevation,a.floor,a.usesBuildingSurface,a.interior},b,distance)) {
            --a.drinkingWater;++b.drinkingWater;
            ShareAidMemory(j,index,ItemArt::Water);
            a.activity=b.activity=15;a.activityStart=b.activityStart=m_WorldSeconds;
            RecordMonitorEvent(a.village,"neighbor_aid",std::string(ResidentGivenName(index))+
                " → "+ResidentGivenName(j)+" · 비상 식수 전달");
            return true;
        }
        if((prior!=m_PeerMemories.end() && prior->second.social.cropDebt) ||
            (reverse!=m_PeerMemories.end() && reverse->second.social.cropDebt)) continue;
        int give=offered(a,b,index),receive=offered(b,a,j);
        if(m_WorldSeconds>=DayLighting::SecondsPerDay*2.f && give!=receive) {
            const auto payment=[&](const ResidentNpc& p,const ResidentNpc& to,int item) {
                if(item!=ItemArt::Water && p.drinkingWater>2 && !p.waterToCarry &&
                   p.hydration>=50.f && to.drinkingWater<2) return int(ItemArt::Water);
                if(item!=ItemArt::Crop && item!=ItemArt::Ration && p.belongings[ItemArt::Crop]>2 &&
                   to.belongings[ItemArt::Crop]+to.meals<2) return int(ItemArt::Crop);
                return -1;
            };
            if(give<0) give=payment(a,b,receive);
            else if(receive<0) receive=payment(b,a,give);
        }
        if(give<0 || receive<0 || give==receive || ResidentAffinity(index,j)<-20 || ResidentAffinity(j,index)<-20) continue;
        if(!CanReachResident({a.worldX,a.worldY,a.elevation,a.floor,
            a.usesBuildingSurface,a.interior},b,distance)) continue;
        --stock(a,give);++stock(b,give);
        --stock(b,receive);++stock(a,receive);
        RememberExchange(index,j,receive,give);
        RecordMonitorEvent(a.village,"resident_exchange",std::string(ResidentGivenName(index))+" · "+
            ResidentGivenName(j)+"  "+SocialItemName(give)+" ↔ "+SocialItemName(receive));
        return true;
    }
    return false;
}

bool PrototypeWorld::TryBarterReserve(int buyer)
{
    auto& b=m_Residents[buyer];
    // A resident returning with spare water can buy tomorrow's food before
    // becoming hungry. Keep the trip reserve and leave loan repayment first.
    if(b.drinkingWater<2 || b.waterToCarry || b.hydration<35.f || b.meals ||
       b.belongings[ItemArt::Crop] || b.pantry || b.jobSite>=0 ||
       b.machineRecovery>0.f || b.threatWait>0.f || !b.IsAutonomous() ||
       b.rest!=ResidentRest::Awake || b.nextBarterCheck>m_WorldSeconds ||
       (size_t(buyer)<m_ResidentThreats.size() && m_ResidentThreats[buyer]>=0)) return false;
    b.nextBarterCheck=m_WorldSeconds+1.f;
    for(int i=0;i<int(m_Residents.size());++i) {
        auto& s=m_Residents[i];
        if(i==buyer || s.village!=b.village || s.jobSite>=0 || s.rest!=ResidentRest::Awake ||
           s.belongings[ItemArt::Crop]<2 || !CanBuyMeal(buyer,i) || !CanShareResidentMeal(buyer,i)) continue;
        const auto past=m_PeerMemories.find({buyer,i});
        if(past!=m_PeerMemories.end() && past->second.social.cropDebt>0) continue;
        --b.drinkingWater; ++s.drinkingWater;
        --s.belongings[ItemArt::Crop]; ++b.belongings[ItemArt::Crop];
        RememberExchange(buyer,i,ItemArt::Crop,ItemArt::Water);
        RecordMonitorEvent(b.village,"resident_reserve_trade","이웃과 여분의 식수와 다음 끼니에 쓸 작물을 교환했습니다.");
        return true;
    }
    return false;
}

bool PrototypeWorld::CanShareResidentMeal(int requester,int donor) const
{
    if(requester==donor) return false;
    const auto& hungry=m_Residents[requester];
    const auto& neighbor=m_Residents[donor];
    if(!neighbor.IsAutonomous() || hungry.village!=neighbor.village || neighbor.rest==ResidentRest::Sleeping ||
       neighbor.machineRecovery>0.f || neighbor.threatWait>0.f ||
       (size_t(donor)<m_ResidentThreats.size() && m_ResidentThreats[donor]>=0) || neighbor.belongings[5]<2) return false;
    const auto lender=m_PeerMemories.find({requester,donor});
    const bool returning=lender!=m_PeerMemories.end() && lender->second.social.cropDebt>0;
    const auto limit=m_PeerMemories.find({donor,requester});
    const bool barter=!returning && CanBuyMeal(requester,donor);
    if(!barter && !returning && limit!=m_PeerMemories.end() && limit->second.social.cropDebt>=3 &&
       hungry.hungryTime<.5f*ResidentNpc::MealHunger) return false;
    const int affinity=ResidentAffinity(donor,requester)+(returning?25:0);
    if(!barter && (affinity<=-25 || affinity+neighbor.generosity<50)) return false;

    const float distance=std::hypot(neighbor.worldX-hungry.worldX,neighbor.worldY-hungry.worldY);
    return distance<=WorldContent::MetresToTiles(3.f) &&
        CanReachResident({hungry.worldX,hungry.worldY,hungry.elevation,hungry.floor,
                          hungry.usesBuildingSurface,hungry.interior},neighbor,distance);
}

bool PrototypeWorld::TryShareResidentMeal(int requester)
{
    auto& hungry=m_Residents[requester];
    if(m_WorldSeconds<hungry.nextFoodRequestAt) return false;
    hungry.nextFoodRequestAt=m_WorldSeconds+5.f;
    int donor=-1, best=-101;
    for(int i=0;i<int(m_Residents.size());++i) {
        if(!CanShareResidentMeal(requester,i)) continue;
        const auto memory=m_PeerMemories.find({requester,i});
        const bool owed=memory!=m_PeerMemories.end() && memory->second.social.cropDebt>0;
        const int affinity=ResidentAffinity(requester,i)+(owed?205:0);
        if(affinity>best) {donor=i;best=affinity;}
    }
    if(donor<0) return false;
    --m_Residents[donor].belongings[5];
    ++hungry.belongings[5];
    const auto owed=m_PeerMemories.find({requester,donor});
    if((owed==m_PeerMemories.end() || !owed->second.social.cropDebt) && CanBuyMeal(requester,donor)) {
        --hungry.drinkingWater;
        ++m_Residents[donor].drinkingWater;
        RememberExchange(requester,donor,ItemArt::Crop,ItemArt::Water);
        RecordMonitorEvent(hungry.village,"resident_meal_trade","주민끼리 식수와 작물을 하나씩 교환했습니다.");
        return true;
    }
    ShareAidMemory(requester,donor,ItemArt::Crop);
    RecordMonitorEvent(hungry.village,"resident_food_shared","주민이 여분 작물을 이웃에게 직접 건넸습니다.",
        MonitoringDistrictAt(hungry.worldX,hungry.worldY,hungry.village));
    return true;
}

void PrototypeWorld::EatResidentMeal(ResidentNpc& npc)
{
    if(npc.mealsToday>=2 || npc.hunger<ResidentNpc::MealHunger) return;
    // Carried rations and edible crops can be eaten wherever the resident is.
    const bool packaged=npc.meals>0;
    if(packaged) --npc.meals;
    else if(npc.belongings[5]>0) --npc.belongings[5];
    else return;
    npc.hunger=npc.hungryTime=0.f;
    npc.activity=14;npc.activityStart=m_WorldSeconds;
    ++npc.mealsToday;
    RecordMonitorEvent(npc.village,"meal_eaten",packaged?"주민이 휴대 간편식(통조림·빵)으로 한 끼를 먹었습니다.":
        "주민이 소지한 작물로 한 끼를 먹었습니다.",
        MonitoringDistrictAt(npc.worldX,npc.worldY,npc.village));
}

bool PrototypeWorld::UpdateFoodWork(ResidentNpc& npc)
{
    const int carried=npc.meals+npc.belongings[5];
    constexpr int reserve=2;
    // A positive transfer stores surplus crops at home; a negative one refills the bag.
    const int transfer=carried<reserve ? -(std::min)(reserve-carried,npc.pantry) :
        (std::min)({carried-reserve,npc.belongings[5],npc.personalCrates*12-npc.pantry});
    if(transfer!=0) {
        if(AtWorkStation(npc,npc.home)) {
            npc.pantry+=transfer;
            npc.belongings[5]-=transfer;
        }
        return true;
    }
    if(carried>=reserve) return false;
    if(NextCropAction(npc.cropPlot)==CropAction::Harvest && UpdateResidentFarm(npc)) return true;
    int source=npc.field;
    if(npc.foodSupply>=0) {
        auto& supply=m_Facilities[npc.foodSupply];
        if(AvailableHarvest(supply.stock,ResourceFor(supply.type))>0) source=npc.foodSupply;
    }
    if(source<0 || source>=int(m_Facilities.size())) return false;
    auto& site=m_Facilities[source];
    const auto rule=ResourceFor(site.type);
    // A depleted field must not monopolize the resident's itinerary while a
    // personal plot needs watering. Re-evaluate the stock on every arrival.
    if(rule.item!=ItemArt::Crop || AvailableHarvest(site.stock,rule)<=0) return false;
    if(!AtWorkStation(npc,source)) return true;
    const int amount=AvailableHarvest(site.stock,rule);
    if(amount>0) {
        TakeHarvest(site.stock,rule,amount);
        if(source==npc.foodSupply) npc.meals+=amount; // Packaged bread and tins from the local supply shop.
        else {
            npc.belongings[ItemArt::Crop]+=amount;
            if(npc.role==0 && npc.cropPlot.stage==CropStage::Empty) npc.hasCropSeed=true;
        }
        FinishResidentWork(npc);
        npc.rethinkAt=m_WorldSeconds;
    }
    return true;
}

bool PrototypeWorld::UpdateResidentFarm(ResidentNpc& npc)
{
    if(npc.role!=0 || npc.field<0) return false;
    const auto action=NextCropAction(npc.cropPlot);
    if(action==CropAction::Wait || (action==CropAction::Plant && !npc.hasCropSeed)) return false;
    const auto& site=m_Facilities[npc.field];
    const auto rule=ResourceFor(site.type);
    const bool rainWater=action==CropAction::Water && DayLighting::WeatherAt(m_WorldSeed,m_WorldSeconds).rain>=.5f;
    // Keep a serving for the resident and leave any unavailable farm task pending.
    if(action==CropAction::Harvest) {
        if(npc.belongings[ItemArt::Crop]>kResidentStorageLimit-rule.amount) return false;
    } else if(!rainWater && npc.drinkingWater<2) {
        const int refill=(std::min)(2-npc.drinkingWater,npc.homeWater-1);
        if(refill<=0) return false;
        if(AtWorkStation(npc,npc.home)) {
            npc.homeWater-=refill;
            npc.drinkingWater+=refill;
            FinishResidentWork(npc);
        }
        return true;
    }
    if(!AtWorkStation(npc,npc.field)) return true;

    if(action==CropAction::Harvest) {
        npc.belongings[ItemArt::Crop]+=rule.amount;
        npc.hasCropSeed=true;
        npc.cropPlot={};
        RecordMonitorEvent(npc.village,"resident_harvest","주민이 직접 재배한 작물을 수확했습니다.",site.district);
    } else {
        if(action==CropAction::Plant) npc.hasCropSeed=false;
        if(!rainWater) --npc.drinkingWater;
        WaterCropPlot(npc.cropPlot,rule);
        RecordMonitorEvent(npc.village,action==CropAction::Plant?"resident_planted":"resident_watered",
            action==CropAction::Plant?"주민이 개인 종자와 물을 써서 작물을 심었습니다.":rainWater?"주민이 빗물로 밭에 물을 주었습니다.":"주민이 자기 물로 재배지에 물을 주었습니다.",site.district);
    }
    FinishResidentWork(npc);
    return true;
}

int PrototypeWorld::ResidentSupplyAvailable(int address,int item)
{
    if(auto* outlet=WaterOutletAt(address))
        return outlet->placed && item==ItemArt::RawWater?AvailableHarvest(outlet->stock,WaterOutletRule(*outlet)):0;
    if(address<0 || address>=int(m_Facilities.size()+m_Buildings.size())) return 0;
    const auto site=GetWorkSite(address);
    if(ResourceFor(site.type).item!=item) return 0;
    if(item==ItemArt::Wood && (IsPlayersHome(address) || HomeResident(address)>=0 || EstateAddress(address)))
        return 0;
    return AvailableHarvest(site.stock,ResourceFor(site.type));
}

bool PrototypeWorld::FindResidentSupplyRoute(ResidentNpc& npc,int item)
{
    const bool leavingHome=npc.interior.model>=0 || npc.usesBuildingSurface;
    const WalkTile from=leavingHome?GetWorkSite(npc.home).access:ResidentRouteStart(npc);
    std::vector<std::pair<int,int>> candidates;
    const auto consider=[&](int id) {
        if(ResidentSupplyAvailable(id,item)<=0) return;
        const auto access=WorkAccess(id);
        candidates.emplace_back(std::abs(from[0]-access[0])+std::abs(from[1]-access[1]),id);
    };
    if(item==ItemArt::RawWater && npc.waterOutlet>=0) {
        const int district=WaterOutletAt(npc.waterOutlet)->district;
        for(size_t i=0;i<m_NeighborhoodWater.size();++i) {
            if(m_NeighborhoodWater[i].district==district)
                consider(WaterOutletAddress(i));
        }
    } else {
        for(const int id:m_ResidentSupplySites[item]) consider(id);
    }
    std::sort(candidates.begin(),candidates.end());
    const auto* danger=npc.retreatGuard>=0 && !m_Guards[npc.retreatGuard].disabled?
        &m_Guards[npc.retreatGuard]:nullptr;
    std::vector<WalkTile> fallback;
    int fallbackSite=-1;
    const auto select=[&](int id,const std::vector<WalkTile>& route) {
        npc.supplyItem=item;
        npc.supplySite=id;
        if(!leavingHome) {
            npc.workDestination=id;
            npc.workRoute.assign(route.rbegin(),route.rend());
        }
    };
    for(const auto& candidate:candidates) {
        const int id=candidate.second;
        if(item==ItemArt::MedicalSupplies && (candidate.first>45 || !WorkshopSafe(id))) continue;
        const auto end=WorkAccess(id);
        auto route=ResidentWorkPath(npc,from,end);
        if(route.empty() || (item==ItemArt::MedicalSupplies && route.size()>55)) continue;
        if(danger && item==ItemArt::RawWater) {
            const auto p=danger->Position();
            // Compare reachable outlets before crossing a known hazard. Starting
            // inside the affected area should not rule out an escape route.
            const auto exposed=[&](const WalkTile& t){return std::hypot(t[0]-p[0],t[1]-p[1])<=kGuardPursuitLimit;};
            if(std::any_of(route.begin(),route.end(),exposed)) {
                if(fallbackSite<0) {fallbackSite=id;fallback=std::move(route);}
                continue;
            }
        }
        select(id,route);
        return true;
    }
    if(fallbackSite>=0) {
        select(fallbackSite,fallback);
        return true;
    }
    npc.supplyRetryAt[item]=m_WorldSeconds+30.f;
    return false;
}

bool PrototypeWorld::GatherResidentSupply(ResidentNpc& npc,int item)
{
    if(npc.supplyItem!=item || npc.supplySite<0 ||
       ResidentSupplyAvailable(npc.supplySite,item)<=0 ||
       (item==ItemArt::MedicalSupplies && !WorkshopSafe(npc.supplySite))) {
        npc.supplySite=-1;
        npc.supplyItem=-1;
        if(m_WorldSeconds<npc.supplyRetryAt[item] || !FindResidentSupplyRoute(npc,item)) return false;
    }
    const int source=npc.supplySite;
    if(!AtWorkStation(npc,source)) return true;

    int amount,district;
    if(auto* outlet=WaterOutletAt(source)) {
        amount=TakeNeighborhoodWater(*outlet,kResidentStorageLimit-npc.drinkingWater);
        if(amount<=0) return false;
        district=outlet->district;
    } else {
        const auto site=GetWorkSite(source);
        amount=ResidentSupplyAvailable(source,item);
        if(amount<=0) return false;
        TakeHarvest(site.stock,ResourceFor(site.type),amount);
        district=site.district;
    }
    if(item==ItemArt::RawWater) {
        // Both the neighborhood outlet and the treatment facility yield drinkable water.
        npc.drinkingWater+=amount;
        if(npc.hydration<35.f) {
            --npc.drinkingWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        if(npc.waterToCarry==0) {
            const auto home=GetWorkSite(npc.home).access;
            const auto access=WorkAccess(source);
            auto route=ResidentWorkPath(npc,access,home);
            const float use=float(route.size())*kHydrationLoss/kResidentWalkSpeed;
            const float travelWater=(std::max)(0.f,use-(std::max)(0.f,npc.hydration-35.f));
            // Budget water for the return trip and one serving for the home reserve.
            npc.waterToCarry=1+int(std::ceil(travelWater/kWaterRecovery));
        }
        if(npc.drinkingWater>=npc.waterToCarry || ResidentSupplyAvailable(source,item)<=0)
            npc.waterToCarry=0;
    } else {
        npc.belongings[item]+=amount;
        FinishResidentWork(npc);
    }
    RecordMonitorEvent(npc.village,"resident_supply",
        "주민이 "+std::string(item==ItemArt::RawWater?"식수":kResourceNames[item])+"를 확보했습니다.",district);
    return true;
}

// The starting tank is a finite shared source, not a new remote supply site.
bool PrototypeWorld::TryResidentPumpDrink(int index)
{
    if(m_PumpState!=PumpState::Operational || m_WaterServings<=0) return false;
    auto& npc=m_Residents[index];
    if(!npc.IsAutonomous() || npc.rest==ResidentRest::Sleeping || npc.interior.model>=0 || npc.usesBuildingSurface ||
       npc.hydration>=35.f || npc.drinkingWater>0 || npc.waterToCarry>0 ||
       std::hypot(npc.worldX-m_WaterPoint[0],npc.worldY-m_WaterPoint[1])>=1.35f) return false;
    for(int step=1;step<=12;++step) {
        const float t=step/12.f;
        if(!CanWalk(npc.worldX+(m_WaterPoint[0]-npc.worldX)*t,
                    npc.worldY+(m_WaterPoint[1]-npc.worldY)*t)) return false;
    }
    --m_WaterServings;
    npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
    m_LastPumpVisitor=index;
    if(NearWaterPoint()) m_Sounds.emit(GameSound::Cue::Drink);
    m_PumpFlowUntil=m_WorldSeconds+2.f;
    RecordMonitorEvent(npc.village,"resident_supply","주민이 복구된 급수대에서 식수를 마셨습니다.");
    return true;
}

bool PrototypeWorld::UpdateResidentWater(ResidentNpc& npc)
{
    if(npc.home<0) return false;
    if(npc.waterToCarry>0 && npc.supplySite>=0 && npc.supplyItem==ItemArt::RawWater &&
       npc.workDestination==npc.supplySite && ResidentSupplyAvailable(npc.supplySite,ItemArt::RawWater)>0)
        return GatherResidentSupply(npc,ItemArt::RawWater);
    npc.waterToCarry=0;
    if(npc.hydration>=35.f || npc.drinkingWater>0) return false;
    if(npc.homeWater>0) {
        if(AtWorkStation(npc,npc.home)) {
            --npc.homeWater;
            npc.hydration=(std::min)(100.f,npc.hydration+kWaterRecovery);
        }
        return true;
    }
    return GatherResidentSupply(npc,ItemArt::RawWater);
}

bool PrototypeWorld::ObtainResidentMaterial(ResidentNpc& npc,int item,int needed)
{
    const int missing=needed-npc.belongings[item];
    if(missing<=0) return false;
    if(TryShareWorkMaterial(int(&npc-m_Residents.data()),item)) return true;
    if(npc.homeSupplies[item]>0) {
        if(AtWorkStation(npc,npc.home)) {
            const int amount=(std::min)(missing,npc.homeSupplies[item]);
            npc.belongings[item]+=amount;
            npc.homeSupplies[item]-=amount;
        }
        return true;
    }
    return GatherResidentSupply(npc,item);
}

bool PrototypeWorld::StoreResidentSurplus(ResidentNpc& npc,bool poweredOrder)
{
    const int keepWood=npc.crateOrderPending?kCrateWood:0;
    const int keepParts=poweredOrder?1:0;
    const int items[]={ItemArt::Wood,ItemArt::Scrap,ItemArt::MachinePart};
    const int keep[]={keepWood,keepParts,keepParts};
    std::array<int,3> move{};
    for(size_t i=0;i<move.size();++i)
        move[i]=(std::min)((std::max)(0,npc.belongings[items[i]]-keep[i]),
            kResidentStorageLimit-npc.homeSupplies[items[i]]);
    const int water=(std::min)(npc.drinkingWater,kResidentStorageLimit-npc.homeWater);
    if(water==0 && std::none_of(move.begin(),move.end(),[](int amount){return amount>0;})) return false;
    if(AtWorkStation(npc,npc.home)) {
        for(size_t i=0;i<move.size();++i) {
            npc.belongings[items[i]]-=move[i];
            npc.homeSupplies[items[i]]+=move[i];
        }
        npc.drinkingWater-=water;
        npc.homeWater+=water;
    }
    return true;
}

void PrototypeWorld::UseCropCrate()
{
    const int index=CurrentWorkSite();
    if(index<0 || !GetWorkSite(index).crateCount) {
        SetDialogue("[작물 상자] 상자가 설치된 공방 입구에서 Shift+J를 누르세요."); return;
    }
    auto site=GetWorkSite(index);
    const bool deposit=m_Resources[5]>0;
    const int amount=deposit?(std::min)(m_Resources[5],site.crateCount*12-site.storedCrops):
        (std::min)(site.storedCrops,120-ResourceLoad());
    if(amount>0) {
        auto& crate=m_CrateAge[index];
        crate.Sync(ItemArt::Crop,site.storedCrops);
        m_Age.Sync(ItemArt::Crop,m_Resources[5]);
        if(deposit) m_Age.Move(ItemArt::Crop,m_Resources[5],amount,&crate);
        else crate.Move(ItemArt::Crop,site.storedCrops,amount,&m_Age);
        if(!deposit && amount==site.storedCrops) m_CrateAge.erase(index);
    }
    site.storedCrops+=deposit?amount:-amount;
    m_Resources[5]+=deposit?-amount:amount;
    SetDialogue("[작물 상자] "+std::to_string(site.crateCount)+"개 · 작물 "+std::to_string(site.storedCrops)+"/"+
        std::to_string(site.crateCount*12)+" · 이번 "+(deposit?"보관 ":"회수 ")+std::to_string(amount)+"개");
}

bool PrototypeWorld::NearWaterPoint() const
{
    if(m_Interior.model>=0) {
        if(m_PlayerFloor!=0 || m_CisternSite<0 || HomeAddress(m_Interior)!=m_CisternSite) return false;
        const auto& furniture=RoomDecorations();
        for(int i=0;i<int(furniture.size());++i)
            if(furniture[i].asset==SupplyMesh::Cistern) return CanReachFurniture(i,1.5f);
        return false;
    }
    return WorldContent::TilesToMetres(hypotf(m_PlayerX-m_WaterPoint[0],m_PlayerY-m_WaterPoint[1]))<=1.5f;
}

// A tile centre alone does not establish that the intervening pavement is clear.
std::vector<PrototypeWorld::WalkTile> PrototypeWorld::ResidentWorkPath(
    const ResidentNpc& npc,WalkTile start,WalkTile goal) const
{
    const auto* avoid=npc.retreatGuard>=0 && !m_Guards[npc.retreatGuard].disabled?&m_Guards[npc.retreatGuard]:nullptr;
    // During escape the existing safe route takes priority over a detour
    // through a known threat to reach a marked crossing.
    const bool preferSidewalk=!avoid || npc.hydration>=15.f ||
        std::hypot(float(start[0]-avoid->home[0]),float(start[1]-avoid->home[1]))>12.f;
    auto route=VillagePath(start,goal,20,avoid,preferSidewalk);
    // A straight line between home and work can cross the river far from a bridge.
    if(route.empty()) route=VillagePath(start,goal,100,avoid,preferSidewalk);
    return route;
}

// Keep the cached geometry shared with player guidance. Walking preferences
// depend on the finished street markings and must never enter that cache.
int PrototypeWorld::PedestrianCost(WalkTile from,WalkTile to) const
{
    if(abs(to[0])>=kExtent || abs(to[1])>=kExtent) return 0;
    const int cell=(to[1]+kExtent)*kSide+to[0]+kExtent;
    if(m_Terrain[cell]==Terrain::Bridge) {
        for(int d:{1,-1,kSide,-kSide})
            if(m_Terrain[cell+d]==Terrain::Water) return 1;
        return 12;
    }
    if(!m_RoadClasses[cell] || m_Terrain[cell]!=Terrain::Road) {
        if(m_SidewalkTiles[cell] || m_BuildingAccess[cell] || m_FacilityAccess[cell] ||
           m_Terrain[cell]==Terrain::Road) return 0;
        return 1;
    }
    const int flags=TrafficAt(to);
    if(flags&Crossing) return 1;
    // Some older blocks have no marked crossing. Keep a short transverse
    // crossing reachable without treating the carriageway as a footpath.
    const bool along=from[0]!=to[0]?(flags&(East|West)):(flags&(North|South));
    return (flags&Junction)?220:along?160:48;
}

void PrototypeWorld::ClearResidentLane(ResidentNpc& npc)
{
    if(npc.interior.model>=0 || npc.usesBuildingSurface ||
       std::hypot(npc.worldX-npc.goalX,npc.worldY-npc.goalY)>.003f) return;
    const WalkTile start{{int(std::lround(npc.worldX)),int(std::lround(npc.worldY))}};
    if(!MotorRoad(start) || GetTerrain(start[0],start[1])==Terrain::Bridge) return;
    // Interrupted routines and old saves can leave someone waiting in a lane.
    // Walk to the nearest unobstructed verge rather than teleporting.
    for(int r=1;r<=12;++r) for(const auto& d:std::array<WalkTile,4>{{{{1,0}},{{-1,0}},{{0,1}},{{0,-1}}}}) {
        const WalkTile p{{start[0]+d[0]*r,start[1]+d[1]*r}};
        if(MotorRoad(p) || !CanWalk(float(p[0]),float(p[1]))) continue;
        bool clear=true;
        for(int j=1;j<=r*12 && clear;++j) {
            const float f=float(j)/(r*12);
            clear=CanWalk(npc.worldX+(p[0]-npc.worldX)*f,npc.worldY+(p[1]-npc.worldY)*f);
        }
        if(!clear) continue;
        npc.goalX=float(p[0]);npc.goalY=float(p[1]);
        npc.workRoute.clear();
        return;
    }
}

std::vector<PrototypeWorld::WalkTile> PrototypeWorld::VillagePath(WalkTile start,WalkTile goal,int margin,
    const DistrictGuard* avoid,bool pedestrian) const
{
    const int left=(std::min)(start[0],goal[0])-margin, top=(std::min)(start[1],goal[1])-margin;
    const int width=abs(start[0]-goal[0])+2*margin+1,height=abs(start[1]-goal[1])+2*margin+1;
    auto index=[&](WalkTile p){return (p[1]-top)*width+p[0]-left;};
    auto point=[&](int i)->WalkTile{return {{left+i%width,top+i/width}};};
    auto remaining=[&](WalkTile p){return abs(p[0]-goal[0])+abs(p[1]-goal[1]);};
    using Entry=std::pair<int,int>;
    std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> pending;
    std::vector<int> parent(width*height,-1),distance(width*height,INT_MAX);
    const auto dangerCost=[&](WalkTile tile) {
        if(!avoid) return 0;
        const auto& from=avoid->home;
        const auto& to=avoid->approach;
        const float dx=float(to[0]-from[0]),dy=float(to[1]-from[1]);
        const float lengthSquared=dx*dx+dy*dy;
        const float progress=avoid->patrol && lengthSquared>0.f?
            fmaxf(0.f,fminf(1.f,((tile[0]-from[0])*dx+(tile[1]-from[1])*dy)/lengthSquared)):0.f;
        const float x=tile[0]-from[0]-progress*dx,y=tile[1]-from[1]-progress*dy;
        const float radius=kGuardPursuitLimit;
        if(x*x+y*y>radius*radius) return 0;
        for(int sample=1;sample<=12;++sample) {
            const float t=sample/12.f;
            if(!CanWalk(tile[0]-x*t,tile[1]-y*t)) return 0;
        }
        return 100;
    };
    const int first=index(start),last=index(goal);
    pending.emplace(remaining(start),first);
    distance[first]=0;
    const int steps[][2]={{1,0},{0,1},{-1,0},{0,-1}};
    while(!pending.empty()) {
        const auto entry=pending.top(); pending.pop();
        const int current=entry.second;
        const auto from=point(current);
        if(current==last) {
            std::vector<WalkTile> route;
            for(int i=last;i>=0;i=parent[i]) route.push_back(point(i));
            std::reverse(route.begin(),route.end());
            return route;
        }
        if(entry.first!=distance[current]+remaining(from)) continue;
        for(const auto& step:steps) {
            WalkTile next={{from[0]+step[0],from[1]+step[1]}};
            if(next[0]<left || next[0]>=left+width || next[1]<top || next[1]>=top+height) continue;
            const int n=index(next);
            if(distance[n]<=distance[current]+1) continue;
            // Prefer room on either side of a marker so a player can round a turn
            // without having to stand on the exact centre of the tile.
            const uint64_t key=(uint64_t(uint32_t(from[0]+32768))<<32) |
                (uint64_t(uint32_t(from[1]+32768))<<2) | uint64_t(&step-steps);
            const auto found=m_OutdoorStepCosts.find(key);
            int stepCost;
            if(found!=m_OutdoorStepCosts.end()) stepCost=found->second;
            else {
                bool clear=true,wide=true;
                for(int sample=1;sample<=10 && clear;++sample) {
                    const float x=from[0]+step[0]*sample*.1f,y=from[1]+step[1]*sample*.1f;
                    clear=CanWalk(x,y);
                    if(clear && wide) {
                        const float margin=.38f;
                        wide=CanWalk(x+step[1]*margin,y+step[0]*margin) &&
                             CanWalk(x-step[1]*margin,y-step[0]*margin);
                    }
                }
                stepCost=clear?(wide?1:12):0;
                m_OutdoorStepCosts.emplace(key,stepCost);
            }
            if(!stepCost) continue;
            const int cost=distance[current]+stepCost+dangerCost(next)+
                (pedestrian?PedestrianCost(from,next):0);
            if(cost>=distance[n]) continue;
            parent[n]=current;
            distance[n]=cost;
            pending.emplace(distance[n]+remaining(next),n);
        }
    }
    return {};
}

void PrototypeWorld::PlaceSupplyGuards()
{
    m_Guards.clear();
    DistrictGuard starter;
    if(m_FieldPath.size()>=2) {
        starter.home=m_FieldPath.back();
        starter.approach=m_FieldPath[m_FieldPath.size()-2];
    } else {
        starter.home=starter.approach={{m_StartX,m_StartY}};
        for(int radius=6;radius>=1 && starter.home==starter.approach;--radius) {
            for(int dx=-radius;dx<=radius && starter.home==starter.approach;++dx) for(int dy=-radius;dy<=radius;++dy) {
                if((std::max)(abs(dx),abs(dy))!=radius) continue;
                const WalkTile end={{m_StartX+dx,m_StartY+dy}};
                if(!CanWalk(float(end[0]),float(end[1]))) continue;
                const auto route=VillagePath(starter.home,end);
                if(route.size()<2) continue;
                starter.home=end; starter.approach=route[route.size()-2]; break;
            }
        }
    }
    starter.district=MonitoringDistrictAt(float(starter.home[0]),float(starter.home[1]),m_StartCity);
    m_Guards.push_back(starter);
    for(int d=0;d<29;++d) {
        if(d==starter.district) continue;
        const int city=MonitoringCityForDistrict(d);
        int cx,cy;
        WorldContent::DistrictCenter(city,d-m_Cities[city].firstDistrict,cx,cy,m_Layout);
        // Guard a real facility in the district's central activity area. Houses stay private.
        const int zone=UrbanZoneAt(cx,cy,city);
        std::vector<std::tuple<int,int,int>> lots;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const auto& f=m_Facilities[i];
            if(f.district!=d || f.type==TypeId(FacilityType::DetachedResidence) ||
               f.type==TypeId(FacilityType::SharedResidence)) continue;
            const int distance=abs(f.x-cx)+abs(f.y-cy);
            const int affinity=WorldContent::UrbanFacilityWeight(WorldContent::kSiteBalance[f.type].basicType,zone);
            lots.emplace_back(-affinity,distance,i);
        }
        std::sort(lots.begin(),lots.end());
        DistrictGuard guard;
        guard.district=d;
        for(const auto& lot:lots) {
            const auto door=GetWorkSite(std::get<2>(lot)).access;
            for(const WalkTile step:{WalkTile{{1,0}},WalkTile{{-1,0}},WalkTile{{0,1}},WalkTile{{0,-1}}}) {
                WalkTile home={{door[0]+step[0]*3,door[1]+step[1]*3}};
                WalkTile approach={{home[0]-step[0],home[1]-step[1]}};
                if(MonitoringDistrictAt(float(home[0]),float(home[1]))!=d ||
                   MonitoringDistrictAt(float(approach[0]),float(approach[1]))!=d) continue;
                bool clear=true;
                for(int n=0;n<=30 && clear;++n)
                    clear=CanWalk(door[0]+step[0]*n*.1f,door[1]+step[1]*n*.1f);
                if(!clear) continue;
                guard.home=home; guard.approach=approach;
                break;
            }
            if(guard.home!=guard.approach) break;
        }
        // In dense older layouts a doorway may have no three-tile apron.
        // Use the closest walkable street segment in the same district.
        if(guard.home==guard.approach) {
            const auto& town=m_Cities[city];
            int best=INT_MAX;
            for(int y=town.y-town.radius;y<=town.y+town.radius;++y) for(int x=town.x-town.radius;x<=town.x+town.radius;++x) {
                const int distance=abs(x-cx)+abs(y-cy);
                if(distance>=best || abs(x)>kExtent || abs(y)>kExtent || !m_RoadClasses[(y+kExtent)*kSide+x+kExtent] ||
                   MonitoringDistrictAt(float(x),float(y))!=d || !CanWalk(float(x),float(y))) continue;
                for(const WalkTile step:{WalkTile{{1,0}},WalkTile{{0,1}},WalkTile{{-1,0}},WalkTile{{0,-1}}}) {
                    const WalkTile end={{x+step[0],y+step[1]}};
                    if(MonitoringDistrictAt(float(end[0]),float(end[1]))!=d) continue;
                    bool clear=true;
                    for(int n=1;n<=10 && clear;++n) clear=CanWalk(x+n*.1f*step[0],y+n*.1f*step[1]);
                    if(clear) { guard.home={{x,y}}; guard.approach=end; best=distance; break; }
                }
            }
        }
        if(guard.home!=guard.approach) m_Guards.push_back(guard);
    }
}

void PrototypeWorld::ExpandDistrictPopulation()
{
    std::array<int,29> people{},patrols{};
    std::vector<bool> occupied(m_Buildings.size());
    std::vector<int> growers(m_Facilities.size());
    for(const auto& npc:m_Residents) {
        if(npc.home>=int(m_Facilities.size())) {
            occupied[npc.home-m_Facilities.size()]=true;
            ++people[GetWorkSite(npc.home).district];
        }
        if(npc.field>=0) ++growers[npc.field];
    }
    auto addPatrol=[&](int district,const WalkTile& a,const WalkTile& b) {
        if(patrols[district]>=2 || MonitoringDistrictAt(float(a[0]),float(a[1]))!=district ||
           MonitoringDistrictAt(float(b[0]),float(b[1]))!=district) return;
        for(const auto& g:m_Guards)
            if(std::hypot(float(g.home[0]-a[0]),float(g.home[1]-a[1]))<7.f) return;
        if(std::hypot(float(a[0]-m_StartX),float(a[1]-m_StartY))<6.f) return;
        DistrictGuard g;
        g.district=district; g.home=a; g.approach=b; g.patrol=true;
        g.offset=.25f*(1+patrols[district]);
        m_Guards.push_back(g);
        ++patrols[district];
    };
    auto patrolOnRoute=[&](int district,const std::vector<WalkTile>& route,int limit) {
        for(size_t j=2;j+4<route.size() && patrols[district]<limit;++j) {
            const auto a=route[j],b=route[j+3];
            if((a[0]==b[0] && abs(a[1]-b[1])==3) || (a[1]==b[1] && abs(a[0]-b[0])==3))
                addPatrol(district,a,b);
        }
    };
    // Cover established supply runs as well as the new households' routes.
    for(const auto& npc:m_Residents) {
        if(npc.home<0 || npc.field<0) continue;
        const auto home=GetWorkSite(npc.home);
        if(patrols[home.district]) continue;
        const auto field=GetWorkSite(npc.field).access;
        auto route=VillagePath(home.access,field);
        if(route.empty()) route=VillagePath(home.access,field,100);
        patrolOnRoute(home.district,route,1);
    }
    for(int i=0;i<int(m_Buildings.size());++i) {
        const auto& house=m_Buildings[i];
        const int d=house.district;
        if(people[d]>=6 || occupied[i] || house.appearance!=TypeId(FacilityType::DetachedResidence)) continue;
        const int home=int(m_Facilities.size())+i;
        const auto door=GetWorkSite(home).access;
        if(!CanWalk(float(door[0]),float(door[1]))) continue;
        std::vector<std::pair<int,int>> fields;
        const int city=MonitoringCityForDistrict(d);
        for(int f=0;f<int(m_Facilities.size());++f) {
            const auto& site=m_Facilities[f];
            if(site.type!=TypeId(FacilityType::CropProduction) || MonitoringCityForDistrict(site.district)!=city) continue;
            const int cost=abs(site.x-door[0])+abs(site.y-door[1])+growers[f]*8+(site.district==d?0:120);
            fields.emplace_back(cost,f);
        }
        std::sort(fields.begin(),fields.end());
        for(const auto& field:fields) {
            const auto end=GetWorkSite(field.second).access;
            auto route=VillagePath(door,end);
            if(route.size()<2) continue;
            ResidentNpc npc{};
            npc.village=city; npc.home=home; npc.field=field.second; npc.role=i%3;
            const auto start=route[route.size()*(1+people[d]%4)/6];
            npc.worldX=npc.goalX=float(start[0]); npc.worldY=npc.goalY=float(start[1]);
            npc.rethinkAt=float(i%8);
            m_Residents.push_back(npc);
            ++people[d]; ++growers[field.second];
            // Patrol a straight stretch on an actual walking route, away from the doorstep.
            patrolOnRoute(d,route,2);
            break;
        }
    }
    // Where a commute turns too often, use a separate connected district road.
    for(int d=0;d<29;++d) {
        if(patrols[d]>=2) continue;
        const int city=MonitoringCityForDistrict(d);
        int cx,cy; WorldContent::DistrictCenter(city,d-m_Cities[city].firstDistrict,cx,cy,m_Layout);
        for(int r=0;r<=2*m_Cities[city].radius && patrols[d]<2;++r) {
            for(int y=-r;y<=r && patrols[d]<2;++y) for(int x=-r;x<=r && patrols[d]<2;++x) {
                if((std::max)(abs(x),abs(y))!=r) continue;
                WalkTile a={{cx+x,cy+y}};
                if(abs(a[0])>=kExtent-3 || abs(a[1])>=kExtent-3 || !m_RoadClasses[(a[1]+kExtent)*kSide+a[0]+kExtent]) continue;
                for(const auto step:{WalkTile{{1,0}},WalkTile{{0,1}}}) {
                    WalkTile b={{a[0]+step[0]*3,a[1]+step[1]*3}};
                    bool clear=true;
                    for(int t=0;t<=30 && clear;++t) clear=CanWalk(a[0]+t*.1f*step[0],a[1]+t*.1f*step[1]);
                    if(clear) addPatrol(d,a,b);
                }
            }
        }
    }
}

// Later households can inherit a door on an earlier patrol. Preserve guard
// indices, segment length and direction of travel when moving those routes.
void PrototypeWorld::ClearHomePatrols()
{
    std::vector<WalkTile> doors;
    for(const auto& npc:m_Residents) if(npc.home>=0) doors.push_back(GetWorkSite(npc.home).access);
    if(m_StarterHome>=0) doors.push_back(GetWorkSite(m_StarterHome).access);
    auto blocked=[&](WalkTile a,WalkTile b) {
        for(const auto& door:doors) {
            const int dx=(std::max)({a[0]-door[0],door[0]-b[0],0});
            const int dy=(std::max)({a[1]-door[1],door[1]-b[1],0});
            if(dx*dx+dy*dy<=kGuardPursuitLimit*kGuardPursuitLimit) return true;
        }
        return false;
    };
    for(auto& g:m_Guards) {
        if(!g.patrol) continue;
        auto a=g.home,b=g.approach;
        if(a>b) std::swap(a,b);
        if(!blocked(a,b)) continue;
        const auto tryStreet=[&](int x,int y,int dx,int dy) {
            if(abs(x)>=kExtent-3 || abs(y)>=kExtent-3 || !m_RoadClasses[(y+kExtent)*kSide+x+kExtent]) return false;
            WalkTile start={{x,y}},end={{x+dx*3,y+dy*3}};
            if(MonitoringDistrictAt(float(x),float(y))!=g.district ||
               MonitoringDistrictAt(float(end[0]),float(end[1]))!=g.district || blocked(start,end)) return false;
            if(std::hypot(float(x-m_StartX),float(y-m_StartY))<6.f) return false;
            for(const auto& other:m_Guards)
                if(&g!=&other && std::hypot(float(other.home[0]-x),float(other.home[1]-y))<7.f) return false;
            for(int i=0;i<=60;++i) if(!CanWalk(x+i*.05f*dx,y+i*.05f*dy)) return false;
            g.home=start;g.approach=end;
            return true;
        };
        bool placed=false;
        for(int r=0;r<=48 && !placed;++r)
            for(int y=-r;y<=r && !placed;++y) for(int x=-r;x<=r && !placed;++x) {
                if((std::max)(abs(x),abs(y))!=r) continue;
                placed=tryStreet(a[0]+x,a[1]+y,1,0) || tryStreet(a[0]+x,a[1]+y,0,1);
            }
    }
}

void PrototypeWorld::PlaceWaterStation()
{
    const WalkTile start={{m_StartX,m_StartY}};
    // Locate the standpipe on an accessible utility apron, never on the car
    // lanes or on a doorway. A surviving neighbourhood outlet is a fallback.
    std::vector<std::pair<int,WalkTile>> aprons;
    // The indoor reservoir and public outlet draw on one physical stock.
    // Keep the reservoir in the local workshop when the plant is out of town.
    m_CisternSite=m_LocalWorkshop;
    int nearestPlant=42;
    auto apron=[&](WalkTile access,int priority) {
        for(int dy=-3;dy<=3;++dy) for(int dx=-3;dx<=3;++dx) {
            const int x=access[0]+dx,y=access[1]+dy;
            if(abs(x)>=kWorldExtent || abs(y)>=kWorldExtent || dx*dx+dy*dy>10) continue;
            const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(m_RoadClasses[cell] || m_RailTiles[cell] || m_FacilityFootprints[cell] ||
                m_BuildingFootprints[cell] || m_BuildingAccess[cell] || m_FacilityAccess[cell] ||
                GetTerrain(x,y)==Terrain::Bridge || !CanWalk(float(x),float(y))) continue;
            const int distance=abs(x-m_StartX)+abs(y-m_StartY);
            aprons.emplace_back(priority+distance+6*(dx*dx+dy*dy),WalkTile{{x,y}});
        }
    };
    for(const auto& site:m_Facilities) {
        if(site.type!=TypeId(FacilityType::IntegratedWaterFacility) ||
           MonitoringCityForDistrict(site.district)!=m_StartCity) continue;
        const auto offset=WorldContent::FacilityAccessOffset(site.type);
        const int distance=abs(site.x+offset.x-m_StartX)+abs(site.y+offset.y-m_StartY);
        if(distance<nearestPlant) {
            nearestPlant=distance;
            m_CisternSite=int(&site-m_Facilities.data());
        }
        apron({{site.x+offset.x,site.y+offset.y}},0);
    }
    for(const auto& tap:m_NeighborhoodWater)
        if(abs(tap.access[0]-m_StartX)+abs(tap.access[1]-m_StartY)<80) apron(tap.access,10);
    if(!m_WorkshopPath.empty()) apron(m_WorkshopPath.back(),32);
    if(!m_FieldPath.empty()) apron(m_FieldPath.back(),32);
    // A neighbourhood standpipe may share a residential forecourt in towns
    // whose treatment plant is distant. Do not occupy the home entry tile.
    if(m_StarterHome>=0) apron(WorkAccess(m_StarterHome),22);
    for(int i=0;i<int(m_Buildings.size());++i) {
        const auto& b=m_Buildings[i];
        if(abs(b.x-m_StartX)+abs(b.y-m_StartY)>16) continue;
        const auto id=int(m_Facilities.size())+i;
        apron(WorkAccess(id),48);
    }
    std::sort(aprons.begin(),aprons.end());
    int best=INT_MAX;
    for(const auto& candidate:aprons) {
        if(candidate.first>=best) break;
        const auto tile=candidate.second;
        const auto route=VillagePath(start,tile);
        if(route.empty()) continue;
        const int direct=abs(tile[0]-start[0])+abs(tile[1]-start[1]);
        const bool exposed=std::any_of(m_Guards.begin(),m_Guards.end(),[&](const DistrictGuard& g) {
            if(g.disabled) return false;
            return std::any_of(route.begin(),route.end(),[&](const WalkTile& step) {
                const int dx=g.home[0]-step[0],dy=g.home[1]-step[1];
                return dx*dx+dy*dy<=(g.patrol?16:9);
            });
        });
        const int score=candidate.first+int(route.size())-1-direct+(exposed?35:0);
        if(score<best) {best=score;m_WaterPoint=tile;}
    }
    if(best==INT_MAX) {
        // On exceptional maps search a reachable pedestrian tile, never a traffic lane.
        for(int r=1;r<=32;++r) for(int dy=-r;dy<=r;++dy) for(int dx=-r;dx<=r;++dx) {
            if(abs(dx)!=r && abs(dy)!=r) continue;
            const int x=start[0]+dx,y=start[1]+dy;
            if(abs(x)>=kWorldExtent || abs(y)>=kWorldExtent) continue;
            const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(!m_RoadClasses[cell] && !m_FacilityAccess[cell] && !m_BuildingAccess[cell] &&
               !m_RailTiles[cell] && !m_FacilityFootprints[cell] && !m_BuildingFootprints[cell] &&
               GetTerrain(x,y)!=Terrain::Bridge && CanWalk(float(x),float(y)) &&
               !VillagePath(start,{{x,y}}).empty()) {m_WaterPoint={{x,y}};return;}
        }
    }
}

void PrototypeWorld::InitializeVillageWalk()
{
    const WalkTile start={{m_StartX,m_StartY}};
    auto connect=[&](FacilityType type,int& selected,std::vector<WalkTile>& route) {
        std::vector<std::pair<int,int>> candidates;
        for(int i=0;i<int(m_Facilities.size());++i) {
            const auto& site=m_Facilities[i];
            if(site.type!=TypeId(type) || MonitoringCityForDistrict(site.district)!=m_StartCity) continue;
            const auto access=WorldContent::FacilityAccessOffset(site.type);
            candidates.emplace_back(abs(site.x+access.x-m_StartX)+abs(site.y+access.y-m_StartY),i);
        }
        std::sort(candidates.begin(),candidates.end());
        for(const auto& candidate:candidates) {
            const auto& site=m_Facilities[candidate.second];
            const auto access=WorldContent::FacilityAccessOffset(site.type);
            route=VillagePath(start,{{site.x+access.x,site.y+access.y}});
            if(!route.empty()) {selected=candidate.second; break;}
        }
    };
    connect(FacilityType::FabricationRepairWorkshop,m_LocalWorkshop,m_WorkshopPath);
    connect(FacilityType::CropProduction,m_LocalField,m_FieldPath);
    if(m_LocalWorkshop<0) return;
    for(size_t i=0;i<m_Residents.size();++i) {
        auto& npc=m_Residents[i];
        if(npc.village!=m_StartCity || npc.role!=0) continue;
        m_LocalWorker=int(i);
        // A specialist retains a home and schedule like any other resident.
        break;
    }
}

#include "PublicTransit.inl"
