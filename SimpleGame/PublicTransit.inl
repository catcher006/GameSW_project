// Public cars share world state. Road cells are four metres wide.
// Only derive the road graph from the generated world, never from the map UI.
#include <unordered_map>

namespace {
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

bool PrototypeWorld::MotorRoad(WalkTile p) const
{
    if(p[0]<=-kWorldExtent || p[0]>=kWorldExtent || p[1]<=-kWorldExtent || p[1]>=kWorldExtent) return false;
    const int cell=(p[1]+kWorldExtent)*kWorldSide+p[0]+kWorldExtent;
    return (m_Terrain[cell]==Terrain::Bridge || (m_Terrain[cell]==Terrain::Road && m_RoadClasses[cell])) &&
           !m_BuildingFootprints[cell] && !m_FacilityFootprints[cell] && CanWalk(float(p[0]),float(p[1]));
}

bool PrototypeWorld::CarAt(WalkTile p,int except) const
{
    return BlockingCar(p,except)>=0;
}

int PrototypeWorld::BlockingCar(WalkTile p,int except) const
{
    for(int i=0;i<int(m_Cars.size());++i) if(i!=except) {
        const auto& car=m_Cars[i];
        if(car.tile==p || (car.progress>0.f && car.route.back()==p)) return i;
    }
    return -1;
}

bool PrototypeWorld::ParkingNear(WalkTile site,int except,WalkTile& stop) const
{
    int best=100000;
    for(int ring=0;ring<=32 && ring*ring<=best;++ring) {
        for(int y=-ring;y<=ring;++y) for(int x=-ring;x<=ring;++x) {
            if(abs(x)!=ring && abs(y)!=ring) continue;
            const WalkTile p{{site[0]+x,site[1]+y}};
            const int d=x*x+y*y;
            if(d>=best || !(TrafficAt(p)&Curb) || CarAt(p,except)) continue;
            // A second passenger must not claim an incoming car's last
            // reachable parking space before it gets there.
            bool reserved=false;
            for(int i=0;i<int(m_Cars.size());++i)
                if(i!=except && std::find(m_Cars[i].route.begin(),m_Cars[i].route.end(),p)!=m_Cars[i].route.end()) {
                    reserved=true;break;
                }
            if(reserved) continue;
            stop=p;best=d;
        }
    }
    return best<100000;
}

int PrototypeWorld::TrafficAt(WalkTile p) const
{
    if(p[0]<=-kWorldExtent || p[0]>=kWorldExtent || p[1]<=-kWorldExtent || p[1]>=kWorldExtent) return 0;
    return m_Traffic[(p[1]+kWorldExtent)*kWorldSide+p[0]+kWorldExtent];
}

void PrototypeWorld::BuildTraffic()
{
    m_Traffic.assign(m_RoadClasses.size(),0);
    auto cell=[](int x,int y){return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    // The camera projects +X to the upper right and +Y to the upper left.
    // The right-hand carriageway is south of the X axis, east of the Y axis.
    for(const auto& r:m_RoadPaintSegments) {
        const float mid=r.alongX?r.y:r.x;
        for(int k=int(std::ceil(mid-r.halfWidth+.01f));k<=mid+r.halfWidth-.01f;++k) {
            const int x=r.alongX?int(std::lround(r.x)):k,y=r.alongX?k:int(std::lround(r.y));
            if(!MotorRoad({{x,y}})) continue;
            const int at=cell(x,y);
            auto& flags=m_Traffic[at];
            const int flow=k==mid?Divider:r.alongX?(k<mid?East:West):(k>mid?North:South);
            if(m_JunctionTiles[at] || (flags && (flags&(Flow|Divider))!=flow)) {flags=Junction;continue;}
            flags=static_cast<unsigned char>(flow);
            if(r.crossingDirection) flags|=Crossing;
            else if(!r.nearJunction && !r.bridgeDeck && !r.bridgeApproach && !m_RailTiles[at] &&
                    fabsf(k-mid)+.51f>=r.halfWidth && GetTerrain(x,y)==Terrain::Road)
                flags|=Curb;
        }
    }
    for(int i=0;i<int(m_Traffic.size());++i) {
        if(m_JunctionTiles[i]) m_Traffic[i]=Junction;
        else if(m_CrosswalkTiles[i]) m_Traffic[i]|=Crossing;
    }
    // No parking at corners or within two road cells of a zebra crossing.
    for(int i=0;i<int(m_Traffic.size());++i) if(m_Traffic[i]&Curb) {
        const int stride=m_Traffic[i]&(East|West)?1:kWorldSide;
        for(int offset:{-2,-1,1,2}) {
            const int n=i+stride*offset;
            if(n<0 || n>=int(m_Traffic.size()) || (m_Traffic[n]&(Crossing|Junction)) ||
               (m_Traffic[n]&Flow)!=(m_Traffic[i]&Flow)) {m_Traffic[i]&=~Curb;break;}
        }
    }
}

PrototypeWorld::WalkTile PrototypeWorld::LaneHeading(WalkTile p) const
{
    switch(TrafficAt(p)&Flow) {
        case East:return {{1,0}};
        case West:return {{-1,0}};
        case North:return {{0,1}};
        default:return {{0,-1}};
    }
}

bool PrototypeWorld::TrafficStep(WalkTile from,WalkTile to) const
{
    const int a=TrafficAt(from),b=TrafficAt(to);
    if(b&Divider) return false;
    const int dir=to[0]>from[0]?East:to[0]<from[0]?West:to[1]>from[1]?North:South;
    if((!(a&Flow) || (a&dir)) && (!(b&Flow) || (b&dir))) return true;
    // A lateral move is only possible between two lanes of the same carriageway.
    return (a&b&Flow) && !(a&dir) && !((a|b)&Crossing) &&
           (dir&(East|West)?(a&(North|South)):(a&(East|West)));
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
    park(PlayerHome());
    park(m_LocalWorkshop);
    for(int i=0;i<int(m_Facilities.size());++i)
        if(m_Facilities[i].type==TypeId(WorldContent::FacilityType::TransitTerminal)) park(i);
    for(size_t i=0;i<m_Residents.size();i+=2) park(m_Residents[i].home);
}

std::vector<PrototypeWorld::WalkTile> PrototypeWorld::DriveRoute(int index,WalkTile goal,int limit,bool nearestCurb) const
{
    const auto start=m_Cars[index].tile;
    if(limit<=0 || (!nearestCurb && (start==goal || !MotorRoad(goal)))) return {};
    auto cell=[](WalkTile p){return (p[1]+kWorldExtent)*kWorldSide+p[0]+kWorldExtent;};
    auto point=[](int n){return WalkTile{{n%kWorldSide-kWorldExtent,n/kWorldSide-kWorldExtent}};};
    auto distance=[&](WalkTile p){return nearestCurb?0:abs(goal[0]-p[0])+abs(goal[1]-p[1]);};
    if(distance(start)>limit) return {};
    // Shortest orthogonal path. Prefer advancing along a street when costs tie.
    struct Step {int from,travel;};
    std::unordered_map<int,Step> visited;
    visited.reserve(512);
    for(int i=0;i<int(m_Cars.size());++i) if(i!=index) {
        const auto& other=m_Cars[i];
        // Moving traffic will have cleared distant cells by the time we get there.
        if(other.passenger!=EmptyCar && abs(other.tile[0]-start[0])+abs(other.tile[1]-start[1])>2) continue;
        visited[cell(other.tile)]={-1,0};
        if(other.progress>0.f) visited[cell(other.route.back())]={-1,0};
    }
    using Node=std::tuple<int,int,int>;
    std::priority_queue<Node> open;
    const int origin=cell(start),end=cell(goal);
    open.emplace(-distance(start),0,origin);
    visited[origin]={-1,0};
    while(!open.empty()) {
        const auto current=open.top();open.pop();
        const int at=std::get<2>(current),cost=std::get<1>(current);
        if(nearestCurb?(at!=origin && (TrafficAt(point(at))&Curb)):at==end) {
            std::vector<WalkTile> route;
            for(int i=at;i!=origin;i=visited.at(i).from) route.push_back(point(i));
            return route;
        }
        if(visited.at(at).travel!=cost) continue;
        const auto here=point(at);
        for(int offset:{1,-1,kWorldSide,-kWorldSide}) {
            const int next=at+offset;
            const auto p=point(next);
            const int estimate=cost+1+distance(p);
            const auto old=visited.find(next);
            if(estimate>limit || (old!=visited.end() && old->second.travel<=cost+1) || !MotorRoad(p) || !TrafficStep(here,p)) continue;
            visited[next]={at,cost+1};
            open.emplace(-estimate,cost+1,next);
        }
    }
    return {};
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
    return i>=0?int(m_Cars[i].fuel):0;
}

int PrototypeWorld::FuelInBag() const
{
    return CanUseBackpack()?m_Resources[ItemArt::Fuel]:0;
}

void PrototypeWorld::BoardCar(int i)
{
    if(!CanBoard(i)) return;
    DismissDialogue();
    OpenStreetMap();
    if(!m_MapOpen) return;
    m_Boarding=i;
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
    if(m.tileScale<1.f)
        for(const auto& r:m_RoadPaintSegments) mark(r.x,r.y,0x677f80,0);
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
    ShowTransitMap(MapZoom::Refresh);
}

void PrototypeWorld::SelectTransit(int row)
{
    const int i=m_StreetMap.first+row;
    if(!TransitOpen() || row<0 || row>=StreetMap::Rows || i>=int(m_StreetMap.places.size())) return;
    PlanTrip(m_StreetMap.places[i]);
    if(m_StreetMap.choosing) ShowTransitMap(MapZoom::Fit);
}

void PrototypeWorld::PlanTrip(const MapPlace& place)
{
    m_Trip={};m_Trip.destination=place;m_TripRoute.clear();
    const auto& car=m_Cars[m_Boarding];
    const WalkTile site{{int(std::lround(place.x)),int(std::lround(place.y))}};
    WalkTile stop;
    if(!ParkingNear(site,m_Boarding,stop)) m_Trip.notice=L"목적지 근처에 정차할 도로가 없습니다.";
    else if(stop==car.tile) m_Trip.notice=L"이미 가장 가까운 정차 지점에 있습니다.";
    else {
        m_TripRoute=DriveRoute(m_Boarding,stop,int(TankRange/4));
        m_Trip.metres=int(m_TripRoute.size())*4;
        m_Trip.walk=int(std::ceil(WorldContent::TilesToMetres(std::hypot(float(stop[0]-site[0]),float(stop[1]-site[1])))));
        if(m_TripRoute.empty()) m_Trip.notice=L"통행 가능한 도로가 없습니다. 다른 주소를 선택하세요.";
        else if(m_Trip.metres>TransitRange()) m_Trip.notice=L"연료가 부족합니다. 주유 후 출발하세요.";
        else m_Trip.ready=true;
    }
    ++m_BagRevision;
}

void PrototypeWorld::RefuelTransit()
{
    if(!TransitOpen() || !CanBoard(m_Boarding)) return;
    auto& car=m_Cars[m_Boarding];
    if(!FuelInBag()) m_Trip.notice=L"배낭에 연료가 없습니다.";
    else if(car.fuel+FuelRange>TankRange) m_Trip.notice=L"연료 한 개를 넣을 공간이 없습니다.";
    else {
        --m_Resources[ItemArt::Fuel];car.fuel+=FuelRange;
        const auto target=m_Trip.destination;
        if(target.name.empty()) m_Trip.notice=L"주유 완료  ·  주행 가능 거리 +4 km";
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
    car.stopping=false;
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
            if(dx*dx+dy*dy>1.32f || dx*car.direction[1]-dy*car.direction[0]<.7f) continue;
            bool clear=true;
            for(int j=1;j<10 && clear;++j) clear=CanWalk(car.X()+dx*j*.1f,car.Y()+dy*j*.1f);
            if(!clear) continue;
        }
        WalkTile stop;
        if(!ParkingNear(dest,i,stop) || std::hypot(float(stop[0]-dest[0]),float(stop[1]-dest[1]))>8.f) continue;
        auto path=DriveRoute(i,stop,int(n.workRoute.size()*2));
        if(path.empty() || path.size()*4.f>car.fuel+FuelRange*n.belongings[ItemArt::Fuel]) continue;
        while(path.size()*4.f>car.fuel && car.fuel+FuelRange<=TankRange && n.belongings[ItemArt::Fuel]>0) {
            --n.belongings[ItemArt::Fuel];car.fuel+=FuelRange;
        }
        if(path.size()*4.f>car.fuel) continue;
        if(m_Destination.kind==Shuttle && m_Destination.x==car.X() && m_Destination.y==car.Y())
            m_Destination={};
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

void PrototypeWorld::ReleaseCar(int index,bool arrived)
{
    auto& car=m_Cars[index];
    const int passenger=car.passenger;
    car.passenger=EmptyCar;car.route.clear();car.progress=0;car.stopping=false;
    car.speed=car.retry=car.blockedFor=0.f;
    car.yielding=car.waitingForCar=false;car.pace=TransitSpeed;
    AlignParkedCar(index);
    // The door opens towards a traversable side, never into a building.
    float x=car.X(),y=car.Y();
    const WalkTile curb{{car.tile[0]+car.direction[1],car.tile[1]-car.direction[0]}};
    bool sidewalk=passenger>=0 && !MotorRoad(curb);
    for(int j=1;j<=10 && sidewalk;++j)
        sidewalk=CanWalk(x+.1f*j*car.direction[1],y-.1f*j*car.direction[0]);
    if(sidewalk) {x=float(curb[0]);y=float(curb[1]);}
    else for(int sign:{1,-1}) {
        const float tx=x+.40f*sign*car.direction[1],ty=y-.40f*sign*car.direction[0];
        if(CanWalk(tx,ty)) {x=tx;y=ty;break;}
    }
    if(passenger==PlayerPassenger) {
        m_Riding=-1;m_PlayerX=x;m_PlayerY=y;m_PlayerVelocity={};
        SetDialogue(arrived?L"도착했습니다. 입구까지 지도 안내를 따라가세요.":L"정차했습니다. 공공차에서 내렸습니다.");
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
    float nearest=10.f;
    const float cx=car.X(),cy=car.Y();
    // At 16 m/s braking at 6 m/s² takes 21.3 m. Include the 5 m
    // pedestrian buffer and one partially traversed 4 m cell.
    constexpr int lookahead=8;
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
            const bool crossing=(TrafficAt(from)|TrafficAt(to))&Crossing;
            if(along>=0.f && along<=1.f && distance>.01f && distance<nearest &&
               side<(distance<.45f?.37f:crossing?.94f:.55f)) nearest=distance;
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
        const float accelerate=fmaxf(0.f,(TransitSpeed*TransitSpeed-c.speed*c.speed)/16.f);
        if(metres<=accelerate) return (sqrtf(c.speed*c.speed+16.f*metres)-c.speed)/8.f;
        return (TransitSpeed-c.speed)/8.f+(metres-accelerate)/TransitSpeed;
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
    constexpr int horizon=9;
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
    CoordinateTransit();
    for(int i:m_DrivingCars) {
        auto& car=m_Cars[i];
        float time=dt;
        car.yielding=car.waitingForCar=false;
        car.retry=fmaxf(0.f,car.retry-dt);
        while(time>0.f && !car.route.empty()) {
            if(car.progress==0.f && car.stopping) {
                if(TrafficAt(car.tile)&Curb) {car.route.clear();break;}
                // The selected destination may be several kilometres away on an inner lane.
                // Search outward for a closer reachable shoulder, bounded by remaining fuel.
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
                if(blocker>=0 || !TrafficStep(car.tile,next) || !(TrafficAt(car.route.front())&Curb)) {
                    if(car.retry>0.f) {car.speed=0.f;break;}
                    car.retry=.65f;
                    auto stop=car.route.front();
                    if((CarAt(stop,i) || !(TrafficAt(stop)&Curb)) &&
                       !ParkingNear(car.stopping?car.tile:car.destination,i,stop)) break;
                    if(stop==car.tile) {car.route.clear();break;}
                    auto path=DriveRoute(i,stop,int(car.fuel/4.f));
                    if(path.empty()) {
                        if(car.passenger>=0 && (TrafficAt(car.tile)&Curb)) {
                            car.stopping=true;car.route.clear();break;
                        }
                        path=DriveRoute(i,car.tile,(std::min)(48,int(car.fuel/4.f)),true);
                        if(path.empty()) break;
                        car.stopping=true;
                    }
                    car.route=std::move(path);car.retry=0.f;car.pace=TransitSpeed;continue;
                }
                car.retry=0.f;
                car.direction={{next[0]-car.tile[0],next[1]-car.tile[1]}};
            }
            // Neither a zebra crossing nor a junction mandates a stop.
            // Brake for actual conflicts, turns and the final parking manoeuvre.
            const int roadClass=m_RoadClasses[(car.tile[1]+kWorldExtent)*kWorldSide+car.tile[0]+kWorldExtent];
            float cap=roadClass<=1?LocalStreetSpeed:TransitSpeed;
            const float remaining=WorldContent::TilesToMetres(float(car.route.size())-car.progress);
            cap=fminf(cap,sqrtf(4.f+12.f*remaining));
            // Ease off before a bend over several cells instead of stepping
            // directly from cruising speed to cornering speed at the turn.
            for(int k=1;k<=5 && k<int(car.route.size());++k) {
                const auto p=car.route[car.route.size()-k],q=car.route[car.route.size()-k-1];
                if(q[0]-p[0]==car.direction[0] && q[1]-p[1]==car.direction[1]) continue;
                cap=fminf(cap,sqrtf(25.f+48.f*(k-car.progress)));
                break;
            }
            const float pedestrian=PedestrianDistance(car);
            if(pedestrian<=1.25f) {car.speed=0.f;car.yielding=true;break;}
            cap=fminf(cap,sqrtf(48.f*(pedestrian-1.25f)));
            if(car.pace<=.01f) {car.speed=0.f;car.waitingForCar=true;break;}
            cap=fminf(cap,car.pace);
            car.speed=fminf(cap,car.speed+time*8.f);
            const float budget=WorldContent::MetresToTiles(car.speed*time);
            const float segment=1.f-car.progress;
            const float step=(std::min)(budget,segment);
            // Cell boundaries have integral metre readings. Anchor there so
            // the range does not drift with frame rate on long trips.
            const float startFuel=std::round(car.fuel+WorldContent::TilesToMetres(car.progress));
            car.progress=step==segment?1.f:car.progress+step;
            car.fuel=fmaxf(0.f,startFuel-WorldContent::TilesToMetres(car.progress));
            time-=WorldContent::TilesToMetres(step)/car.speed;
            if(step<segment) break;
            car.tile=next;car.route.pop_back();car.progress=0.f;
        }
        car.blockedFor=car.waitingForCar?car.blockedFor+dt:0.f;
        if(car.retry>0.f) car.speed=0.f;
        if(car.passenger==PlayerPassenger) {
            m_PlayerX=car.X();m_PlayerY=car.Y();
        } else {
            auto& n=m_Residents[car.passenger];
            n.worldX=n.goalX=car.X();n.worldY=n.goalY=car.Y();
            if(auto* actor=m_SceneGraph.FindActor(m_ResidentActors[car.passenger])) actor->SetPosition(n.worldX,n.worldY);
        }
        if(car.route.empty()) ReleaseCar(i,!car.stopping);
    }
}
