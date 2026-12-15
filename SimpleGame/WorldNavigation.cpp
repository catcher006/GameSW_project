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
        if(patrols[district]>=4 || MonitoringDistrictAt(float(a[0]),float(a[1]))!=district ||
           MonitoringDistrictAt(float(b[0]),float(b[1]))!=district) return;
        for(const auto& g:m_Guards)
            if(std::hypot(float(g.home[0]-a[0]),float(g.home[1]-a[1]))<7.f) return;
        if(std::hypot(float(a[0]-m_StartX),float(a[1]-m_StartY))<6.f) return;
        DistrictGuard g;
        g.district=district; g.home=a; g.approach=b; g.patrol=true;
        g.offset=.25f*((1+patrols[district])%4);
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
    // Complete the original routes first so existing save indices remain stable.
    for(int quota:{2,4}) {
        if(quota==4) m_OriginalGuardCount=m_Guards.size();
        for(int d=0;d<29;++d) {
            if(patrols[d]>=quota) continue;
            const int city=MonitoringCityForDistrict(d);
            int cx,cy; WorldContent::DistrictCenter(city,d-m_Cities[city].firstDistrict,cx,cy,m_Layout);
            for(int r=0;r<=2*m_Cities[city].radius && patrols[d]<quota;++r) {
                for(int y=-r;y<=r && patrols[d]<quota;++y) for(int x=-r;x<=r && patrols[d]<quota;++x) {
                    if((std::max)(abs(x),abs(y))!=r) continue;
                    WalkTile a={{cx+x,cy+y}};
                    if(abs(a[0])>=kExtent-3 || abs(a[1])>=kExtent-3 || !m_RoadClasses[(a[1]+kExtent)*kSide+a[0]+kExtent]) continue;
                    for(const auto step:{WalkTile{{1,0}},WalkTile{{0,1}}}) {
                        WalkTile b={{a[0]+step[0]*3,a[1]+step[1]*3}};
                        bool clear=true;
                        for(int t=0;t<=30 && clear;++t) clear=CanWalk(a[0]+t*.1f*step[0],a[1]+t*.1f*step[1]);
                        if(clear && patrols[d]<quota) addPatrol(d,a,b);
                    }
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
