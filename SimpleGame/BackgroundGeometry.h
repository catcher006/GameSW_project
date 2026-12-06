#pragma once
#include "BackgroundSpace.h"
#include <algorithm>

// Temporary mesh adapter. It never reads a texture, color or camera setting.
namespace Background {
struct Triangle {Point points[3],normal;Role role;unsigned sourceId;};
using Mesh=std::vector<Triangle>;
inline void Face(Mesh& out,Point a,Point b,Point c,Point d,Point normal,Role role,unsigned id) {
    out.push_back({{a,b,c},normal,role,id});out.push_back({{a,c,d},normal,role,id});
}
inline void Floor(Mesh& out,Rect r,float z,Role role,unsigned id) {
    if(r.minX>=r.maxX || r.minY>=r.maxY) return;
    // Match the existing world's four-metre ground granularity. It also gives
    // screen-space composition a fair chance to order broad overlapping areas.
    for(float y=r.minY;y<r.maxY;y+=kLegacyTileMeters) for(float x=r.minX;x<r.maxX;x+=kLegacyTileMeters) {
        const float X=(std::min)(x+kLegacyTileMeters,r.maxX),Y=(std::min)(y+kLegacyTileMeters,r.maxY);
        Face(out,{x,y,z},{X,y,z},{X,Y,z},{x,Y,z},{0,0,1},role,id);
    }
}
inline void TriangleFace(Mesh& out,Point a,Point b,Point c,Role role,unsigned id) {
    const Point u={b.x-a.x,b.y-a.y,b.z-a.z},v={c.x-a.x,c.y-a.y,c.z-a.z};
    Point n={u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
    const float length=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
    if(!(length>0.f)) return;
    n={n.x/length,n.y/length,n.z/length};
    out.push_back({{a,b,c},n,role,id});
}
inline void Block(Mesh& out,Rect r,float z,float height,Role role,unsigned id) {
    float x=r.minX,y=r.minY,X=r.maxX,Y=r.maxY,Z=z+height;
    Face(out,{x,y,z},{X,y,z},{X,y,Z},{x,y,Z},{0,-1,0},role,id);
    Face(out,{X,y,z},{X,Y,z},{X,Y,Z},{X,y,Z},{1,0,0},role,id);
    Face(out,{X,Y,z},{x,Y,z},{x,Y,Z},{X,Y,Z},{0,1,0},role,id);
    Face(out,{x,Y,z},{x,y,z},{x,y,Z},{x,Y,Z},{-1,0,0},role,id);Floor(out,r,Z,role,id);
}
inline std::vector<Rect> Exclude(Rect r,Rect hole) {
    const float x=(std::max)(r.minX,hole.minX),y=(std::max)(r.minY,hole.minY),
        X=(std::min)(r.maxX,hole.maxX),Y=(std::min)(r.maxY,hole.maxY);
    if(x>=X || y>=Y) return {r};
    std::vector<Rect> result;
    for(Rect piece:std::initializer_list<Rect>{{r.minX,r.minY,x,r.maxY},{X,r.minY,r.maxX,r.maxY},
        {x,r.minY,X,y},{x,Y,X,r.maxY}}) if(piece.minX<piece.maxX && piece.minY<piece.maxY) result.push_back(piece);
    return result;
}
inline std::vector<std::pair<float,float>> StreetParts(const Space& s,const Road& road,float margin) {
    const bool alongX=road.from.y==road.to.y;
    const float lo=(std::min)(alongX?road.from.x:road.from.y,alongX?road.to.x:road.to.y),
        hi=(std::max)(alongX?road.from.x:road.from.y,alongX?road.to.x:road.to.y),center=alongX?road.from.y:road.from.x;
    std::vector<std::pair<float,float>> parts={{lo,hi}};
    for(const auto& other:s.roads) {
        if(other.id==road.id || (other.from.y==other.to.y)==alongX) continue;
        const float at=alongX?other.from.x:other.from.y;
        const float crossLo=(std::min)(alongX?other.from.y:other.from.x,alongX?other.to.y:other.to.x),
            crossHi=(std::max)(alongX?other.from.y:other.from.x,alongX?other.to.y:other.to.x);
        if(at<=lo || at>=hi || center<crossLo || center>crossHi) continue;
        std::vector<std::pair<float,float>> remaining;
        const float a=at-other.carriagewayWidth*.5f-margin,b=at+other.carriagewayWidth*.5f+margin;
        for(const auto& p:parts) {
            if(b<=p.first || a>=p.second) remaining.push_back(p);
            else {if(a>p.first) remaining.push_back({p.first,a});if(b<p.second) remaining.push_back({b,p.second});}
        }parts=std::move(remaining);
    }return parts;
}
inline Rect StreetRect(const Road& road,float a,float b,float c,float d) {
    const bool alongX=road.from.y==road.to.y;const float center=alongX?road.from.y:road.from.x;
    return alongX?Rect{a,center+c,b,center+d}:Rect{center+c,a,center+d,b};
}
inline void PanelFloor(Mesh& out,Rect r,float height,float module,unsigned id) {
    Floor(out,r,height-.035f,Role::Joint,id);
    // True 3.5cm slab depth and 2cm recessed joints, anchored to world metres.
    for(float y=std::floor(r.minY/module)*module;y<r.maxY;y+=module)
        for(float x=std::floor(r.minX/module)*module;x<r.maxX;x+=module) {
            Rect panel={(std::max)(x+.01f,r.minX),(std::max)(y+.01f,r.minY),
                (std::min)(x+module-.01f,r.maxX),(std::min)(y+module-.01f,r.maxY)};
            if(panel.minX<panel.maxX && panel.minY<panel.maxY) Block(out,panel,height-.035f,.035f,Role::Paving,id);
        }
}
inline Mesh BuildGroundMesh(const Space& s) {
    Validate(s);Mesh out;
    for(size_t index=0;index<s.surfaces.size();index++) {
        const auto& p=s.surfaces[index];
        std::vector<Rect> pieces={p.bounds};
        auto cut=[&](Rect hole) {
            std::vector<Rect> remaining;
            for(Rect piece:pieces) {auto split=Exclude(piece,hole);remaining.insert(remaining.end(),split.begin(),split.end());}
            pieces=std::move(remaining);
        };
        for(size_t later=index+1;later<s.surfaces.size();later++) cut(s.surfaces[later].bounds);
        for(const auto& p:s.heights) cut(p.bounds);
        for(const auto& w:s.water) cut(w.bounds);
        if(p.panelSize>0) for(const auto& road:s.roads) {
            const float half=road.carriagewayWidth*.5f;
            for(const auto& part:StreetParts(s,road,0)) cut(StreetRect(road,part.first,part.second,-half,half));
            // Include the central crossing in the carriageway cutout.
            const float lo=(std::min)(road.from.y==road.to.y?road.from.x:road.from.y,road.from.y==road.to.y?road.to.x:road.to.y),
                hi=(std::max)(road.from.y==road.to.y?road.from.x:road.from.y,road.from.y==road.to.y?road.to.x:road.to.y);
            cut(StreetRect(road,lo,hi,-half,half));
            if(road.drainWidth>0) for(const auto& part:StreetParts(s,road,road.curbWidth+road.drainWidth)) for(int side:{-1,1}) {
                const float a=side<0?-half-road.curbWidth-road.drainWidth:half,
                    b=side<0?-half:half+road.curbWidth+road.drainWidth;
                cut(StreetRect(road,part.first,part.second,a,b));
            }
        }
        for(Rect piece:pieces) if(p.panelSize>0) PanelFloor(out,piece,p.height,p.panelSize,p.id);
            else Floor(out,piece,p.height,p.role,p.id);
    }
    for(const auto& p:s.heights) {
        std::vector<Rect> pieces={p.bounds};
        for(const auto& w:s.water) {
            std::vector<Rect> remaining;
            for(Rect r:pieces) {auto split=Exclude(r,w.bounds);remaining.insert(remaining.end(),split.begin(),split.end());}
            pieces=std::move(remaining);
        }
        for(Rect r:pieces) for(float y=r.minY;y<r.maxY;y+=kLegacyTileMeters) for(float x=r.minX;x<r.maxX;x+=kLegacyTileMeters) {
            const float X=(std::min)(x+kLegacyTileMeters,r.maxX),Y=(std::min)(y+kLegacyTileMeters,r.maxY);
            Point a={x,y,PatchHeight(p,x,y)},b={X,y,PatchHeight(p,X,y)},
                c={X,Y,PatchHeight(p,X,Y)},d={x,Y,PatchHeight(p,x,Y)};
            TriangleFace(out,a,b,c,p.role,p.id);TriangleFace(out,a,c,d,p.role,p.id);
        }
    }
    for(const auto& w:s.water) {Floor(out,w.bounds,w.bedHeight,Role::Shore,w.id);Floor(out,w.bounds,w.surfaceHeight,Role::Water,w.id);}
    // An administrative boundary does not add a floating overlay across water/roads.
    // First adapter handles flat, axis-aligned straight roads and their crossings.
    // Curves, sloped bridges and bank meshes need a later geometry adapter.
    for(const auto& road:s.roads) {
        const bool alongX=road.from.y==road.to.y;
        if(!alongX && road.from.x!=road.to.x) throw std::invalid_argument("Preview road adapter requires axis-aligned roads");
        if(road.from.z!=road.height || road.to.z!=road.height) throw std::invalid_argument("Preview road adapter requires flat roads");
        const float lo=(std::min)(alongX?road.from.x:road.from.y,alongX?road.to.x:road.to.y),
            hi=(std::max)(alongX?road.from.x:road.from.y,alongX?road.to.x:road.to.y),
            center=alongX?road.from.y:road.from.x,half=road.carriagewayWidth*.5f;
        auto rectangle=[&](float a,float b,float c,float d) {return alongX?Rect{a,center+c,b,center+d}:Rect{center+c,a,center+d,b};};
        Floor(out,rectangle(lo,hi,-half,half),road.height,Role::Road,road.id);
        std::vector<std::pair<float,float>> junctions;
        for(const auto& other:s.roads) {
            if(other.id==road.id || (other.from.y==other.to.y)==alongX) continue;
            const float at=alongX?other.from.x:other.from.y;
            const float crossLo=(std::min)(alongX?other.from.y:other.from.x,alongX?other.to.y:other.to.x),
                crossHi=(std::max)(alongX?other.from.y:other.from.x,alongX?other.to.y:other.to.x);
            if(at>lo && at<hi && center>=crossLo && center<=crossHi)
                junctions.push_back({at,other.carriagewayWidth*.5f});
        }
        auto intervals=[&](float margin) {
            std::vector<std::pair<float,float>> parts={{lo,hi}};
            for(const auto& j:junctions) {
                std::vector<std::pair<float,float>> remaining;
                const float a=j.first-j.second-margin,b=j.first+j.second+margin;
                for(const auto& p:parts) {
                    if(b<=p.first || a>=p.second) remaining.push_back(p);
                    else {if(a>p.first) remaining.push_back({p.first,a});if(b<p.second) remaining.push_back({b,p.second});}
                }parts=std::move(remaining);
            }return parts;
        };
        for(const auto& part:intervals(road.drainWidth>0?road.curbWidth+road.drainWidth:road.sidewalkWidth)) for(int side:{-1,1}) {
            float a=side<0?-half-road.sidewalkWidth:half,b=side<0?-half:half+road.sidewalkWidth;
            // The curb owns its top surface; paving must not occupy the same plane.
            if(road.drainWidth==0) Floor(out,rectangle(part.first,part.second,side<0?a:a+road.curbWidth,
                side<0?b-road.curbWidth:b),road.sidewalkHeight,Role::Paving,road.id);
            float curbA=side<0?-half-road.curbWidth:half,curbB=side<0?-half:half+road.curbWidth;
            if(road.curbWidth>0) Block(out,rectangle(part.first,part.second,curbA,curbB),road.height,
                road.sidewalkHeight-road.height,Role::Curb,road.id);
            if(road.drainWidth>0) {
                const float inner=side<0?-half-road.curbWidth-road.drainWidth:half+road.curbWidth,
                    outer=inner+road.drainWidth;
                Floor(out,rectangle(part.first,part.second,inner,outer),road.sidewalkHeight-.07f,Role::Joint,road.id);
                for(float edge:{inner,outer-.035f}) Block(out,rectangle(part.first,part.second,edge,edge+.035f),road.sidewalkHeight-.07f,.07f,Role::Metal,road.id);
                for(float a=part.first;a<part.second;a+=.18f)
                    Block(out,rectangle(a,(std::min)(a+.05f,part.second),inner+.035f,outer-.035f),road.sidewalkHeight-.025f,.025f,Role::Metal,road.id);
                for(float a=part.first+.7f;a+1<part.second;a+=4)
                    Floor(out,rectangle(a,a+.65f,side<0?-half+.3f:half-.36f,side<0?-half+.36f:half-.3f),road.height+.005f,Role::Guidance,road.id);
            }
        }
        for(const auto& part:intervals(4.2f)) for(float stripe:{-.14f,.14f})
            Floor(out,rectangle(part.first,part.second,stripe-.045f,stripe+.045f),road.height+.015f,Role::YellowPaint,road.id);
        for(const auto& j:junctions) for(int side:{-1,1}) {
            float crossA=j.first+side*(j.second+.5f),crossB=j.first+side*(j.second+3.5f);
            if(crossA>crossB) std::swap(crossA,crossB);
            if(crossA<lo || crossB>hi) continue;
            for(float stripe=-half+1.3f;stripe<half-1.f;stripe+=1.2f)
                Floor(out,rectangle(crossA,crossB,stripe,stripe+.55f),road.height+.016f,Role::WhitePaint,road.id);
            const float stop=j.first+side*(j.second+4.f);
            Floor(out,rectangle(stop-.15f,stop+.15f,side<0?-half+.6f:.5f,side<0?-.5f:half-.6f),road.height+.016f,Role::WhitePaint,road.id);
        }
    }return out;
}
}
