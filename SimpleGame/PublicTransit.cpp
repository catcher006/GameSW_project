#include "stdafx.h"
#include "PrototypeWorld.h"
#include "ItemArt.h"
#include "WorldScale.h"
#include "SupplyMesh.h"
#include "FacilityCatalog.h"
#include "UrbanPlanning.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>

// Public cars share world state. Road cells are four metres wide.
// Only derive the road graph from the generated world, never from the map UI.

namespace {
constexpr float TransitAcceleration=11.f;
std::wstring TransitText(const std::string& s)
{
    const int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);
    std::wstring result(n,L' ');
    if(n) MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),&result[0],n);
    return result;
}
std::wstring TransitKey(const std::wstring& text)
{
    std::wstring key;
    for(auto c:text) if(c>L' ' && c!=L'　') key+=c;
    return key;
}
}

void PrototypeWorld::AddTrafficSound(GameSound::Scene& scene) const
{
    for(int i=0;i<int(m_Cars.size());++i) {
        const auto& c=m_Cars[i];
        if(c.passenger==EmptyCar) continue;
        const float speed=fminf(1.f,fmaxf(0.f,c.speed/TransitSpeed));
        if(i==m_Riding) { scene.traffic[0]={speed,1,0,0};continue; }
        const float dx=c.X()-m_PlayerX,dy=c.Y()-m_PlayerY;
        const float distance=hypotf(dx,dy);
        if(distance>=10.f) continue;
        const float level=.78f*(1-distance*.1f)/(1+.15f*distance*distance);
        const float pan=.88f*(dx-dy)*.70710678f/fmaxf(1.f,distance);
        auto& side=scene.traffic[pan<0?1:2];
        if(level<=side.level) continue;
        const float radial=-(dx*c.direction[0]+dy*c.direction[1])/fmaxf(1.f,distance);
        side={speed,level,pan,speed*fmaxf(-1.f,fminf(1.f,radial))};
    }
}

void PrototypeWorld::InitializeTransit()
{
    BuildTraffic();
    m_Cars.clear();
    m_Boarding=m_Riding=-1;
    auto park=[&](int site) {
        if(site<0) return;
        WalkTile stop;
        if(!ParkingNear(WorkAccess(site),-1,stop)) return;
        for(const auto& c:m_Cars)
            if(std::hypot(c.tile[0]-stop[0],c.tile[1]-stop[1])<8.f) return;
        PublicCar car;
        car.tile=stop;
        car.direction=LaneHeading(stop);
        m_Cars.push_back(car);
    };
    // Give new residents a personal charging cell. Loading restores their saved inventory.
    for(auto& npc:m_Residents) if(npc.IsAutonomous() && !npc.belongings[ItemArt::Cell])
        npc.belongings[ItemArt::Cell]=1;
    park(PlayerHome());
    park(m_LocalWorkshop);
    for(int i=0;i<int(m_Facilities.size());++i)
        if(m_Facilities[i].type==TypeId(WorldContent::FacilityType::TransitTerminal)) park(i);
    for(size_t i=0;i<m_Residents.size();i+=2) park(m_Residents[i].home);
}

bool PrototypeWorld::CanBoard(int i) const
{
    if(i<0 || i>=int(m_Cars.size()) || m_Interior.model>=0 || m_PlayerUsesBuildingSurface ||
       m_PlayerFloor || Riding() || IsIncapacitated() || m_Sleeping || BackpackBusy() || m_Recipe>=0) return false;
    const auto& car=m_Cars[i];
    if(car.passenger!=EmptyCar) return false;
    const float x=WorldContent::TilesToMetres(m_PlayerX-car.X()),y=WorldContent::TilesToMetres(m_PlayerY-car.Y());
    if(std::hypot(x,y)>2.8f) return false;
    for(int step=1;step<6;++step)
        if(!CanWalk(m_PlayerX+(car.X()-m_PlayerX)*step/6,m_PlayerY+(car.Y()-m_PlayerY)*step/6)) return false;
    return true;
}

int PrototypeWorld::NearbyCar() const
{
    for(int i=0;i<int(m_Cars.size());++i) if(CanBoard(i)) return i;
    return -1;
}

int PrototypeWorld::TransitRange() const
{
    const int i=Riding()?m_Riding:m_Boarding;
    return i>=0?int(m_Cars[i].rangeMetres):0;
}

int PrototypeWorld::CellsInBag() const
{
    return CanUseBackpack()?m_Resources[ItemArt::Cell]:0;
}

void PrototypeWorld::BoardCar(int i)
{
    if(!CanBoard(i)) return;
    DismissDialogue();
    OpenStreetMap();
    if(!m_MapOpen) return;
    m_Boarding=i;
    m_Sounds.emit(GameSound::Cue::Board);
    m_PlayerVelocity={};
    m_Trip={};m_TripRoute.clear();
    SearchTransit(L"");
    if(!m_Destination.name.empty() && m_Destination.kind!=Shuttle) PlanTrip(m_Destination);
    ShowTransitMap(MapZoom::Fit);
}

void PrototypeWorld::SearchTransit(const std::wstring& text)
{
    if(!TransitOpen()) return;
    m_Trip={};m_TripRoute.clear();
    auto& map=m_StreetMap;
    map.first=0;map.choosing=false;map.x=m_PlayerX;map.y=m_PlayerY;
    BuildPlaces(map.places);
    const auto key=TransitKey(text);
    auto& places=map.places;
    const bool numbered=!key.empty() && key.back()>=L'0' && key.back()<=L'9';
    auto matches=[&](const std::wstring& value) {
        const auto field=TransitKey(value);
        if(!numbered) return field.find(key)!=std::wstring::npos;
        if(field.size()<key.size()) return false;
        const auto offset=field.size()-key.size();
        if(offset && key.front()>=L'0' && key.front()<=L'9' &&
           field[offset-1]>=L'0' && field[offset-1]<=L'9') return false;
        return field.compare(offset,key.size(),key)==0;
    };
    places.erase(std::remove_if(places.begin(),places.end(),[&](const MapPlace& p) {
        return p.kind==Shuttle || (!key.empty() && !matches(p.name) && !matches(p.address));
    }),places.end());
    // Known places support partial matches. Unvisited addresses require the
    // actual street and number, and never disclose the occupant or supplies.
    if(numbered) {
        if(m_TransitAddresses.empty()) {
            for(int i=0;i<int(m_Facilities.size()+m_Buildings.size());++i)
                m_TransitAddresses.push_back(TransitText(WorkSiteAddress(i)));
        }
        std::vector<MapPlace> exact;
        for(int i=0;i<int(m_TransitAddresses.size());++i) {
            const auto& address=m_TransitAddresses[i];
            const auto full=TransitKey(address);
            if(key.size()>full.size() || full.compare(full.size()-key.size(),key.size(),key)!=0) continue;
            const auto split=address.rfind(L' ');
            if(split==std::wstring::npos || key.size()<=address.size()-split-1) continue;
            const auto street=address.rfind(L' ',split-1);
            if(street==std::wstring::npos || key.size()<TransitKey(address.substr(street+1)).size()) continue;
            const auto p=WorkAccess(i);
            exact.push_back({float(p[0]),float(p[1]),WorldContent::TilesToMetres(std::hypot(m_PlayerX-p[0],m_PlayerY-p[1])),
                             L"입력한 주소",address,Landmark,i});
            if(full==key) {exact={exact.back()};break;}
        }
        if(!exact.empty()) places.swap(exact);
    }
    if(!key.empty() && places.size()==1) PlanTrip(places.front());
    if(places.empty()) m_Trip.notice=L"일치하는 주소가 없습니다. 도로명과 건물 번호를 확인하세요.";
    else ChangeMapPage(0);
    ++m_BagRevision;
}

void PrototypeWorld::ShowTransitMap(MapZoom zoom)
{
    if(!TransitOpen()) return;
    auto& m=m_StreetMap;
    m.choosing=true;
    constexpr int w=StreetMap::Width,h=StreetMap::Height;
    const float overview=(h/2-6.f)/(2*kWorldExtent);
    const auto& dest=m_Trip.destination;
    const bool selected=!dest.name.empty();
    if(zoom==MapZoom::Nearby || zoom==MapZoom::Fit) {
        m.x=m_PlayerX;m.y=m_PlayerY;m.tileScale=3.f;
        if(zoom==MapZoom::Fit && selected) {
            m.x=(dest.x+m.x)*.5f;m.y=(dest.y+m.y)*.5f;
            float span=48.f;
            auto include=[&](float x,float y) {
                x-=m.x;y-=m.y;
                span=fmaxf(span,fmaxf(fabsf(x+y),fabsf(x-y)*h/w));
            };
            include(dest.x,dest.y);
            if(dest.site>=0) {
                const auto site=GetWorkSite(dest.site);
                include(float(site.x),float(site.y));
            }
            for(const auto& p:m_TripRoute) include(float(p[0]),float(p[1]));
            m.tileScale=(h/2-25.f)/span;
        }
    } else if(zoom==MapZoom::World) {
        m.x=m.y=0.f;m.tileScale=overview;
    } else if(zoom==MapZoom::In || zoom==MapZoom::Out) {
        if(selected) {m.x=dest.x;m.y=dest.y;}
        m.tileScale=fmaxf(overview,fminf(16.f,m.tileScale*(zoom==MapZoom::In?2.f:.5f)));
        if(m.tileScale==overview) m.x=m.y=0.f;
    }
    DrawMapRaster(m.pixels,w,h,m.x,m.y,m.tileScale);
    auto mark=[&](float x,float y,unsigned color,int radius) {
        x-=m.x;y-=m.y;
        const int cx=w/2+int(std::lround((x-y)*m.tileScale)),cy=h/2-int(std::lround((x+y)*m.tileScale));
        for(int v=cy-radius;v<=cy+radius;++v) for(int u=cx-radius;u<=cx+radius;++u) {
            if(u>=0 && v>=0 && u<w && v<h && abs(u-cx)+abs(v-cy)<=radius)
                m.pixels[v*w+u]=color;
        }
    };
    DrawBuildingLayer(dest);
    for(const auto& p:m.records) if(p.site<0 && p.kind!=Shuttle) mark(p.x,p.y,0xded8ab,3);
    float x=m_PlayerX,y=m_PlayerY;
    const int samples=int(std::ceil(m.tileScale));
    for(auto it=m_TripRoute.rbegin();it!=m_TripRoute.rend();++it) {
        for(int i=0;i<samples;++i)
            mark(x+((*it)[0]-x)*i/samples,y+((*it)[1]-y)*i/samples,0x6df1cf,2);
        x=float((*it)[0]);y=float((*it)[1]);
    }
    if(!m_TripRoute.empty()) {
        const int dots=int(std::hypot(dest.x-x,dest.y-y)*m.tileScale*.20f);
        for(int k=1;k<dots;++k)
            mark(x+(dest.x-x)*k/dots,y+(dest.y-y)*k/dots,0xffcb76,1);
        mark(x,y,0x13272a,7);
        mark(x,y,0xffffff,5);
    }
    mark(m_PlayerX,m_PlayerY,0x10252a,9);mark(m_PlayerX,m_PlayerY,0x6df1cf,7);
    if(selected && dest.site>=0) {
        mark(dest.x,dest.y,0x142329,5);
        mark(dest.x,dest.y,0xffb654,3);
    }
    DrawMapPin(dest);
    ++m_BagRevision;
}

void PrototypeWorld::ClearTransitPin()
{
    if(!TransitOpen()) return;
    m_Trip={};m_TripRoute.clear();
    m_Destination={};m_MapDirty=true;
    ShowTransitMap(MapZoom::Refresh);
}

void PrototypeWorld::SelectMapPoint(float u,float v)
{
    if(!MapCanvasOpen() || u<0 || u>=1 || v<0 || v>=1) return;
    const auto& m=m_StreetMap;
    const int col=int(u*StreetMap::Width),row=int(v*StreetMap::Height);
    const float right=(col-StreetMap::Width/2)*.5f/m.tileScale;
    const float up=(StreetMap::Height/2-row)*.5f/m.tileScale;
    const float x=std::round(m.x+up+right),y=std::round(m.y+up-right);
    if(fabsf(x)>=kWorldExtent || fabsf(y)>=kWorldExtent) {
        if(TransitOpen()) {
            m_Trip={};m_TripRoute.clear();m_Trip.notice=L"지도 안쪽에서 목적지를 선택하세요.";
            ShowTransitMap(MapZoom::Refresh);
        }
        return;
    }
    MapPlace p{x,y,WorldContent::TilesToMetres(std::hypot(x-m_PlayerX,y-m_PlayerY)),
               L"지도 지정 지점",std::to_wstring(int(x))+L"  /  "+std::to_wstring(int(y)),Landmark};
    if(!m.buildingAt.empty()) {
        const int site=m.buildingAt[row*StreetMap::Width+col];
        if(site>=0) p=BuildingPin(site);
    }
    if(!TransitOpen()) {
        m_Destination=p;m_MapDirty=true;DismissDialogue();return;
    }
    PlanTrip(p);
    if(m_Trip.ready) m_Sounds.emit(GameSound::Cue::Route);
    ShowTransitMap(MapZoom::Refresh);
}

void PrototypeWorld::SelectTransit(int row)
{
    const int i=m_StreetMap.first+row;
    if(!TransitOpen() || row<0 || row>=StreetMap::Rows || i>=int(m_StreetMap.places.size())) return;
    PlanTrip(m_StreetMap.places[i]);
    if(m_Trip.ready) m_Sounds.emit(GameSound::Cue::Route);
    if(m_StreetMap.choosing) ShowTransitMap(MapZoom::Fit);
}

void PrototypeWorld::PlanTrip(const MapPlace& place)
{
    m_Trip={};m_Trip.destination=place;m_TripRoute.clear();
    const auto& car=m_Cars[m_Boarding];
    const WalkTile site{{int(std::lround(place.x)),int(std::lround(place.y))}};
    WalkTile stop;
    if(!ParkingNear(site,m_Boarding,stop,true)) m_Trip.notice=L"목적지 근처에 정차할 도로가 없습니다.";
    else if(stop==car.tile) m_Trip.notice=L"이미 가장 가까운 정차 지점에 있습니다.";
    else {
        m_TripRoute=DriveRoute(m_Boarding,stop,int(MaxChargeRange/4),false,nullptr,RouteMode::Shortest);
        m_Trip.metres=int(m_TripRoute.size())*4;
        m_Trip.walk=int(std::ceil(WorldContent::TilesToMetres(std::hypot(float(stop[0]-site[0]),float(stop[1]-site[1])))));
        if(m_TripRoute.empty()) m_Trip.notice=L"통행 가능한 도로가 없습니다. 다른 주소를 선택하세요.";
        else if(m_Trip.metres>TransitRange()) m_Trip.notice=L"주행 거리가 부족합니다. 에너지 셀로 충전하세요.";
        else m_Trip.ready=true;
    }
    ++m_BagRevision;
}

void PrototypeWorld::ChargeTransit()
{
    if(!TransitOpen() || !CanBoard(m_Boarding)) return;
    auto& car=m_Cars[m_Boarding];
    if(!CellsInBag()) m_Trip.notice=L"에너지 셀 필요 · 교통 터미널, 생활용품점, 전력시설에서 획득";
    else if(car.rangeMetres+CellRange>MaxChargeRange) m_Trip.notice=L"셀 1개를 충전할 여유 용량이 없습니다.";
    else {
        --m_Resources[ItemArt::Cell];++m_Resources[ItemArt::EmptyCell];
        car.rangeMetres+=CellRange;
        m_Sounds.emit(GameSound::Cue::Battery);
        const auto target=m_Trip.destination;
        if(target.name.empty()) m_Trip.notice=L"충전 완료  ·  주행 가능 거리 +4 km";
        else {
            PlanTrip(target);
            if(m_StreetMap.choosing) ShowTransitMap(MapZoom::Refresh);
        }
    }
    ++m_BagRevision;
}

void PrototypeWorld::DepartTransit()
{
    if(!TransitOpen() || !CanBoard(m_Boarding) || !m_Trip.ready || m_TripRoute.empty()) return;
    const int i=m_Boarding;
    const auto target=m_Trip.destination;
    PlanTrip(target);
    if(!m_Trip.ready) return;
    auto& car=m_Cars[i];
    car.route=std::move(m_TripRoute);
    car.passenger=PlayerPassenger;
    car.destination={{int(std::lround(target.x)),int(std::lround(target.y))}};
    car.stopping=false;car.clearanceDelay=0;car.oppositeStop=false;
    BeginCameraBlend();
    m_Sounds.emit(GameSound::Cue::Depart);
    m_LastSignalBeat=-1;m_NextPedestrianCue=0.f;
    m_Destination=target;m_Riding=i;m_MapDirty=true;
    m_PlayerX=car.X();m_PlayerY=car.Y();m_PlayerVelocity={};
    DismissDialogue();
}

void PrototypeWorld::StopTransit()
{
    if(!Riding()) return;
    auto& car=m_Cars[m_Riding];
    if(car.progress==0.f && (TrafficAt(car.tile)&Curb)) {ReleaseCar(m_Riding,false);return;}
    car.stopping=true;
    // Keep following the legal route until a parallel curb is available.
    for(size_t step=car.route.size();step>0;--step) {
        if(!(TrafficAt(car.route[step-1])&Curb)) continue;
        car.route.erase(car.route.begin(),car.route.begin()+step-1);
        break;
    }
}

void PrototypeWorld::TryResidentRide(int id)
{
    auto& n=m_Residents[id];
    if(n.workRoute.size()<16 || n.nextRideCheck>m_WorldSeconds || n.interior.model>=0 || n.usesBuildingSurface ||
       n.jobSite>=0 || n.threatWait>0.f || n.machineRecovery>0.f || n.car>=0 ||
       (n.rest!=ResidentRest::Awake && n.rest!=ResidentRest::Returning) ||
       id==m_HomeVisitor.resident || id==m_ConversingResident) return;
    n.nextRideCheck=m_WorldSeconds+.8f;
    const auto dest=n.workRoute.front();
    // A detour to the crossing can make a short walk look like a long trip.
    if(std::hypot(n.worldX-dest[0],n.worldY-dest[1])<12.f) return;
    for(int i=0;i<int(m_Cars.size());++i) {
        auto& car=m_Cars[i];
        if(i==m_Boarding || car.passenger!=EmptyCar) continue;
        const float dx=n.worldX-car.X(),dy=n.worldY-car.Y();
        if(dx*dx+dy*dy>.49f) {
            // Board from the pavement immediately beside the curb-side door.
            if(dx*dx+dy*dy>2.f || dx*car.direction[1]-dy*car.direction[0]<.7f) continue;
            bool clear=true;
            for(int j=1;j<10 && clear;++j) clear=CanWalk(car.X()+dx*j*.1f,car.Y()+dy*j*.1f);
            if(!clear) continue;
        }
        WalkTile stop;
        if(!ParkingNear(dest,i,stop,true) || std::hypot(float(stop[0]-dest[0]),float(stop[1]-dest[1]))>8.f) continue;
        auto path=DriveRoute(i,stop,(std::min)(int(MaxChargeRange/4),int(n.workRoute.size()*2)),false,nullptr,RouteMode::Shortest);
        if(path.empty()) continue;
        const int needed=(std::max)(0,int(std::ceil((path.size()*4.f-car.rangeMetres)/CellRange)));
        if(needed>n.belongings[ItemArt::Cell] || car.rangeMetres+needed*CellRange>MaxChargeRange) continue;
        n.belongings[ItemArt::Cell]-=needed;
        car.rangeMetres+=needed*CellRange;
        if(m_Destination.kind==Shuttle && m_Destination.x==car.X() && m_Destination.y==car.Y())
            m_Destination={};
        car.clearanceDelay=0;car.oppositeStop=false;
        car.passenger=id;car.destination=dest;car.route=std::move(path);
        n.car=i;n.walking=n.running=false;n.stepDistance=0.f;
        n.worldX=n.goalX=car.X();n.worldY=n.goalY=car.Y();
        m_MapDirty=true;
        return;
    }
}

void PrototypeWorld::AlignParkedCar(int index)
{
    auto& car=m_Cars[index];
    if(car.passenger!=EmptyCar) return;
    if(!(TrafficAt(car.tile)&Curb)) {
        WalkTile stop;
        if(!ParkingNear(car.tile,index,stop)) return;
        car.tile=stop;
    }
    car.direction=LaneHeading(car.tile);
}

// Interpolate a shared tangent at each road-cell boundary. The discrete
// route remains authoritative for occupancy, charge and saved journeys.
// Fillet grid corners at their tangent points. Two consecutive left bends
// share half the connecting run, forming a semicircle for a U-turn.
float PrototypeWorld::TransitCurves(const PublicCar& c,CarPose* pose) const
{
    const int count=int(c.route.size());
    auto point=[&](int n) {
        if(n>0) return c.route[count-n];
        auto p=c.tile;
        for(int j=0;j<-n;++j) {
            const auto h=j?c.history[j]:c.incoming;
            p[0]-=h[0];p[1]-=h[1];
        }
        return p;
    };
    auto heading=[&](int n)->WalkTile {
        if(n<0) return n==-1?c.incoming:c.history[-1-n];
        if(n>=count) return {};
        const auto p=point(n),q=point(n+1);
        return {{q[0]-p[0],q[1]-p[1]}};
    };
    auto lateral=[&](int n) {
        const auto a=point(n),b=point(n+1);
        return (TrafficAt(a)&TrafficAt(b)&Flow) && LaneHeading(a)!=heading(n);
    };
    float cap=TransitSpeed;
    // Blend a discrete lateral route step into the adjacent straight runs.
    // Both the body yaw and the wheel angle follow the same S curve.
    for(int i=-5;i<=(std::min)(count-1,pose?4:12);++i) {
        if(heading(i)==WalkTile{} || !lateral(i)) continue;
        const auto p=point(i),h=LaneHeading(p),side=heading(i);
        auto room=[&](int dir) {
            int n=0;
            // Reserve half the run for a neighbouring manoeuvre. Keep
            // the geometry fixed while braking so the car cannot jump.
            while(n<8 && heading(i+dir*(n+1))==h) ++n;
            float extent=heading(i+dir*(n+1))==WalkTile{}?fminf(4.f,float(n)):n*.5f;
            // End on the last clear cell centre, leaving 2 m to the boundary.
            const int clear=MergeClearance(p,point(i+1),dir);
            return fminf(extent,fmaxf(0.f,float(clear)));
        };
        const float lead=room(-1),trail=room(1),span=lead+trail;
        const float t=c.progress-i+lead;
        // The generic corner spline must not start a lateral drift before
        // this window or continue one after the vehicle has aligned.
        if(pose && (i==1 || i==-1) && (t<0 || t>span+1)) {
            pose->x=c.X();pose->y=c.Y();
            pose->dx=float(h[0]);pose->dy=float(h[1]);
        }
        if(span<=0 || t>span+1) continue;
        if(!pose) {
            // Longer merges permit higher speed at lower peak curvature.
            const float target=fminf(TransitSpeed,6.f+span*2.f);
            cap=fminf(cap,sqrtf(target*target+84.f*fmaxf(0,-t)));
            continue;
        }
        if(t<0) continue;
        const float u=t/(span+1),v=1-u;
        const float offset=u*u*u*(10-15*u+6*u*u);
        const float slope=30*u*u*v*v/span;
        const float norm=1.f/sqrtf(1+slope*slope);
        const float forward=span*u-lead;
        pose->x=p[0]+forward*h[0]+offset*side[0];
        pose->y=p[1]+forward*h[1]+offset*side[1];
        pose->dx=(h[0]+slope*side[0])*norm;
        pose->dy=(h[1]+slope*side[1])*norm;
        const float curvature=60*u*v*(1-2*u)*norm*norm*norm/(4*span*span);
        pose->steering=(h[0]*side[1]-h[1]*side[0])*atanf(2.21f*curvature);
        return cap;
    }
    const int end=(std::min)(count-1,pose?3:12);
    for(int i=-2;i<=end;++i) {
        const auto a=heading(i-1),b=heading(i);
        const int sign=a[0]*b[1]-a[1]*b[0];
        if(!sign || lateral(i-1) || lateral(i)) continue;
        float radius=sign>0?2.5f:1.25f;
        int hairpin=0;
        for(int side:{-1,1}) {
            const auto run=side<0?a:b;
            int length=1;
            while(length<5 && heading(i+(side<0?-length-1:length))==run) ++length;
            const auto next=heading(i+(side<0?-length-1:length));
            const auto other=side<0?b:a;
            const bool reverse=next[0]==-other[0] && next[1]==-other[1];
            if(reverse && length<=4 && sign>0) hairpin=side;
            radius=fminf(radius,next==WalkTile{}?float(length):length*.5f);
        }
        const float t=c.progress-i;
        if(pose && fabsf(t)>radius && fabsf(t)<1.f) {
            const auto d=heading(0);
            pose->x=c.X();pose->y=c.Y();pose->dx=float(d[0]);pose->dy=float(d[1]);
        }
        if(t>radius) continue;
        if(!pose) {
            // Route distance spans two radii per quarter circle.
            const float target=hairpin?fminf(8.f,5.f*sqrtf(radius)):
                fminf(sign>0?14.8f:10.5f,9.5f*sqrtf(radius));
            const float metres=4.f*fmaxf(0.f,-t-radius);
            cap=fminf(cap,sqrtf(target*target+21.f*metres));
            continue;
        }
        if(t < -radius) continue;
        const float angle=.785398163f*(1.f+t/radius);
        const float sn=sinf(angle),cs=cosf(angle);
        const auto p=point(i);
        pose->x=p[0]+radius*((sn-1)*a[0]+(1-cs)*b[0]);
        pose->y=p[1]+radius*((sn-1)*a[1]+(1-cs)*b[1]);
        pose->dx=cs*a[0]+sn*b[0];pose->dy=cs*a[1]+sn*b[1];
        const float blend=fminf(1.f,(radius+(hairpin?hairpin*t:-fabsf(t)))*4.f);
        pose->steering=sign*blend*fminf(.66f,atanf(2.21f/(4.f*radius)));
        break;
    }
    return cap;
}

PrototypeWorld::CarPose PrototypeWorld::TransitPose(const PublicCar& c) const
{
    if(c.route.empty()) return {c.X(),c.Y(),float(c.direction[0]),float(c.direction[1])};
    const auto q=c.route.back();
    const WalkTile d{{q[0]-c.tile[0],q[1]-c.tile[1]}};
    const WalkTile before=c.incoming==WalkTile{}?d:c.incoming;
    WalkTile after=d;
    if(c.route.size()>1) {
        const auto n=c.route[c.route.size()-2];
        after={{n[0]-q[0],n[1]-q[1]}};
    }
    const float t=c.progress,u=1.f-t;
    CarPose pose{};
    auto axis=[&](int i,float& position) {
        const float a=float(before[i]-d[i]),b=float(after[i]-d[i]);
        // Uniform cubic B-spline. Nonnegative tangent weights prevent
        // the nose from swinging away from a turn on approach.
        position=c.tile[i]+t*d[i]+(t*t*t*b-u*u*u*a)/6.f;
    };
    axis(0,pose.x);axis(1,pose.y);
    // Parallel lanes share their longitudinal heading across lateral steps.
    auto forward=[&](WalkTile p,WalkTile next,WalkTile delta) {
        return (TrafficAt(p)&Flow) && (TrafficAt(next)&Flow) &&
            LaneHeading(p)==LaneHeading(next)?LaneHeading(p):delta;
    };
    const auto direction=forward(c.tile,q,d);
    const auto prev=c.incoming==WalkTile{}?direction:
        forward({{c.tile[0]-before[0],c.tile[1]-before[1]}},c.tile,before);
    const auto next=c.route.size()>1?forward(q,c.route[c.route.size()-2],after):direction;
    auto tangent=[&](int i) {
        return direction[i]+.5f*(u*u*(prev[i]-direction[i])+t*t*(next[i]-direction[i]));
    };
    pose.dx=tangent(0);pose.dy=tangent(1);
    const float length=std::hypot(pose.dx,pose.dy);
    if(length<.001f) {pose.dx=float(d[0]);pose.dy=float(d[1]);}
    else {pose.dx/=length;pose.dy/=length;}
    TransitCurves(c,&pose);
    return pose;
}

void PrototypeWorld::ReleaseCar(int index,bool arrived)
{
    auto& car=m_Cars[index];
    const int passenger=car.passenger;
    car.turnState=0;car.incoming={};car.history={};car.passenger=EmptyCar;car.route.clear();car.progress=0;car.stopping=false;
    car.speed=car.retry=car.blockedFor=car.clearanceDelay=0.f;
    car.yielding=car.waitingForCar=false;car.pace=TransitSpeed;
    AlignParkedCar(index);
    if(passenger==RelocatingCar) {m_MapDirty=true;return;}
    // The door opens towards a traversable side, never into a building.
    float x=car.X(),y=car.Y();
    const WalkTile curb{{car.tile[0]+car.direction[1],car.tile[1]-car.direction[0]}};
    bool sidewalk=!MotorRoad(curb);
    for(int j=1;j<=10 && sidewalk;++j)
        sidewalk=CanWalk(x+.1f*j*car.direction[1],y-.1f*j*car.direction[0]);
    if(sidewalk) {
        const float offset=passenger==PlayerPassenger?.62f:1.f;
        x+=offset*car.direction[1];y-=offset*car.direction[0];
    }
    else for(int sign:{1,-1}) {
        const float tx=x+.40f*sign*car.direction[1],ty=y-.40f*sign*car.direction[0];
        if(CanWalk(tx,ty)) {x=tx;y=ty;break;}
    }
    if(passenger==PlayerPassenger) {
        BeginCameraBlend();
        m_Sounds.emit(GameSound::Cue::ExitCar);
        if(arrived) m_Sounds.emit(GameSound::Cue::Arrive);
        m_Riding=-1;m_PlayerX=x;m_PlayerY=y;m_PlayerVelocity={};
        SetDialogue(arrived && car.oppositeStop?L"건너편에 도착했습니다. 횡단보도를 이용하세요.":arrived?L"도착했습니다. 입구까지 지도 안내를 따라가세요.":L"정차했습니다. 공공차에서 내렸습니다.");
    } else if(passenger>=0) {
        auto& n=m_Residents[passenger];
        n.car=-1;n.worldX=n.goalX=x;n.worldY=n.goalY=y;
        n.workRoute.clear();n.rethinkAt=0.f;n.nextRideCheck=m_WorldSeconds+12.f;
        if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[passenger])) actor->SetPosition(x,y);
    }
    m_MapDirty=true;
}

// Measure along the actual route, including the next turn. A pedestrian
// continuing along the pavement beyond a turn must not stop the car.
float PrototypeWorld::PedestrianDistance(const PublicCar& car) const
{
    float nearest=16.f;
    const float cx=car.X(),cy=car.Y();
    // Include the stopping distance and pedestrian buffer at cruise speed.
    constexpr int lookahead=13;
    const int count=(std::min)(lookahead,int(car.route.size()));
    auto consider=[&](float x,float y) {
        if(fabsf(x-cx)>lookahead+1 || fabsf(y-cy)>lookahead+1) return;
        auto from=car.tile;
        for(int k=0;k<count && k-car.progress<nearest;++k) {
            const auto to=car.route[car.route.size()-1-k];
            const int dx=to[0]-from[0],dy=to[1]-from[1];
            const float along=dx*(x-from[0])+dy*(y-from[1]);
            const float side=fabsf(dx*(y-from[1])-dy*(x-from[0]));
            const float distance=k+along-car.progress;
            // A passenger exits 0.40 tiles from the lane centre. Keep a
            // margin for floating-point error at large world coordinates.
            if(along>=0.f && along<=1.f && distance>.01f && distance<nearest &&
               side<.37f) nearest=distance;
            from=to;
        }
    };
    if(!Riding() && m_Interior.model<0 && !m_PlayerFloor) {
        consider(m_PlayerX,m_PlayerY);
        consider(m_PlayerX+.4f*m_PlayerVelocity.x,m_PlayerY+.4f*m_PlayerVelocity.y);
    }
    for(const auto& n:m_Residents) {
        if(n.car>=0 || !n.IsAutonomous() || n.interior.model>=0 ||
           fabsf(n.worldX-cx)>lookahead+2 || fabsf(n.worldY-cy)>lookahead+2) continue;
        consider(n.worldX,n.worldY);
        if(!n.walking) continue;
        const float x=n.goalX-n.worldX,y=n.goalY-n.worldY;
        const float scale=.55f/fmaxf(.55f,std::hypot(x,y));
        consider(n.worldX+x*scale,n.worldY+y*scale);
    }
    return nearest;
}

// Plan from a common snapshot. Only intersecting paths with overlapping
// arrival windows need an order. The hard cell lock remains authoritative.
void PrototypeWorld::CoordinateTransit()
{
    m_DrivingCars.clear();
    for(int i=0;i<int(m_Cars.size());++i) {
        auto& c=m_Cars[i];
        if(c.passenger==EmptyCar || c.route.empty()) continue;
        c.pace=TransitSpeed;
        m_DrivingCars.push_back(i);
    }
    auto tile=[](const PublicCar& c,int k) {
        return k?c.route[c.route.size()-k]:c.tile;
    };
    auto eta=[](const PublicCar& c,int k) {
        const float metres=WorldContent::TilesToMetres(fmaxf(0.f,k-c.progress));
        const float accelerate=fmaxf(0.f,(TransitSpeed*TransitSpeed-c.speed*c.speed)/(2*TransitAcceleration));
        if(metres<=accelerate) return (sqrtf(c.speed*c.speed+2*TransitAcceleration*metres)-c.speed)/TransitAcceleration;
        return (TransitSpeed-c.speed)/TransitAcceleration+(metres-accelerate)/TransitSpeed;
    };
    auto committed=[](const PublicCar& c,int k) {return k==0 || (k==1 && c.progress>0.f);};
    auto straight=[&](const PublicCar& c,int k) {
        if(k==0 || k>=int(c.route.size())) return true;
        const auto p=tile(c,k-1),q=tile(c,k),r=tile(c,k+1);
        return p[0]+r[0]==2*q[0] && p[1]+r[1]==2*q[1];
    };
    auto coordinate=[&](PublicCar& a,PublicCar& b,int ia,int ib) {
        const float ta=eta(a,ia),tb=eta(b,ib);
        const bool ownsA=committed(a,ia),ownsB=committed(b,ib);
        // A following car matches the leader instead of planning a detour
        // around a moving obstacle. Leave room for the leader to brake.
        if(ia==0 || ib==0) {
            auto& rear=ia? a:b;
            const auto& lead=ia? b:a;
            const int k=ia?ia:ib;
            const auto prev=tile(rear,k?k-1:0),next=tile(lead,1);
            const bool continues=k<int(rear.route.size())?tile(rear,k+1)==next:
                (next[0]+prev[0]==2*lead.tile[0] && next[1]+prev[1]==2*lead.tile[1]);
            if(k && continues) {
                const float gap=k-rear.progress+lead.progress;
                // Allow for the leader's occupied cell and the next simulation tick.
                // A fixed two-cell gap can reach the lock just before it is released.
                const float headway=1.65f+.1f*fmaxf(lead.speed,rear.speed);
                const float follow=lead.speed+4.f*(gap-headway);
                rear.pace=fminf(rear.pace,fmaxf(0.f,follow));
                return;
            }
        }
        if(fabsf(ta-tb)>1.15f && !ownsA && !ownsB) return;
        // A vehicle waiting for a walker should not claim a distant junction.
        if(!ownsA && !ownsB && a.yielding!=b.yielding) return;
        // Once a car has entered, its claim cannot be taken away mid-cell.
        // Otherwise prefer a clear junction exit, then ETA, straight traffic,
        // and finally stable car ID for a simultaneous arrival.
        const bool insideA=(TrafficAt(a.tile)&Junction)!=0,insideB=(TrafficAt(b.tile)&Junction)!=0;
        bool first=true;
        if(ownsA!=ownsB) first=ownsA;
        else if(insideA!=insideB) first=insideA;
        else if(fabsf(ta-tb)>.12f) first=ta<tb;
        else if(straight(a,ia)!=straight(b,ib)) first=straight(a,ia);
        else if(fabsf(a.blockedFor-b.blockedFor)>.5f) first=a.blockedFor>b.blockedFor;
        auto& rear=first?b:a;
        const int k=first?ib:ia;
        if(committed(rear,k)) return;
        const float clearIn=(first?ta:tb)+.85f;
        const float available=WorldContent::TilesToMetres(fmaxf(0.f,k-rear.progress-1.f));
        // Arrive just after the other vehicle clears instead of stopping
        // at a painted line. An immediate conflict holds the next cell.
        rear.pace=fminf(rear.pace,available/clearIn);
    };
    constexpr int horizon=13;
    for(size_t i=0;i<m_DrivingCars.size();++i) {
        auto& a=m_Cars[m_DrivingCars[i]];
        for(size_t j=i+1;j<m_DrivingCars.size();++j) {
            auto& b=m_Cars[m_DrivingCars[j]];
            if(abs(a.tile[0]-b.tile[0])+abs(a.tile[1]-b.tile[1])>2*horizon) continue;
            const int na=(std::min)(horizon,int(a.route.size())),nb=(std::min)(horizon,int(b.route.size()));
            int ia=-1,ib=-1;
            for(int u=0;u<=na;++u) for(int v=0;v<=nb;++v)
                if((ia<0 || u+v<ia+ib) && tile(a,u)==tile(b,v)) {ia=u;ib=v;}
            if(ia>=0) coordinate(a,b,ia,ib);
        }
    }
}

void PrototypeWorld::UpdateTransit(float dt)
{
    ClearTransitLanes(dt);
    CoordinateTransit();
    for(int i:m_DrivingCars) {
        auto& car=m_Cars[i];
        float time=dt;
        car.yielding=car.waitingForCar=false;
        car.retry=fmaxf(0.f,car.retry-dt);
        while(time>0.f && !car.route.empty()) {
            // Revalidate before entering the final cell, including a trip
            // restored halfway through its last step from an older save.
            if(car.route.size()==1 && !(TrafficAt(car.route.back())&Curb) && car.progress>0.f) {
                const auto last=car.route.back();
                const int range=int(car.rangeMetres/4.f-(1.f-car.progress)+.001f);
                auto path=DriveRoute(i,last,range,true,&last);
                if(path.empty()) {car.speed=0;car.waitingForCar=true;break;}
                path.push_back(last);
                car.route=std::move(path);
            }
            if(car.progress==0.f && car.stopping) {
                if(TrafficAt(car.tile)&Curb) {car.route.clear();break;}
                // The selected destination may be several kilometres away on an inner lane.
                // Search outward for a closer reachable shoulder, bounded by remaining charge.
                if(car.route.size()>1) {
                    auto shortStop=DriveRoute(i,car.tile,(std::min)(32,int(car.route.size())-1),true);
                    if(!shortStop.empty()) car.route=std::move(shortStop);
                }
            }
            const auto next=car.route.back();
            if(car.progress==0.f) {
                const int blocker=BlockingCar(next,i);
                if(blocker>=0 && m_Cars[blocker].passenger!=EmptyCar &&
                   (car.blockedFor<2.f || m_Cars[blocker].yielding || m_Cars[blocker].speed>0.f)) {
                    car.speed=0.f;car.waitingForCar=true;break;
                }
                // Old saves may still contain a turn planned without lane rules.
                bool legal=true;
                if((TrafficAt(car.tile)&Flow) && !(TrafficAt(next)&Flow)) {
                    int state=0;
                    auto prev=car.tile;
                    for(auto it=car.route.rbegin();it!=car.route.rend();++it) {
                        state=TurnState(prev,*it,state);
                        if(state<=0) {legal=state==0;break;}
                        prev=*it;
                    }
                }
                if(blocker>=0 || !legal || !TrafficStep(car.tile,next) || !(TrafficAt(car.route.front())&Curb)) {
                    if(car.retry>0.f) {car.speed=0.f;break;}
                    car.retry=.65f;
                    if(blocker>=0 && m_Cars[blocker].passenger==EmptyCar && RelocateParkedCar(blocker)) {
                        car.waitingForCar=true;car.retry=0;car.speed=0;break;
                    }
                    if(!car.stopping && car.passenger!=RelocatingCar && OppositeDropOff(i)) continue;
                    auto stop=car.route.front();
                    if((CarAt(stop,i) || !(TrafficAt(stop)&Curb)) &&
                       !ParkingNear(car.stopping?car.tile:car.destination,i,stop)) break;
                    if(stop==car.tile) {car.route.clear();break;}
                    auto path=DriveRoute(i,stop,int(car.rangeMetres/4.f));
                    if(path.empty()) {
                        if((TrafficAt(car.tile)&Curb) && (car.passenger!=PlayerPassenger || car.stopping)) {
                            car.stopping=true;car.route.clear();break;
                        }
                        path=DriveRoute(i,car.tile,(std::min)(48,int(car.rangeMetres/4.f)),true);
                        if(path.empty()) break;
                        car.stopping=true;
                    }
                    car.route=std::move(path);car.retry=0.f;car.pace=TransitSpeed;continue;
                }
                car.retry=0.f;
                car.direction={{next[0]-car.tile[0],next[1]-car.tile[1]}};
            }
            // Keep cruise speed across empty junctions and lane changes.
            const float remaining=WorldContent::TilesToMetres(float(car.route.size())-car.progress);
            float cap=fminf(TransitCurves(car,nullptr),sqrtf(4.f+18.f*remaining));
            const float pedestrian=PedestrianDistance(car);
            if(i==m_Riding && pedestrian<=1.25f+car.speed*car.speed/48.f &&
               m_WorldSeconds>=m_NextPedestrianCue) {
                m_Sounds.emit(GameSound::Cue::Pedestrian);
                m_NextPedestrianCue=m_WorldSeconds+3.f;
            }
            if(pedestrian<=1.25f) {car.speed=0.f;car.yielding=true;break;}
            cap=fminf(cap,sqrtf(48.f*(pedestrian-1.25f)));
            if(car.pace<=.01f) {car.speed=0.f;car.waitingForCar=true;break;}
            cap=fminf(cap,car.pace);
            car.speed=fminf(cap,car.speed+time*TransitAcceleration);
            const float budget=WorldContent::MetresToTiles(car.speed*time);
            const float segment=1.f-car.progress;
            const float step=(std::min)(budget,segment);
            // Cell boundaries have integral metre readings. Anchor there so
            // the range does not drift with frame rate on long trips.
            const float startRange=std::round(car.rangeMetres+WorldContent::TilesToMetres(car.progress));
            const auto before=TransitPose(car);
            car.progress=step==segment?1.f:car.progress+step;
            const auto after=TransitPose(car);
            const float travel=std::hypot(after.x-before.x,after.y-before.y);
            car.wheelAngle=fmodf(car.wheelAngle+WorldContent::TilesToMetres(travel)/SupplyMesh::CarWheelRadius,6.28318531f);
            car.rangeMetres=fmaxf(0.f,startRange-WorldContent::TilesToMetres(car.progress));
            time-=WorldContent::TilesToMetres(step)/car.speed;
            if(step<segment) break;
            car.turnState=(std::max)(0,TurnState(car.tile,next,car.turnState));
            std::copy_backward(car.history.begin(),car.history.end()-1,car.history.end());
            car.history[0]=car.direction;
            car.incoming=car.direction;car.tile=next;car.route.pop_back();car.progress=0.f;
        }
        car.blockedFor=car.waitingForCar?car.blockedFor+dt:0.f;
        if(car.retry>0.f) car.speed=0.f;
        if(car.passenger==PlayerPassenger) {
            const int beat=int(m_WorldSeconds/.66f);
            if(!car.route.empty() && beat!=m_LastSignalBeat && fmodf(m_WorldSeconds,.66f)<.36f && TransitSignal(car)) {
                m_Sounds.emit(GameSound::Cue::Indicator);
                m_LastSignalBeat=beat;
            }
            m_PlayerX=car.X();m_PlayerY=car.Y();
        } else if(car.passenger>=0) {
            auto& n=m_Residents[car.passenger];
            n.worldX=n.goalX=car.X();n.worldY=n.goalY=car.Y();
            if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[car.passenger])) actor->SetPosition(n.worldX,n.worldY);
        }
        if(car.route.empty()) ReleaseCar(i,!car.stopping);
    }
}
