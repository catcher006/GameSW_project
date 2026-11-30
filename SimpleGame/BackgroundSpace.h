#pragma once
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>
#include <set>

// Physical background data only: no image paths, texture layers or display scale.
namespace Background {
constexpr float kLegacyTileMeters=4.f;
struct Point {float x,y,z;};
struct Rect {float minX,minY,maxX,maxY;};
enum class Role {Ground,Paving,Road,WhitePaint,YellowPaint,Curb,Water,Shore,Boundary,Trunk,Canopy,LampPole,LampHead,Dirt,Gravel,Guardrail,Rock,Metal,Joint,Guidance,AlleyStone,Count};
enum class Use {Walkable,Water,Solid};
enum class PropKind {Tree,Lamp,Shrub,Guardrail,Rock,Planter,StreetTree,Bollard};
struct Surface {unsigned id;Rect bounds;float height;Role role;Use use;float panelSize=0;};
struct HeightPatch {unsigned id;Rect bounds;float z00,z10,z11,z01;Role role;Use use;};
struct Road {
    unsigned id;
    Point from,to;
    float carriagewayWidth,sidewalkWidth,height,sidewalkHeight,curbWidth,laneWidth;
    int lanesPerDirection;
    float drainWidth=0;
};
struct WaterArea {unsigned id;Rect bounds;float surfaceHeight,bedHeight;};
struct Boundary {unsigned id;Rect bounds;int firstCity,secondCity;};
struct Prop {unsigned id;PropKind kind;Point position,size,collisionSize;bool blocksWalking;};
struct Space {
    Rect bounds;
    std::vector<Surface> surfaces;
    std::vector<Road> roads;
    std::vector<WaterArea> water;
    std::vector<Boundary> boundaries;
    std::vector<Prop> props;
    std::vector<HeightPatch> heights;
};
inline bool Contains(Rect r,float x,float y) {return x>=r.minX && x<=r.maxX && y>=r.minY && y<=r.maxY;}
inline void CheckRect(Rect r) {
    if(!std::isfinite(r.minX) || !std::isfinite(r.minY) || !std::isfinite(r.maxX) || !std::isfinite(r.maxY) ||
        r.minX>=r.maxX || r.minY>=r.maxY) throw std::invalid_argument("Invalid background area");
}
inline void Validate(const Space& s) {
    CheckRect(s.bounds);
    std::set<unsigned> ids;
    auto unique=[&](unsigned id) {if(!ids.insert(id).second) throw std::invalid_argument("Duplicate background feature ID");};
    for(const auto& p:s.surfaces) unique(p.id);
    for(const auto& r:s.roads) unique(r.id);
    for(const auto& w:s.water) unique(w.id);
    for(const auto& b:s.boundaries) unique(b.id);
    for(const auto& p:s.props) unique(p.id);
    for(const auto& p:s.heights) unique(p.id);
    for(const auto& p:s.surfaces) {CheckRect(p.bounds);if(!std::isfinite(p.height+p.panelSize) ||
        (p.panelSize!=0 && (p.panelSize<.5f || p.panelSize>4))) throw std::invalid_argument("Invalid ground height/panel size");}
    for(const auto& r:s.roads) {
        const float dx=r.to.x-r.from.x,dy=r.to.y-r.from.y;
        if(!std::isfinite(dx) || !std::isfinite(dy) || dx*dx+dy*dy<=0 ||
            !std::isfinite(r.carriagewayWidth) || r.carriagewayWidth<=0 ||
            !std::isfinite(r.sidewalkWidth) || r.sidewalkWidth<0 ||
            !std::isfinite(r.height) || !std::isfinite(r.sidewalkHeight) || r.sidewalkHeight<r.height ||
            !std::isfinite(r.from.x+r.from.y+r.from.z+r.to.x+r.to.y+r.to.z+r.curbWidth+r.laneWidth) ||
            r.curbWidth<0 || r.curbWidth>r.sidewalkWidth || r.lanesPerDirection<1 ||
            r.laneWidth<=0 || r.laneWidth*2*r.lanesPerDirection>r.carriagewayWidth ||
            !std::isfinite(r.drainWidth) || r.drainWidth<0 || r.drainWidth>1 || r.drainWidth+r.curbWidth>r.sidewalkWidth)
            throw std::invalid_argument("Invalid road profile");
    }
    for(const auto& w:s.water) {CheckRect(w.bounds);if(!std::isfinite(w.surfaceHeight) || !std::isfinite(w.bedHeight) || w.bedHeight>w.surfaceHeight) throw std::invalid_argument("Invalid water level");}
    for(const auto& b:s.boundaries) CheckRect(b.bounds);
    for(const auto& p:s.heights) {
        CheckRect(p.bounds);
        if(!std::isfinite(p.z00+p.z10+p.z11+p.z01) || std::abs(p.z00+p.z11-p.z10-p.z01)>.0001f)
            throw std::invalid_argument("Terrain patch requires a finite planar slope");
    }
    for(const auto& p:s.props) if(p.size.x<=0 || p.size.y<=0 || p.size.z<=0 ||
        p.collisionSize.x<0 || p.collisionSize.y<0 || p.collisionSize.z<0 ||
        !std::isfinite(p.size.x+p.size.y+p.size.z+p.position.x+p.position.y+p.position.z+
            p.collisionSize.x+p.collisionSize.y+p.collisionSize.z)) throw std::invalid_argument("Invalid background prop");
}
inline float PatchHeight(const HeightPatch& p,float x,float y) {
    const float u=(x-p.bounds.minX)/(p.bounds.maxX-p.bounds.minX),v=(y-p.bounds.minY)/(p.bounds.maxY-p.bounds.minY);
    return u>=v?p.z00+(p.z10-p.z00)*u+(p.z11-p.z10)*v:
        p.z00+(p.z11-p.z01)*u+(p.z01-p.z00)*v;
}
struct GroundSample {bool found;float height;Use use;};
inline GroundSample Sample(const Space& s,float x,float y) {
    if(!Contains(s.bounds,x,y)) return {false,0,Use::Solid};
    GroundSample result={false,0,Use::Solid};
    for(const auto& p:s.surfaces) if(Contains(p.bounds,x,y)) result={true,p.height,p.use};
    for(const auto& p:s.heights) if(Contains(p.bounds,x,y)) result={true,PatchHeight(p,x,y),p.use};
    for(const auto& r:s.roads) {
        const float dx=r.to.x-r.from.x,dy=r.to.y-r.from.y,length=std::sqrt(dx*dx+dy*dy);
        const float along=((x-r.from.x)*dx+(y-r.from.y)*dy)/length;
        const float across=std::abs(((x-r.from.x)*dy-(y-r.from.y)*dx)/length);
        if(along>=0 && along<=length && across<=r.carriagewayWidth*.5f+r.sidewalkWidth)
            result={true,across<=r.carriagewayWidth*.5f?r.height:r.sidewalkHeight,Use::Walkable};
    }
    // At intersections a carriageway takes priority over another road's sidewalk.
    for(const auto& r:s.roads) {
        const float dx=r.to.x-r.from.x,dy=r.to.y-r.from.y,length=std::sqrt(dx*dx+dy*dy);
        const float along=((x-r.from.x)*dx+(y-r.from.y)*dy)/length;
        const float across=std::abs(((x-r.from.x)*dy-(y-r.from.y)*dx)/length);
        if(along>=0 && along<=length && across<=r.carriagewayWidth*.5f) result={true,r.height,Use::Walkable};
    }
    for(const auto& w:s.water) if(Contains(w.bounds,x,y)) result={true,w.surfaceHeight,Use::Water};
    return result;
}
inline bool WalkableAt(const Space& s,float x,float y) {
    const auto ground=Sample(s,x,y);if(!ground.found || ground.use!=Use::Walkable) return false;
    for(const auto& p:s.props) if(p.blocksWalking && std::abs(x-p.position.x)<p.collisionSize.x*.5f && std::abs(y-p.position.y)<p.collisionSize.y*.5f) return false;
    return true;
}
inline Space CameraStudySpace() {
    Space s;s.bounds={-25,-25,25,25};
    s.surfaces={{1,s.bounds,0,Role::Ground,Use::Walkable},
        {2,{-22,-22,22,22},.015f,Role::Paving,Use::Walkable}};
    s.roads={{10,{-25,0,.04f},{25,0,.04f},12,2,.04f,.19f,.2f,3.25f,1},
        {11,{0,-25,.04f},{0,25,.04f},12,2,.04f,.19f,.2f,3.25f,1}};
    s.props={{20,PropKind::Tree,{-17,12,.04f},{3.4f,3.4f,6.2f},{.32f,.32f,3.2f},true},
        {21,PropKind::Tree,{-11,18,.04f},{3.4f,3.4f,6.2f},{.32f,.32f,3.2f},true},
        {22,PropKind::Tree,{17,-15,.04f},{3.4f,3.4f,6.2f},{.32f,.32f,3.2f},true},
        {30,PropKind::Lamp,{-7,-9,.03f},{1.3f,.22f,5.18f},{.2f,.2f,5},true},
        {31,PropKind::Lamp,{7,9,.03f},{1.3f,.22f,5.18f},{.2f,.2f,5},true}};
    return s;
}
inline Space ValidationSpace() {
    Space s;s.bounds={-36,-28,36,28};
    s.surfaces={{101,s.bounds,0,Role::Ground,Use::Walkable},
        {102,{-36,-28,-24,14},0,Role::Paving,Use::Walkable},
        {103,{24,-28,36,14},0,Role::Paving,Use::Walkable},
        {104,{-24,-24,-10,-14},0,Role::Dirt,Use::Walkable},
        {105,{10,-24,24,-14},0,Role::Gravel,Use::Walkable},
        {106,{-36,11,36,14},0,Role::Paving,Use::Walkable},
        {107,{-36,14,36,16},0,Role::Gravel,Use::Walkable}};
    s.roads={{110,{-36,-8,.04f},{36,-8,.04f},12,2,.04f,.19f,.2f,3.25f,1},
        {111,{0,-28,.04f},{0,11,.04f},12,2,.04f,.19f,.2f,3.25f,1}};
    s.heights={{160,{-36,16,36,20},0,0,-1.4f,-1.4f,Role::Shore,Use::Walkable}};
    // Water starts where the bank reaches the same elevation: no vertical gap.
    s.water={{170,{-36,16+4*1.1f/1.4f,36,28},-1.1f,-2.5f}};
    // Boundary is administrative metadata; its elements are separate physical surfaces.
    s.boundaries={{180,{-24,-28,24,16},0,1}};
    s.props={{120,PropKind::Tree,{-19,3,0},{3.4f,3.4f,6.2f},{.32f,.32f,3.2f},true},
        {121,PropKind::Tree,{-13,-19,0},{3.4f,3.4f,6.2f},{.32f,.32f,3.2f},true},
        {122,PropKind::Tree,{18,4,0},{3.4f,3.4f,6.2f},{.32f,.32f,3.2f},true},
        {130,PropKind::Lamp,{-7,-17,.03f},{1.3f,.22f,5.18f},{.2f,.2f,5},true},
        {131,PropKind::Lamp,{7,9,.03f},{1.3f,.22f,5.18f},{.2f,.2f,5},true},
        {140,PropKind::Guardrail,{-20,14.8f,0},{24,.15f,1.0f},{24,.15f,1.0f},true},
        {141,PropKind::Guardrail,{20,14.8f,0},{24,.15f,1.0f},{24,.15f,1.0f},true},
        {150,PropKind::Shrub,{-26,8,0},{2.4f,1.6f,.9f},{0,0,0},false},
        {151,PropKind::Shrub,{26,8,0},{2.4f,1.6f,.9f},{0,0,0},false},
        {152,PropKind::Rock,{-27,15,.0f},{1.2f,.8f,.5f},{1.2f,.8f,.5f},true},
        {153,PropKind::Rock,{29,15,0},{1.6f,1.0f,.65f},{1.6f,1.0f,.65f},true}};
    return s;
}
inline Space FutureStreetSpace() {
    Space s;s.bounds={-36,-28,36,28};
    s.surfaces={{201,s.bounds,0,Role::Ground,Use::Walkable},
        {202,s.bounds,.19f,Role::Paving,Use::Walkable,2}};
    s.roads={{210,{-36,-4,.04f},{36,-4,.04f},12,6,.04f,.19f,.2f,3.25f,1,.4f},
        {211,{0,-28,.04f},{0,28,.04f},12,6,.04f,.19f,.2f,3.25f,1,.4f}};
    unsigned id=220;
    for(float x:{-25.f,25.f}) for(float y:{-21.f,17.f}) {
        // Raised planted beds are solid; paving remains an unobstructed walking route.
        s.surfaces.push_back({id++,{x-6.88f,y-2.88f,x+6.88f,y+2.88f},.39f,Role::Ground,Use::Solid});
        s.props.push_back({id++,PropKind::Planter,{x,y,.19f},{14,6,.2f},{14,6,.2f},true});
        for(float offset:{-4.f,4.f}) {
            s.props.push_back({id++,PropKind::StreetTree,{x+offset,y,.39f},{5,4.5f,7.8f},{.42f,.42f,3.2f},true});
            s.props.push_back({id++,PropKind::Shrub,{x+offset,y-1.8f,.39f},{2.8f,1.2f,.65f},{0,0,0},false});
        }
    }
    s.props.push_back({id++,PropKind::Lamp,{-13,-15,.19f},{2.2f,.24f,7.2f},{.22f,.22f,7},true});
    s.props.push_back({id++,PropKind::Lamp,{13,7,.19f},{2.2f,.24f,7.2f},{.22f,.22f,7},true});
    for(float x:{-8.f,8.f}) for(float y:{-13.f,5.f})
        s.props.push_back({id++,PropKind::Bollard,{x,y,.19f},{.24f,.24f,1.0f},{.24f,.24f,1},true});
    return s;
}
}
