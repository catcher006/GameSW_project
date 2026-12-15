#include "stdafx.h"
#include "WorldSimulationInternal.h"

float PrototypeWorld::RiverCenterSmooth(float x) const
{
    return WorldContent::RiverCenter(x);
}

float PrototypeWorld::RiverHalfWidthSmooth(float x) const
{
    return WorldContent::RiverHalfWidth(x);
}

float PrototypeWorld::RiverBankClearance(float x,float y) const
{
    if(x<=WorldContent::kRiverMinX || x>=WorldContent::kRiverMaxX) return 1000.f;
    const float delta=y-RiverCenterSmooth(x);
    const float side=delta<0.f?-1.f:1.f;
    const float slope=WorldContent::RiverBankSlope(x,side);
    return (fabsf(delta)-RiverHalfWidthSmooth(x))/sqrtf(1.f+slope*slope);
}

void PrototypeWorld::ReserveRiverRoadEnds()
{
    m_RiverRoadLandings.assign(m_Terrain.size(),0);
    const auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    const auto asphalt=[&](int x,int y) {
        const int cell=index(x,y);
        return m_Terrain[cell]==Terrain::Road && m_RoadClasses[cell]!=0;
    };
    constexpr float landingDepth=3.85f;
    std::vector<std::pair<int,int>> landings;
    for(int x=(std::max)(int(WorldContent::kRiverMinX)+2,-kWorldExtent+16);
        x<(std::min)(int(WorldContent::kRiverMaxX)-2,kWorldExtent-16);++x) {
        const float center=RiverCenterSmooth(float(x));
        for(int y=int(floorf(center))-12;y<=int(ceilf(center))+12;++y) {
            if(!asphalt(x,y) || asphalt(x-1,y)) continue;
            // Retire a complete cross-section so an angled bank cannot
            // leave one lane sticking out past the others.
            constexpr int longestSection=9;
            int breadth=1;
            while(breadth<=longestSection && asphalt(x+breadth,y)) ++breadth;
            if(breadth>longestSection) continue;
            const int axis=x+(breadth-1)/2;
            const float clearance=RiverBankClearance(float(axis),float(y));
            if(clearance<=0.f || clearance>=landingDepth) continue;
            const int inward=y<RiverCenterSmooth(float(axis))?-1:1;
            // Banks mainly run east-west. Only retire road tips with a dry
            // north-south approach, keeping streets that track along the river.
            int approach=0;
            while(approach<12 && asphalt(axis,y+inward*(approach+1))) ++approach;
            if(approach<4) continue;
            const int roadBreadth=int(m_RoadClasses[index(axis,y)])*2+1;
            if(breadth>roadBreadth+2) continue;
            bool reserved=false;
            for(int dx=0;dx<breadth;++dx) {
                if(!IsRiverWater(float(x+dx),float(y)) &&
                    !WorldContent::WithinCoast(float(x+dx),float(y),5.f,m_Layout)) continue;
                reserved=true;
                break;
            }
            for(int oy=-8;oy<=8 && !reserved;++oy) for(int nx=x-8;nx<x+breadth+8;++nx) {
                const int nearby=index(nx,y+oy);
                if(m_Terrain[nearby]==Terrain::Bridge || m_RailTiles[nearby]) {
                    reserved=true;
                    break;
                }
            }
            if(!reserved) for(int dx=0;dx<breadth;++dx) landings.emplace_back(x+dx,y);
        }
    }
    // Keep the former right-of-way protected from parcel foundations.
    for(const auto& landing:landings) {
        const int cell=index(landing.first,landing.second);
        m_RiverRoadLandings[cell]=1;
        m_Terrain[cell]=GetBaseTerrain(landing.first,landing.second);
        m_RoadClasses[cell]=0;
        m_ProtectedRoads[cell]=0;
    }
}

bool PrototypeWorld::IsRiverWater(float x,float y) const
{
    return x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX &&
        fabsf(y-RiverCenterSmooth(x))<RiverHalfWidthSmooth(x);
}

float PrototypeWorld::RiverCenterAt(int x) const
{
    return RiverCenterSmooth(float(x));
}

float PrototypeWorld::RiverHalfWidthAt(int x) const
{
    return RiverHalfWidthSmooth(float(x));
}

PrototypeWorld::Terrain PrototypeWorld::GetBaseTerrain(int x, int y) const
{
    // Geography is resolved before any road, rail or parcel is laid down.
    const float river=RiverCenterAt(x),riverDistance=fabsf(y-river);
    const float riverWidth=RiverHalfWidthAt(x);
    if(x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX && riverDistance<riverWidth)
        return Terrain::Water;
    if(WorldContent::WithinCoast(float(x),float(y),0.f,m_Layout)) return Terrain::Water;
    // Riparian ground remains unbuilt even where it cuts through a city.
    if(x>WorldContent::kRiverMinX && x<WorldContent::kRiverMaxX && riverDistance<riverWidth+3.5f)
        return Terrain::Field;
    // Keep beach ground clear of dense vegetation, with the city set farther back.
    if(WorldContent::WithinCoast(float(x),float(y),6.f,m_Layout)) return Terrain::Field;
    if(!WorldContent::WithinCoastalSetback(float(x),float(y),0.f,m_Layout))
    {
        for(int cityIndex=0;cityIndex<int(m_Cities.size());++cityIndex)
        {
            if(!WorldContent::CityContains(cityIndex,float(x),float(y),m_Layout) ||
               WorldContent::UrbanFootprintClearance(cityIndex,float(x),float(y),m_Layout)<0.f) continue;
            const City& city=m_Cities[cityIndex];
            const int dx=x-city.x,dy=y-city.y;
            const float radial=hypotf(float(dx),float(dy))/float(city.radius);
            const float blocks=Noise(x/9,y/9,81)*0.62f+Noise(x,y,91)*0.38f;
            const float threshold=0.40f+radial*0.17f+(cityIndex==0?-0.03f:0.f);
            return blocks>threshold?Terrain::Ruin:Terrain::Rubble;
        }
    }
    const float ridge=Noise(x/32,y/32,277)*0.65f+Noise(x/9,y/9,279)*0.35f;
    if((x>150 && y<120 && ridge>0.50f) ||
       (x>380 && y>100 && ridge>0.67f) ||
       (y<-325 && ridge>0.61f))
        return Terrain::Mountain;
    if(x<80 && y>100)
        return Noise(x/13,y/13,171)>0.37f?Terrain::Field:Terrain::Forest;
    if(Noise(x/17,y/17,173)>0.38f) return Terrain::Forest;
    return Terrain::Field;
}

void PrototypeWorld::InitializeBackgroundPilot() {
    m_BackgroundCrossings.assign(size_t(kWorldSide)*kWorldSide,0);
    for(const auto& paint:m_RoadPaintSegments) if(paint.crossingDirection) {
        // Reserve both approaches and the full width of the crossing and stop lines.
        const float rx=paint.alongX?.93f:paint.halfWidth+1.f;
        const float ry=paint.alongX?paint.halfWidth+1.f:.93f;
        const int x0=(std::max)(-kWorldExtent,int(floorf(paint.x-rx+.5f))),x1=(std::min)(kWorldExtent,int(floorf(paint.x+rx+.5f)));
        const int y0=(std::max)(-kWorldExtent,int(floorf(paint.y-ry+.5f))),y1=(std::min)(kWorldExtent,int(floorf(paint.y+ry+.5f)));
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x)
            m_BackgroundCrossings[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]=1;
    }

    // Select one existing junction, without changing topology, starts, buildings
    // or restoration data. Connected junction cells identify its full interior.
    m_BackgroundPilotHalfX=m_BackgroundPilotHalfY=0;
    const int searchRadius=64;
    std::vector<unsigned char> visited(size_t(kWorldSide)*kWorldSide,0);
    float best=1e30f;
    const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    for(int y=m_StartY-searchRadius;y<=m_StartY+searchRadius;++y)
        for(int x=m_StartX-searchRadius;x<=m_StartX+searchRadius;++x) {
            if(abs(x)>=kWorldExtent-2 || abs(y)>=kWorldExtent-2) continue;
            const int index=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(visited[index] || !m_JunctionTiles[index] || GetTerrain(x,y)!=Terrain::Road) continue;
            std::vector<std::pair<int,int>> cells={{x,y}};visited[index]=1;
            int minX=x,maxX=x,minY=y,maxY=y;
            for(size_t head=0;head<cells.size();++head) {
                const auto cell=cells[head];
                minX=(std::min)(minX,cell.first);maxX=(std::max)(maxX,cell.first);
                minY=(std::min)(minY,cell.second);maxY=(std::max)(maxY,cell.second);
                for(int edge=0;edge<4;++edge) {
                    const int nx=cell.first+dx[edge],ny=cell.second+dy[edge];
                    if(abs(nx)>=kWorldExtent-2 || abs(ny)>=kWorldExtent-2) continue;
                    const int next=(ny+kWorldExtent)*kWorldSide+nx+kWorldExtent;
                    if(!visited[next] && m_JunctionTiles[next] && GetTerrain(nx,ny)==Terrain::Road) {
                        visited[next]=1;cells.push_back({nx,ny});
                    }
                }
            }
            if(maxX-minX>18 || maxY-minY>18) continue;
            const int cx=(minX+maxX)/2,cy=(minY+maxY)/2;
            const float score=float((cx-m_StartX)*(cx-m_StartX)+(cy-m_StartY)*(cy-m_StartY));
            if(score>=best) continue;
            best=score;m_BackgroundPilotX=cx;m_BackgroundPilotY=cy;
            m_BackgroundPilotHalfX=(std::min)(13,(maxX-minX+1)/2+8);
            m_BackgroundPilotHalfY=(std::min)(13,(maxY-minY+1)/2+8);
        }
    if(m_BackgroundPilotHalfX==0) return;
    const int width=m_BackgroundPilotHalfX*2+1,height=m_BackgroundPilotHalfY*2+1;
    std::cout<<"[Background junction] "<<m_BackgroundPilotX<<","<<m_BackgroundPilotY
             <<" | "<<width*4<<" x "<<height*4<<" m\n";
}

bool PrototypeWorld::IsBackgroundPilot(int x,int y) const {
    return m_BackgroundPilotEnabled && m_BackgroundPilotHalfX>0 &&
        abs(x-m_BackgroundPilotX)<=m_BackgroundPilotHalfX &&
        abs(y-m_BackgroundPilotY)<=m_BackgroundPilotHalfY;
}

void PrototypeWorld::InitializeBlockGround() {
    m_BlockGround.assign(m_Terrain.size(),0);
    auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    auto isAccess=[&](int cell) {return m_BuildingAccess[cell] || m_FacilityAccess[cell];};
    auto servesFrontage=[&](int x,int y,int apron) {
        for(int oy=-apron;oy<=apron;++oy) for(int ox=-apron;ox<=apron;++ox) {
            const int nearby=index(x+ox,y+oy);
            if(m_BuildingFootprints[nearby] || m_FacilityFootprints[nearby] ||
               isAccess(nearby) || m_SidewalkTiles[nearby]) return true;
        }
        return false;
    };
    constexpr int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    const float clearingPhase=float(m_WorldSeed&1023u)*(.006135923f);
    std::vector<int> cells;
    auto visit=[&](int x,int y) {
        if(abs(x)>=kWorldExtent-2 || abs(y)>=kWorldExtent-2) return;
        const int cell=index(x,y);
        const auto ground=m_Terrain[cell];
        if(m_BlockGround[cell] || (ground!=Terrain::Ruin && ground!=Terrain::Rubble)) return;
        const int district=MonitoringDistrictAt(float(x),float(y));
        const bool outskirts=district>=0 &&
            WorldContent::UrbanFootprintClearance(MonitoringCityForDistrict(district),float(x),float(y),m_Layout)<12.f;
        const float clearing=sinf(x*.093f+y*.064f+clearingPhase)+
            .62f*sinf(x*.155f-y*.086f-clearingPhase);
        // Keep the paved urban edge close to actual buildings and entrances.
        const bool coastal=WorldContent::WithinCoastalSetback(float(x),float(y),kCoastalYardMargin,m_Layout);
        const bool riverside=RiverBankClearance(float(x),float(y))<kRiverYardMargin;
        if((outskirts || coastal || riverside || clearing>.24f) && !servesFrontage(x,y,clearing<.46f?2:1)) return;
        m_BlockGround[cell]=1;
        cells.push_back(cell);
    };
    // Seed occupied blocks and stop at roads, rail, water and natural ground.
    for(const auto& parcel:m_Buildings) visit(parcel.x,parcel.y);
    for(const auto& site:m_Facilities) visit(site.x,site.y);
    for(size_t cursor=0;cursor<cells.size();++cursor) {
        const int x=cells[cursor]%kWorldSide-kWorldExtent,y=cells[cursor]/kWorldSide-kWorldExtent;
        for(int edge=0;edge<4;++edge) visit(x+dx[edge],y+dy[edge]);
    }
    // Do not leave a single square of exposed ground enclosed on every side
    // by the same paved yard. The larger clearings remain open.
    std::vector<int> enclosedLots;
    for(int y=-kWorldExtent+3;y<kWorldExtent-3;++y)
        for(int x=-kWorldExtent+3;x<kWorldExtent-3;++x) {
            const int cell=index(x,y);
            if(m_BlockGround[cell] || !m_BlockGround[cell-1] || !m_BlockGround[cell+1] ||
               !m_BlockGround[cell-kWorldSide] || !m_BlockGround[cell+kWorldSide]) continue;
            const auto terrain=m_Terrain[cell];
            if(terrain==Terrain::Ruin || terrain==Terrain::Rubble) enclosedLots.push_back(cell);
        }
    for(int cell:enclosedLots) m_BlockGround[cell]=1;
}

void PrototypeWorld::InitializeBlockAlleys() {
    using namespace Background::BlockAlleys;
    std::vector<unsigned char> eligible(m_Terrain.size(),0);
    for(int y=-kWorldExtent+3;y<kWorldExtent-3;++y) for(int x=-kWorldExtent+3;x<kWorldExtent-3;++x) {
        const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
        const auto terrain=m_Terrain[cell];
        if((terrain!=Terrain::Ruin && terrain!=Terrain::Rubble) || m_BuildingFootprints[cell] ||
           m_FacilityFootprints[cell] || m_SidewalkTiles[cell] || m_BackgroundCrossings[cell] ||
           m_RailTiles[cell]) continue;
        eligible[cell]=WalkableLot;
        if(m_BuildingAccess[cell] || m_FacilityAccess[cell]) eligible[cell]|=ReadyPath;
        else if(IsOpenLotGround(x,y,terrain) &&
            !WorldContent::WithinCoastalSetback(float(x),float(y),kCoastalYardMargin,m_Layout) &&
            RiverBankClearance(float(x),float(y))>=kRiverYardMargin) {
            const int district=MonitoringDistrictAt(float(x),float(y));
            if(district>=0 && WorldContent::UrbanFootprintClearance(MonitoringCityForDistrict(district),float(x),float(y),m_Layout)>=4.f)
                eligible[cell]|=OpenGround;
        }
    }
    m_AlleyLinks=Background::ConnectBlockAlleys(kWorldSide,eligible);
    for(size_t cell=0;cell<eligible.size();++cell)
        if((eligible[cell]&OpenGround) || m_AlleyLinks[cell]) m_BlockGround[cell]=1;
    // Placed street decorations previously belonged to the finished blocks.
    // Clear their placement mask too, so the empty pavement is traversable.
    std::vector<unsigned char>().swap(m_StreetPropTiles);
}

void PrototypeWorld::InitializeStreetscape()
{
    using namespace SupplyMesh;
    m_Streetscape.assign(m_BlockGround.size(),0);
    auto index=[](int x,int y){return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    auto place=[&](int x,int y,int id) {
        if(abs(x)>=kWorldExtent-3 || abs(y)>=kWorldExtent-3) return false;
        const int p=index(x,y);
        if(!m_BlockGround[p] || m_SidewalkTiles[p] || m_AlleyLinks[p] ||
           m_RoadClasses[p] || m_RailTiles[p] || m_BackgroundCrossings[p] ||
           m_FacilityFootprints[p] || m_BuildingFootprints[p] || m_RiverRoadLandings[p]) return false;
        for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i) {
            const int q=p+i+j*kWorldSide;
            if(m_BuildingAccess[q] || m_FacilityAccess[q] || m_Streetscape[q]) return false;
        }
        m_Streetscape[p]=id-StreetLamp+1;
        return true;
    };
    // Follow the outside of the sidewalk. Keep lights on straight runs,
    // with planting between lights at the edge of undeveloped land.
    for(const auto& r:m_RoadPaintSegments) {
        if(r.bridgeDeck || r.bridgeApproach || r.nearJunction || r.crossingDirection) continue;
        const int x=int(ceilf(r.x)),y=int(ceilf(r.y));
        const int station=r.alongX?x:y;
        if(station%4) continue;
        for(int side:{-1,1}) {
            const int offset=(int(ceilf(r.halfWidth))+1+(side<0))*side;
            const int px=x+(r.alongX?0:offset),py=y+(r.alongX?offset:0);
            const bool light=(station/4+(side>0))%2==0;
            place(px,py,light?StreetLamp:Noise(px,py,905)>.48f?Hedge:Garden);
        }
    }
    for(int i=0;i<int(m_Facilities.size()+m_Buildings.size());++i) {
        const auto site=GetWorkSite(i);
        const int zone=i>=int(m_Facilities.size())?m_Buildings[i-m_Facilities.size()].zone:
            UrbanZoneAt(site.x,site.y,MonitoringCityForDistrict(site.district));
        const int x=site.access[0],y=site.access[1];
        // Zero leaves open space in the forecourt.
        const int palette[][4]={{Garden,Hedge,Bench,Garden},{0,Bench,Recycling,Garden},
            {0,Recycling,0,Hedge},{Bench,Garden,Hedge,Recycling}};
        const int theme=zone>=0 && zone<3?zone:3;
        int placed=0;
        // Try the frontage first, then fill the rest of the forecourt.
        for(int n=0;n<48 && placed<6;++n) {
            const int span=n<12?3:5;
            const int px=x+int(Noise(x,y,771+n*2)*(2*span+1))-span;
            const int py=y+int(Noise(x,y,772+n*2)*(2*span+1))-span;
            const int variant=(placed+int(Noise(x,y,914)*4))%4;
            const int fixture=palette[theme][variant];
            if(!fixture || place(px,py,fixture)) ++placed;
        }
        // Only mark real public stops. Neighbouring addresses can share one.
        WalkTile stop;
        if(ParkingNear(site.access,-1,stop)) {
            const int p=index(stop[0],stop[1]);
            const int d=(TrafficAt(stop)&(East|West))?1:kWorldSide;
            if(!m_Streetscape[p-d] && !m_Streetscape[p+d])
                m_Streetscape[p]=(d==1?BayX:BayY)-StreetLamp+1;
        }
    }
}

void PrototypeWorld::InitializeAlleySurfaces() {
    const auto index=[](int x,int y) {return (y+kWorldExtent)*kWorldSide+x+kWorldExtent;};
    constexpr int offsets[]={1,kWorldSide,-1,-kWorldSide};
    std::vector<unsigned char> doors(m_Terrain.size(),0);
    for(const auto& parcel:m_Buildings) {
        const int side=parcel.facingX>0?0:parcel.facingY>0?1:parcel.facingX<0?2:3;
        doors[index(parcel.x,parcel.y)]|=1u<<side;
    }
    for(const auto& site:m_Facilities) {
        const auto access=WorldContent::FacilityAccessOffset(site.type);
        const int x=site.x+access.x,y=site.y+access.y+1;
        if(std::abs(x)<=kWorldExtent && std::abs(y)<=kWorldExtent) doors[index(x,y)]|=8u;
    }

    const auto approach=[&](int cell) {return m_BuildingAccess[cell] || m_FacilityAccess[cell];};
    const auto pedestrianRoad=[&](int cell) {
        return m_Terrain[cell]==Terrain::Road && !m_RoadClasses[cell] && !m_RailTiles[cell] && !m_SidewalkTiles[cell];
    };
    const auto motorRoad=[&](int cell) {
        return (m_Terrain[cell]==Terrain::Road || m_Terrain[cell]==Terrain::Bridge) &&
            m_RoadClasses[cell] && !m_BridgeApproachPaving[cell];
    };
    m_AlleySurfaceEdges=m_AlleyLinks;
    m_AlleyDepthCm.assign(m_Terrain.size(),0);
    constexpr int maximumDepth=int(Background::AlleySurface::MaximumDepth*100.f+.5f);
    std::vector<int> paths,queue;
    for(int y=-kWorldExtent+3;y<kWorldExtent-3;++y) for(int x=-kWorldExtent+3;x<kWorldExtent-3;++x) {
        const int cell=index(x,y);
        if(motorRoad(cell) || m_Terrain[cell]==Terrain::Bridge) continue;
        const bool entrance=approach(cell) || pedestrianRoad(cell) || doors[cell];
        if(!entrance && !m_AlleySurfaceEdges[cell]) continue;
        bool atStreet=false;
        for(int edge=0;edge<4;++edge) {
            const int next=cell+offsets[edge];
            const bool road=motorRoad(next);
            atStreet=atStreet || road;
            if(!entrance) continue;
            const bool joins=doors[cell]?(doors[cell]&(1u<<edge)) && approach(next):
                road || approach(next) || pedestrianRoad(next) || (doors[next]&(1u<<((edge+2)&3)));
            if(joins) m_AlleySurfaceEdges[cell]|=1u<<edge;
        }
        if(!m_AlleySurfaceEdges[cell]) continue;
        const bool flush=atStreet || doors[cell] || m_SidewalkTiles[cell] || m_BackgroundCrossings[cell] ||
            m_BuildingFootprints[cell] || m_FacilityFootprints[cell];
        m_AlleyDepthCm[cell]=flush?0:maximumDepth;
        paths.push_back(cell);
    }
    // A group of adjoining access paths is one paved forecourt. Recessing
    // each arm independently leaves a raised square between every four arms.
    // Keep the surface links for walking, but flatten the entire shared pad.
    for(int cell:paths) {
        if(!m_AlleyLinks[cell]) m_AlleyDepthCm[cell]=0;
        const int east=cell+1,north=cell+kWorldSide,corner=north+1;
        if((m_AlleySurfaceEdges[cell]&3)==3 && (m_AlleySurfaceEdges[east]&6)==6 &&
           (m_AlleySurfaceEdges[north]&9)==9 && (m_AlleySurfaceEdges[corner]&12)==12) {
            for(int pad:{cell,east,north,corner}) m_AlleyDepthCm[pad]=0;
        }
    }
    // Street and door mouths stay flush. Lower the tread gradually away from
    // those fixed endpoints so ramps and their shared seams stay continuous.
    for(int cell:paths) {
        for(int edge=0;edge<4;++edge) if(m_AlleySurfaceEdges[cell]&(1u<<edge)) {
            const int next=cell+offsets[edge];
            if(!(m_AlleySurfaceEdges[next]&(1u<<((edge+2)&3)))) m_AlleyDepthCm[cell]=0;
        }
        if(!m_AlleyDepthCm[cell]) queue.push_back(cell);
    }
    for(size_t head=0;head<queue.size();++head) {
        const int cell=queue[head];
        const int depth=m_AlleyDepthCm[cell];
        const int nextDepth=depth+7;
        for(int edge=0;edge<4;++edge) if(m_AlleySurfaceEdges[cell]&(1u<<edge)) {
            const int next=cell+offsets[edge];
            if(!(m_AlleySurfaceEdges[next]&(1u<<((edge+2)&3))) || m_AlleyDepthCm[next]<=nextDepth) continue;
            m_AlleyDepthCm[next]=static_cast<unsigned char>(nextDepth);
            queue.push_back(next);
        }
    }
}

bool PrototypeWorld::IsOpenLotGround(int x,int y,Terrain terrain) const {
    if((terrain!=Terrain::Ruin && terrain!=Terrain::Rubble) ||
       std::abs(x)>kWorldExtent || std::abs(y)>kWorldExtent) return false;
    const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
    return !m_BlockGround[cell] && !m_BuildingFootprints[cell] && !m_FacilityFootprints[cell] &&
        !m_BuildingAccess[cell] && !m_FacilityAccess[cell] && !m_SidewalkTiles[cell];
}

bool PrototypeWorld::BridgeApproachPavingAt(int x,int y) const {
    return abs(x)<=kWorldExtent && abs(y)<=kWorldExtent &&
        m_BridgeApproachPaving[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
}

int PrototypeWorld::BuildingAt(int x,int y) const
{
    if(x<-kWorldExtent || x>kWorldExtent ||
       y<-kWorldExtent || y>kWorldExtent ||
       m_BuildingCenters.empty()) return -1;
    return m_BuildingCenters[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
}

bool PrototypeWorld::FindBuildingFrontage(int x,int y,
    int* facingX,int* facingY,int* distance,int minimumDistance,int maximumDistance) const
{
    if(GetTerrain(x,y)!=Terrain::Ruin) return false;
    // A photo facade extends past its center tile. Reserve the entire
    // immediate parcel before looking for a street-facing entrance.
    for(int ox=-1;ox<=1;++ox)
        for(int oy=-1;oy<=1;++oy)
        {
            const int px=x+ox,py=y+oy;
            const Terrain ground=GetTerrain(px,py);
            if(ground==Terrain::Road || ground==Terrain::Bridge ||
               ground==Terrain::Water || ground==Terrain::Chasm ||
               ground==Terrain::Mountain) return false;
            if(px>=-kWorldExtent && px<=kWorldExtent &&
               py>=-kWorldExtent && py<=kWorldExtent &&
               (m_FacilityFootprints[(py+kWorldExtent)*kWorldSide+px+kWorldExtent] ||
                m_FacilityAccess[(py+kWorldExtent)*kWorldSide+px+kWorldExtent])) return false;
        }
    const int directions[][2]={{-1,0},{0,-1},{1,0},{0,1}};
    int best=100000;
    bool found=false;
    for(const auto& direction:directions) {
        if(m_Layout>=WorldContent::LayoutVersion::StreetFronts && direction[0]+direction[1]>0) continue;
        for(int step=minimumDistance;step<=maximumDistance;++step)
        {
            const int px=x+direction[0]*step;
            const int py=y+direction[1]*step;
            const int frontage=(py+kWorldExtent)*kWorldSide+px+kWorldExtent;
            if(GetTerrain(px,py)!=Terrain::Road || (!m_RoadClasses[frontage] &&
                !std::binary_search(m_FormerRoadEdges.begin(),m_FormerRoadEdges.end(),frontage))) continue;
            bool open=true;
            for(int path=1;path<step;++path)
            {
                const int qx=x+direction[0]*path;
                const int qy=y+direction[1]*path;
                const Terrain ground=GetTerrain(qx,qy);
                if((m_Layout>=WorldContent::LayoutVersion::WalkableDistricts && ground==Terrain::Road) ||
                   ground==Terrain::Water || ground==Terrain::Bridge || ground==Terrain::Mountain || ground==Terrain::Chasm)
                    open=false;
                if(qx>=-kWorldExtent && qx<=kWorldExtent &&
                   qy>=-kWorldExtent && qy<=kWorldExtent &&
                   m_FacilityFootprints[(qy+kWorldExtent)*kWorldSide+
                       qx+kWorldExtent]) open=false;
            }
            if(!open) continue;
            const int perpX=-direction[1],perpY=direction[0];
            const int streetSpan=
                int(GetTerrain(px+perpX,py+perpY)==Terrain::Road)+
                int(GetTerrain(px-perpX,py-perpY)==Terrain::Road);
            const int score=step*10-streetSpan*2+
                (direction[0]+direction[1]>0?1:0);
            if(score>=best) continue;
            best=score;
            *facingX=direction[0];
            *facingY=direction[1];
            *distance=step;
            found=true;
        }
    }
    return found;
}

bool PrototypeWorld::StreetPropAt(int x,int y,
    StreetPropSpec* result) const
{
    if(x>=-kWorldExtent && x<=kWorldExtent && y>=-kWorldExtent && y<=kWorldExtent && !m_FacilityAccess.empty() &&
       m_FacilityAccess[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) return false;

    const float prominence=Noise(x,y,101);
    if(GetTerrain(x,y)!=Terrain::Rubble || prominence<.90f) return false;
    if(x>=-kWorldExtent && x<=kWorldExtent &&
       y>=-kWorldExtent && y<=kWorldExtent)
    {
        const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
        if((!m_SidewalkTiles.empty() && m_SidewalkTiles[cell]) ||
           (!m_BuildingFootprints.empty() &&
            m_BuildingFootprints[cell]) ||
           (!m_FacilityFootprints.empty() &&
            m_FacilityFootprints[cell]))
            return false;
    }
    if(x>=-kWorldExtent+1 && x<kWorldExtent &&
       y>=-kWorldExtent+1 && y<kWorldExtent &&
       !m_BuildingAccess.empty())
        for(int oy=-1;oy<=1;++oy)
            for(int ox=-1;ox<=1;++ox)
                if(m_BuildingAccess[(y+oy+kWorldExtent)*kWorldSide+x+ox+kWorldExtent] ||
                   m_FacilityAccess[(y+oy+kWorldExtent)*kWorldSide+x+ox+kWorldExtent]) return false;
    const bool curb=GetTerrain(x+1,y)==Terrain::Road ||
        GetTerrain(x-1,y)==Terrain::Road ||
        GetTerrain(x,y+1)==Terrain::Road ||
        GetTerrain(x,y-1)==Terrain::Road;
    const auto streetClass=[&](int sx,int sy) {
        if(abs(sx)>=kWorldExtent-2 || abs(sy)>=kWorldExtent-2) return 0;
        const int cell=(sy+kWorldExtent)*kWorldSide+sx+kWorldExtent;
        return int(m_RoadClasses[cell]);
    };
    int avenue=0;
    for(int distance=1;distance<=3;++distance) {
        avenue=(std::max)({avenue,streetClass(x+distance,y),streetClass(x-distance,y),
            streetClass(x,y+distance),streetClass(x,y-distance)});
    }
    if(prominence<(avenue?.916f:.978f)) return false;
    // Leave clear intervals between fixtures instead of repeating the same
    // hardware along every spare paving cell.
    for(int oy=-2;oy<=2;++oy) for(int ox=-2;ox<=2;++ox) {
        if(ox*ox+oy*oy>5 || Noise(x+ox,y+oy,101)<=prominence) continue;
        if(GetTerrain(x+ox,y+oy)==Terrain::Rubble) return false;
    }
    const float choice=Noise(x,y,103);
    StreetPropSpec spec={5,0,94.f,70.f,
        0.76f+Noise(x,y,102)*0.32f,
        Noise(x,y,105)>0.5f,0.48f,0.37f};
    if(curb && choice>0.84f)
        {spec.layer=13;spec.quadrant=0;spec.width=140.f;
         spec.height=75.f;spec.lengthRadius=1.24f;
         spec.widthRadius=0.61f;}
    else if(curb && choice>0.67f)
        {spec.quadrant=2;spec.width=118.f;spec.height=86.f;
         spec.lengthRadius=0.92f;spec.widthRadius=0.51f;}
    else if(curb && choice>0.54f)
        {spec.quadrant=3;spec.width=84.f;spec.height=144.f;
         spec.lengthRadius=0.22f;spec.widthRadius=0.22f;}
    else if(choice>0.36f)
        {spec.layer=13;spec.quadrant=2;spec.width=91.f;
         spec.height=79.f;spec.lengthRadius=0.72f;
         spec.widthRadius=0.47f;}
    if(Noise(x,y,814)>0.45f) {
        if(curb && choice>0.67f) {spec.layer=35;spec.quadrant=0;}
        else if(curb && choice>0.54f) {spec.layer=35;spec.quadrant=1;}
        else if(choice>0.36f) {spec.layer=35;spec.quadrant=3;}
        else if(choice<0.20f) {
            spec.layer=35;spec.quadrant=2;spec.width=82.f;spec.height=49.f;
            spec.lengthRadius=0.72f;spec.widthRadius=0.24f;
        }
    }
    const float physicalScale=spec.quadrant==3 && spec.layer==5?0.46f:
        (spec.layer==35 && spec.quadrant==1)?0.46f:
        (spec.layer==35 && spec.quadrant==2)?0.34f:
        (spec.layer==35 && spec.quadrant==3)?0.30f:
        (spec.layer==5 && spec.quadrant==0)?0.30f:0.52f;
    spec.width*=physicalScale*WorldContent::kStreetPropDisplayScale;
    spec.height*=physicalScale*WorldContent::kStreetPropDisplayScale;
    spec.lengthRadius*=physicalScale; spec.widthRadius*=physicalScale;
    // Tall lights belong to wider streets. Inner paved lots primarily use
    // low planters with occasional service cabinets.
    spec.futureKind=avenue?(avenue>=2 && choice<.25f?0:choice<.53f?1:choice<.82f?2:3):
        (choice<.69f?2:3);
    if(spec.futureKind==2) {
        const int district=MonitoringDistrictAt(float(x),float(y));
        if(district>=0 && WorldContent::UrbanFootprintClearance(MonitoringCityForDistrict(district),float(x),float(y),m_Layout)>=12.f)
            spec.futureKind=avenue && choice<.65f?1:3;
    }
    const float lengths[]={.12f,.1f,.5f,.22f},breadths[]={.12f,.1f,.23f,.2f};
    const float heightsMetres[]={6.f,1.f,.65f,1.6f};
    spec.lengthRadius=lengths[spec.futureKind];spec.widthRadius=breadths[spec.futureKind];
    const float length=WorldContent::TilesToMetres(spec.lengthRadius*2.f);
    const float width=WorldContent::TilesToMetres(spec.widthRadius*2.f);
    spec.width=WorldContent::ProjectedWidth(length,width);
    spec.height=WorldContent::ProjectedBuildingHeight(length,width,heightsMetres[spec.futureKind]);
    if(result) *result=spec;
    return true;
}

int PrototypeWorld::FuturePropStateAt(int x,int y) const
{
    auto stage=WorldContent::DevelopmentStage::Ruined;
    for(const auto& site:m_Facilities)
        if(abs(x-site.x)<=WorldContent::FacilityParcelRadius(site.type)+4 &&
           abs(y-site.y)<=WorldContent::FacilityParcelRadius(site.type)+4 && int(site.developmentStage)>int(stage)) stage=site.developmentStage;
    for(const auto& parcel:m_Buildings)
        if(abs(x-parcel.x)<=4 && abs(y-parcel.y)<=4 && int(parcel.developmentStage)>int(stage)) stage=parcel.developmentStage;
    return stage==WorldContent::DevelopmentStage::Ruined?0:stage==WorldContent::DevelopmentStage::Stabilized?1:2;
}
