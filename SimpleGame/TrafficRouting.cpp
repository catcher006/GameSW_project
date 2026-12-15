#include "stdafx.h"
#include "PrototypeWorld.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

bool PrototypeWorld::MotorRoad(WalkTile p) const
{
    if(p[0]<=-kWorldExtent || p[0]>=kWorldExtent || p[1]<=-kWorldExtent || p[1]>=kWorldExtent) return false;
    const int cell=(p[1]+kWorldExtent)*kWorldSide+p[0]+kWorldExtent;
    return m_RoadClasses[cell] && (m_Terrain[cell]==Terrain::Bridge || m_Terrain[cell]==Terrain::Road) &&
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

bool PrototypeWorld::ParkingNear(WalkTile site,int except,WalkTile& stop,bool ignoreTraffic) const
{
    int best=100000;
    for(int ring=0;ring<=32 && ring*ring<=best;++ring) {
        for(int y=-ring;y<=ring;++y) for(int x=-ring;x<=ring;++x) {
            if(abs(x)!=ring && abs(y)!=ring) continue;
            const WalkTile p{{site[0]+x,site[1]+y}};
            const int d=x*x+y*y;
            if(d>=best || !(TrafficAt(p)&Curb)) continue;
            if(ignoreTraffic) {stop=p;best=d;continue;}
            if(CarAt(p,except)) continue;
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
                    (flow&Flow) && fabsf(k-mid)>=r.boundary(r.lanes())-.51f && GetTerrain(x,y)==Terrain::Road)
                flags|=Curb;
        }
    }
    for(int i=0;i<int(m_Traffic.size());++i) {
        if(m_JunctionTiles[i]) m_Traffic[i]=Junction;
        else if(m_CrosswalkTiles[i]) m_Traffic[i]|=Crossing;
    }
    // No parking at corners or within two road cells of a zebra crossing.
    for(int i=0;i<int(m_Traffic.size());++i) if(m_Traffic[i]&Curb) {
        const WalkTile p{{i%kWorldSide-kWorldExtent,i/kWorldSide-kWorldExtent}};
        if(!OuterLane(p)) {m_Traffic[i]&=~Curb;continue;}
        const int stride=m_Traffic[i]&(East|West)?1:kWorldSide;
        for(int offset:{-2,-1,1,2}) {
            const int n=i+stride*offset;
            if(n<0 || n>=int(m_Traffic.size()) || (m_Traffic[n]&(Crossing|Junction)) ||
               (m_Traffic[n]&Flow)!=(m_Traffic[i]&Flow)) {m_Traffic[i]&=~Curb;break;}
        }
    }
    // Keep only stops in the main bidirectional traffic network. A street
    // can have two physical ends but no legal return through its junctions.
    // Iterative Tarjan traversal avoids recursion on long regional roads.
    const int area=kWorldSide*kWorldSide;
    struct Visit {int key,low,edge;};
    std::vector<int> ids(area,-1),stack,path,stops,mainStops;
    std::unordered_map<int,int> junctions;
    std::vector<Visit> visits;
    auto enter=[&](int key,int& id) {
        id=int(visits.size());
        visits.push_back({key,id,0});
        stack.push_back(id);
        path.push_back(id);
    };
    const int offsets[]={1,-1,kWorldSide,-kWorldSide};
    for(int root=0;root<area;++root) {
        if(!(m_Traffic[root]&Curb) || ids[root]>=0) continue;
        enter(root,ids[root]);
        while(!path.empty()) {
            const int id=path.back(),key=visits[id].key,at=key%area;
            if(visits[id].edge<4) {
                const int next=at+offsets[visits[id].edge++];
                const WalkTile a{{at%kWorldSide-kWorldExtent,at/kWorldSide-kWorldExtent}};
                const WalkTile b{{next%kWorldSide-kWorldExtent,next/kWorldSide-kWorldExtent}};
                if(!TrafficStep(a,b) || !MotorRoad(b)) continue;
                const int state=TurnState(a,b,key/area);
                if(state<0) continue;
                const int dest=next+state*area;
                int& target=state?junctions.emplace(dest,-1).first->second:ids[next];
                if(target<0) enter(dest,target);
                else if(visits[target].low>=0)
                    visits[id].low=(std::min)(visits[id].low,target);
                continue;
            }
            path.pop_back();
            if(!path.empty()) {
                auto& parent=visits[path.back()];
                parent.low=(std::min)(parent.low,visits[id].low);
            }
            if(visits[id].low!=id) continue;
            stops.clear();
            int member;
            do {
                member=stack.back();stack.pop_back();
                auto& node=visits[member];
                node.low=-1;
                if(node.key<area && (m_Traffic[node.key]&Curb)) stops.push_back(node.key);
            } while(member!=id);
            if(stops.size()>mainStops.size()) mainStops.swap(stops);
        }
    }
    for(auto& flags:m_Traffic) flags&=~Curb;
    if(mainStops.size()>1) for(int at:mainStops) m_Traffic[at]|=Curb;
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

bool PrototypeWorld::OuterLane(WalkTile p) const
{
    const int flags=TrafficAt(p);
    if(!(flags&Flow) || (flags&(Divider|Crossing|Junction))) return false;
    const auto h=LaneHeading(p);
    const WalkTile outside{{p[0]+h[1],p[1]-h[0]}};
    return !(TrafficAt(outside)&(Flow|Junction)) && !MotorRoad(outside);
}

// Positive is left in world space, which corresponds to local +X on
// the vehicle mesh. Look ahead one second at cruise, never past a turn.
int PrototypeWorld::TransitSignal(const PublicCar& c) const
{
    if(c.route.empty()) return 0;
    auto p=c.tile;
    auto heading=(TrafficAt(p)&Flow)?LaneHeading(p):c.incoming;
    if(heading==WalkTile{}) heading=c.direction;
    auto side=[](WalkTile h,WalkTile step){return h[0]*step[1]-h[1]*step[0];};
    if(c.incoming!=WalkTile{} && c.progress<.65f) {
        const WalkTile prev{{p[0]-c.incoming[0],p[1]-c.incoming[1]}};
        if(TrafficAt(prev)&TrafficAt(p)&Flow) {
            const int shift=side(heading,c.incoming);
            if(shift) return shift;
        }
        const int turn=side(c.incoming,heading);
        if(turn) return turn;
    }
    for(int k=0;k<5 && k<int(c.route.size());++k) {
        const auto q=c.route[c.route.size()-1-k];
        const WalkTile step{{q[0]-p[0],q[1]-p[1]}};
        const int move=side(heading,step);
        if(move) return move;
        heading=step;p=q;
    }
    return 0;
}

// Count contiguous paired lane cells. The planner and pose sampler must
// agree on the first protected cell on either side of a lane change.
int PrototypeWorld::MergeClearance(WalkTile from,WalkTile to,int side) const
{
    const int flow=TrafficAt(from)&Flow;
    const auto h=LaneHeading(from);
    for(int n=0;n<=5;++n) {
        const int a=TrafficAt(from),b=TrafficAt(to);
        if(!(a&b&flow) || ((a|b)&(Junction|Crossing|Divider))) return n-1;
        for(int axis=0;axis<2;++axis) {
            from[axis]+=side*h[axis];
            to[axis]+=side*h[axis];
        }
    }
    return 5;
}

bool PrototypeWorld::TrafficStep(WalkTile from,WalkTile to) const
{
    const int a=TrafficAt(from),b=TrafficAt(to);
    if((a|b)&Divider) return false;
    const int dir=to[0]>from[0]?East:to[0]<from[0]?West:to[1]>from[1]?North:South;
    if((!(a&Flow) || (a&dir)) && (!(b&Flow) || (b&dir))) return true;
    // A lateral move is only possible between two lanes of the same carriageway.
    return (a&b&Flow) && !(a&dir) &&
           (dir&(East|West)?(a&(North|South)):(a&(East|West))) &&
           MergeClearance(from,to,-1)>=1 && MergeClearance(from,to,1)>=1;
}

// Carry approach permissions through the junction. A cell reached from
// another lane is a different search state until the vehicle exits.
int PrototypeWorld::TurnState(WalkTile from,WalkTile to,int state) const
{
    const int flow=TrafficAt(from)&Flow;
    if(flow && !(TrafficAt(to)&Flow)) {
        const auto h=LaneHeading(from);
        const WalkTile left{{from[0]-h[1],from[1]+h[0]}};
        const WalkTile right{{from[0]+h[1],from[1]-h[0]}};
        const int heading=h[0]>0?0:h[1]>0?1:h[0]<0?2:3;
        const bool inner=!(TrafficAt(left)&flow),outer=!(TrafficAt(right)&flow);
        return 1+heading+4*inner+8*outer;
    }
    if(!state) return 0;
    enum { Left=1, Right=2, FinishUTurn=4, TurnedRight=8, Reversed=16 };
    const int heading=(state-1)%4,permissions=(state-1)/4;
    const int move=to[0]>from[0]?0:to[1]>from[1]?1:to[0]<from[0]?2:3;
    const int delta=(move-heading+4)%4;
    if(delta==2) return -1;
    if(delta==1 && !(permissions&(Left|FinishUTurn))) return -1;
    if(delta==3 && !(permissions&Right)) return -1;
    // Retain the manoeuvre until the first marked outbound lane, even
    // when the turn happened several cells before the exit.
    int phase=permissions;
    if(delta==3) phase=TurnedRight;
    if(delta==1) phase=permissions==FinishUTurn?Reversed:FinishUTurn;
    const int exitFlow=TrafficAt(to)&Flow;
    if(exitFlow) {
        if(phase==TurnedRight || phase==FinishUTurn || phase==Reversed) {
            const auto h=LaneHeading(to);
            const int side=phase==TurnedRight?1:-1;
            const WalkTile adjacent{{to[0]+side*h[1],to[1]-side*h[0]}};
            if(TrafficAt(adjacent)&exitFlow) return -1;
        }
        return 0;
    }
    return 1+move+4*phase;
}

std::vector<PrototypeWorld::WalkTile> PrototypeWorld::DriveRoute(int index,WalkTile goal,int limit,bool nearestCurb,const WalkTile* startOverride,RouteMode mode) const
{
    const auto start=startOverride?*startOverride:m_Cars[index].tile;
    if(limit<=0 || (!nearestCurb && (start==goal || !MotorRoad(goal)))) return {};
    auto cell=[](WalkTile p){return (p[1]+kWorldExtent)*kWorldSide+p[0]+kWorldExtent;};
    constexpr int area=kWorldSide*kWorldSide;
    auto point=[area](int n){n%=area;return WalkTile{{n%kWorldSide-kWorldExtent,n/kWorldSide-kWorldExtent}};};
    auto distance=[&](WalkTile p){return nearestCurb?0:abs(goal[0]-p[0])+abs(goal[1]-p[1]);};
    if(distance(start)>limit) return {};
    // Shortest orthogonal path. Prefer advancing along a street when costs tie.
    struct Step {int from,travel,bends=0;};
    std::unordered_map<int,Step> visited;
    visited.reserve(512);
    std::unordered_set<int> blocked,reserved;
    if(mode!=RouteMode::Shortest) for(int i=0;i<int(m_Cars.size());++i) if(i!=index) {
        const auto& other=m_Cars[i];
        // A yielding vehicle can drive along a shared lane, but must park clear of it.
        if(mode==RouteMode::Relocate) {
            for(const auto& p:other.route) reserved.insert(cell(p));
        }
        // Moving traffic will have cleared distant cells by the time we get there.
        if(other.passenger!=EmptyCar && abs(other.tile[0]-start[0])+abs(other.tile[1]-start[1])>2) continue;
        blocked.insert(cell(other.tile));
        if(other.progress>0.f) blocked.insert(cell(other.route.back()));
    }
    using Node=std::tuple<int,int,int,int>;
    std::priority_queue<Node> open;
    const auto& car=m_Cars[index];
    const int entry=startOverride?TurnState(car.tile,start,car.turnState):car.turnState;
    if(entry<0) return {};
    const int origin=cell(start)+entry*area,end=cell(goal);
    open.emplace(-distance(start),0,0,origin);
    visited[origin]={-1,0};
    while(!open.empty()) {
        const auto current=open.top();open.pop();
        const int at=std::get<3>(current),cost=std::get<2>(current);
        const int bends=-std::get<1>(current);
        const auto step=visited.at(at);
        if(step.travel!=cost || step.bends!=bends) continue;
        if(nearestCurb?(at!=origin && (TrafficAt(point(at))&Curb) && !reserved.count(at%area)):at==end) {
            std::vector<WalkTile> route;
            for(int i=at;i!=origin;i=visited.at(i).from) route.push_back(point(i));
            return route;
        }
        const auto here=point(at);
        for(int offset:{1,-1,kWorldSide,-kWorldSide}) {
            const int tile=at%area+offset;
            const auto p=point(tile);
            if(!MotorRoad(p) || !TrafficStep(here,p) || blocked.count(tile)) continue;
            const int state=TurnState(here,p,at/area);
            if(state<0) continue;
            const int next=tile+state*area;
            const int estimate=cost+1+distance(p);
            const auto old=visited.find(next);
            const bool lateral=(TrafficAt(here)&TrafficAt(p)&Flow) &&
                LaneHeading(here)!=WalkTile{{p[0]-here[0],p[1]-here[1]}};
            // Leave room to straighten between changes. Prefer changing
            // early, away from both the stop line and the junction exit.
            int shiftCost=0;
            if(lateral) {
                const auto h=LaneHeading(here);
                const int stride=h[0]+kWorldSide*h[1];
                if(step.from!=-1 && at%area-step.from%area!=stride) continue;
                shiftCost=10-MergeClearance(here,p,-1)-MergeClearance(here,p,1);
            }
            const int turns=bends+shiftCost+(step.from!=-1 && at%area-step.from%area!=offset)+(lateral?2:0);
            if(estimate>limit || (old!=visited.end() && (old->second.travel<cost+1 ||
                (old->second.travel==cost+1 && old->second.bends<=turns)))) continue;
            visited[next]={at,cost+1,turns};
            open.emplace(-estimate,-turns,cost+1,next);
        }
    }
    return {};
}

// A driverless move has its own saved passenger sentinel and runs through the
// same lane, pedestrian, junction, battery and braking logic as a regular trip.
bool PrototypeWorld::RelocateParkedCar(int index)
{
    auto& car=m_Cars[index];
    if(index==m_Boarding || car.passenger!=EmptyCar || !car.route.empty() || car.rangeMetres<4.f) return false;
    auto path=DriveRoute(index,car.tile,(std::min)(96,int(car.rangeMetres/4.f)),true,nullptr,RouteMode::Relocate);
    if(path.empty()) return false;
    car.destination=path.front();
    car.route=std::move(path);
    car.passenger=RelocatingCar;
    car.stopping=false;
    car.retry=car.blockedFor=0.f;
    if(m_Destination.kind==Shuttle && m_Destination.x==car.X() && m_Destination.y==car.Y()) m_Destination={};
    m_MapDirty=true;
    return true;
}

void PrototypeWorld::ClearTransitLanes(float dt)
{
    // Work from front to back so a row of parked cars can pull away in order.
    for(int i=0;i<int(m_Cars.size());++i) {
        auto& c=m_Cars[i];
        if(c.passenger==EmptyCar || c.passenger==RelocatingCar || c.retry>0) continue;
        c.clearanceDelay-=dt;
        if(c.clearanceDelay>0.f) continue;
        c.clearanceDelay=.35f;
        bool blocked=false,clearing=false;
        const auto request=[&](WalkTile p) {
            const int other=BlockingCar(p,i);
            if(other<0) return;
            const auto& parked=m_Cars[other];
            if(parked.passenger==EmptyCar) {
                if(RelocateParkedCar(other)) clearing=true;
                else blocked=true;
            } else if(parked.passenger==RelocatingCar && parked.blockedFor<2.f) clearing=true;
        };
        // The final legal turn to the far curb can precede the local lookahead.
        constexpr int horizon=12;
        if(c.route.size()>horizon) request(c.route.front());
        for(int k=(std::min)(horizon,int(c.route.size()));k>0;--k)
            request(c.route[c.route.size()-k]);
        // Change the arrival side while there is still a legal turn available.
        if(blocked && !clearing && !c.stopping && OppositeDropOff(i) && c.route.empty()) ReleaseCar(i,true);
    }
}

bool PrototypeWorld::OppositeDropOff(int index)
{
    auto& car=m_Cars[index];
    if(car.oppositeStop || car.route.empty()) return false;
    const auto goal=car.route.front();
    if(!(TrafficAt(goal)&Curb)) return false;
    const auto h=LaneHeading(goal);
    const WalkTile opposite{{-h[0],-h[1]}};
    // Cross only the contiguous road at the original stop. Never drop a
    // passenger onto the centre line or teleport across opposing traffic.
    for(int width=1;width<=8;++width) {
        const WalkTile across{{goal[0]-width*h[1],goal[1]+width*h[0]}};
        if(!MotorRoad(across)) break;
        if(!(TrafficAt(across)&Curb) || LaneHeading(across)!=opposite) continue;
        for(int delta:{0,1,-1,2,-2}) {
            const WalkTile p{{across[0]+delta*h[0],across[1]+delta*h[1]}};
            if(!(TrafficAt(p)&Curb) || LaneHeading(p)!=opposite || CarAt(p,index)) continue;
            const WalkTile pavement{{p[0]-h[1],p[1]+h[0]}};
            if(MotorRoad(pavement)) continue;
            bool clear=true;
            for(int step=1;step<=10 && clear;++step) clear=CanWalk(p[0]-.1f*step*h[1],p[1]+.1f*step*h[0]);
            if(!clear) continue;
            if(car.passenger>=0 && std::hypot(p[0]-car.destination[0],p[1]-car.destination[1])>8.f) continue;
            const bool moving=car.progress>0.f;
            const auto start=moving?car.route.back():car.tile;
            const int limit=int(car.rangeMetres/4.f-(moving?1.f-car.progress:0.f)+.001f);
            auto path=DriveRoute(index,p,limit,false,moving?&start:nullptr);
            if(p!=start && path.empty()) continue;
            if(moving) path.push_back(start);
            car.oppositeStop=true;
            car.route=std::move(path);
            car.retry=0.f;car.pace=TransitSpeed;
            return true;
        }
        break;
    }
    return false;
}
