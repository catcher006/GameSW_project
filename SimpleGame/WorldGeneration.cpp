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
