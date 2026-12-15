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
            L"주행 가능 "+std::to_wstring(int(m_Cars[closest].rangeMetres))+L" m",Shuttle);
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
