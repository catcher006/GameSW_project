#pragma once

#include "JunctionGround.h"
#include <algorithm>
#include <cmath>

namespace Background {

// The existing span has one station's longitudinal extent, with a separate
// pair of shoulder coordinates at each end. Preserve those edges and reuse
// the same surface and service belts the land road uses.
inline void AppendBridgeRoad(RenderMesh& mesh,const float (&corners)[8],int originX,int originY,
    unsigned seed,WorldContent::DevelopmentStage stage,bool detailed,bool powered,unsigned shoulderSides) {
    const bool alongX=corners[0]==corners[2];
    const int axis=alongX?0:1,across=1-axis;
    const float start=corners[4+axis],end=corners[axis];
    const float lowStart=corners[4+across],highStart=corners[6+across];
    const float lowEnd=corners[2+across],highEnd=corners[across];
    if(start>=end || lowStart>=highStart || lowEnd>=highEnd) return;

    const int axisOrigin=alongX?originX:originY,sideOrigin=alongX?originY:originX;
    const int firstSide=int(std::lround((lowStart+lowEnd)*.5f+.5f));
    const int columns=(std::max)(1,int(std::lround((highStart-lowStart+highEnd-lowEnd)*.5f)));
    const float nominalStart=(firstSide-sideOrigin)*4.f-2.f;
    const float axisStart=(start-axisOrigin)*4.f,axisEnd=(end-axisOrigin)*4.f;
    const int station=int(std::lround((start+end)*.5f));
    const auto appearance=detailed?JunctionPilotAppearance():FutureStreetAppearance();
    const auto road=appearance.For(Role::Road);
    const auto metal=appearance.For(Role::Metal);
    const size_t firstVertex=mesh.vertices.size();

    if(detailed) {
        for(int column=0;column<columns;++column) {
            const float low=nominalStart+column*4.f,high=low+4.f;
            const Rect bounds=alongX?Rect{axisStart,low,axisEnd,high}:Rect{low,axisStart,high,axisEnd};
            const int x=alongX?station:firstSide+column,y=alongX?firstSide+column:station;
            const unsigned id=unsigned(x*73856093u)^unsigned(y*19349663u)^seed;
            unsigned neighbors=15u;
            if(column==0 && (shoulderSides&2u)) neighbors&=~(alongX?8u:4u);
            if(column==columns-1 && (shoulderSides&1u)) neighbors&=~(alongX?2u:1u);
            JunctionGround::AppendTile(mesh,{bounds,originX,originY,id,0u,neighbors,true,false,false,false,
                stage,alongX,powered});
        }
    } else {
        // The comparison renderer keeps the same legacy finish as its adjacent roads.
        Look look=road;
        const bool advanced=stage==WorldContent::DevelopmentStage::Advanced;
        look.cell=advanced?20:stage==WorldContent::DevelopmentStage::Restored?17:16;
        look.normalStrength=advanced?0.f:.35f;
        const float nominalEnd=nominalStart+columns*4.f;
        const Rect bounds=alongX?Rect{axisStart,nominalStart,axisEnd,nominalEnd}:
            Rect{nominalStart,axisStart,nominalEnd,axisEnd};
        const Point quad[]={{bounds.minX,bounds.minY,0.f},{bounds.maxX,bounds.minY,0.f},
            {bounds.maxX,bounds.maxY,0.f},{bounds.minX,bounds.maxY,0.f}};
        for(int point:{0,1,2,0,2,3})
            mesh.vertices.push_back({{quad[point].x,quad[point].y,quad[point].z},{0.f,0.f,1.f},look.color.x,look.color.y,look.color.z,1.f,
                0.f,0.f,float(look.cell),look.roughness,look.normalStrength,look.detailMeters,look.metallic});
    }

    for(size_t i=firstVertex;i<mesh.vertices.size();++i) {
        auto& vertex=mesh.vertices[i];
        const float longitudinal=alongX?vertex.position.x:vertex.position.y;
        float& lateral=alongX?vertex.position.y:vertex.position.x;
        const float t=(longitudinal-axisStart)/(axisEnd-axisStart);
        const float widthRatio=(lateral-nominalStart)/(columns*4.f);
        const float low=lowStart+(lowEnd-lowStart)*t,high=highStart+(highEnd-highStart)*t;
        lateral=(low+(high-low)*widthRatio-sideOrigin)*4.f;
        if((detailed && vertex.material==float(road.cell)) || !detailed) {
            // Asphalt samples absolute metres on both bridge and approach.
            vertex.u=(vertex.position.x+originX*4.f)/road.repeatMeters;
            vertex.v=(vertex.position.y+originY*4.f)/road.repeatMeters;
        } else if(vertex.material==float(metal.cell)) {
            vertex.u=(vertex.position.x+originX*4.f)/metal.repeatMeters;
            vertex.v=(vertex.position.y+originY*4.f)/metal.repeatMeters;
        }
    }
    mesh.layers.resize(mesh.vertices.size()/3,3);
}

namespace BridgeDetail {
inline void AppendBox(RenderMesh& mesh,bool alongX,int originX,int originY,
    float start,float end,float low,float high,float bottom,float top,const Look& look,int layer,
    float origin=0.f,float lowSlope=0.f,float highSlope=0.f) {
    const float x0=alongX?start:low,x1=alongX?end:high,y0=alongX?low:start,y1=alongX?high:end;
    Point p[]={{x0,y0,bottom},{x1,y0,bottom},{x1,y1,bottom},{x0,y1,bottom},
        {x0,y0,top},{x1,y0,top},{x1,y1,top},{x0,y1,top}};
    for(auto& point:p) {
        float& side=alongX?point.y:point.x;
        const float station=alongX?point.x:point.y;
        side+=(station-origin)*(side==low?lowSlope:highSlope);
    }
    const auto face=[&](int i,int j,int k,int l,Point n) {
        const Point uvAxis=n;
        const float lateralNormal=alongX?n.y:n.x;
        if(lateralNormal!=0.f) {
            const float tilt=lateralNormal>0.f?highSlope:lowSlope;
            (alongX?n.x:n.y)=-tilt*lateralNormal;
            const float scale=1.f/std::sqrt(1.f+tilt*tilt);
            n.x*=scale;n.y*=scale;
        }
        for(int index:{i,j,k,i,k,l}) {
            const auto point=p[index];
            const float u=(uvAxis.x==0.f?point.x+originX*4.f:point.y+originY*4.f)/look.repeatMeters;
            const float v=(uvAxis.z==0.f?point.z:point.y+originY*4.f)/look.repeatMeters;
            mesh.vertices.push_back({{point.x,point.y,point.z},{n.x,n.y,n.z},
                look.color.x,look.color.y,look.color.z,1.f,u,v,float(look.cell),
                look.roughness,look.normalStrength,look.detailMeters,look.metallic});
        }
        mesh.layers.insert(mesh.layers.end(),2,layer);
    };
    face(0,1,5,4,{0.f,-1.f,0.f});
    face(1,2,6,5,{1.f,0.f,0.f});
    face(2,3,7,6,{0.f,1.f,0.f});
    face(3,0,4,7,{-1.f,0.f,0.f});
    face(4,5,6,7,{0.f,0.f,1.f});
}
}

// Continue the kerb across a clipped shore tile where the approach has no sidewalk.
inline void AppendBridgeApproachCurb(RenderMesh& mesh,bool alongX,int station,float edge,int outward,int originX,int originY) {
    const float middle=(station-(alongX?originX:originY))*4.f;
    const float boundary=(edge-(alongX?originY:originX))*4.f;
    const float outer=boundary+outward*.22f;
    const auto concrete=JunctionPilotAppearance().For(Role::Curb);
    BridgeDetail::AppendBox(mesh,alongX,originX,originY,middle-2.f,middle+2.f,(std::min)(boundary,outer),
        (std::max)(boundary,outer),-.26f,.205f,concrete,4);
}

// Road level is shared with the approaches. Build slab depth, bearings and
// parapets around that datum so the vehicle surface can run through flat.
inline void AppendBridgeStructure(RenderMesh& mesh,const float (&corners)[8],int originX,int originY,
    unsigned shoulderSides,bool wet,bool pier,bool joint) {
    const bool alongX=corners[0]==corners[2];
    const int axis=alongX?0:1,across=1-axis;
    const int axisOrigin=alongX?originX:originY,sideOrigin=alongX?originY:originX;
    const float start=(corners[4+axis]-axisOrigin)*4.f,end=(corners[axis]-axisOrigin)*4.f;
    const float low=(corners[4+across]-sideOrigin)*4.f,high=(corners[6+across]-sideOrigin)*4.f;
    const float lowEnd=(corners[2+across]-sideOrigin)*4.f,highEnd=(corners[across]-sideOrigin)*4.f;
    if(start>=end || high-low<2.f || highEnd-lowEnd<2.f) return;
    const float lowSlope=(lowEnd-low)/(end-start),highSlope=(highEnd-high)/(end-start);
    const auto appearance=JunctionPilotAppearance();
    Look concrete=appearance.For(Role::Curb),steel=appearance.For(Role::Metal),rubber=appearance.For(Role::Joint);
    concrete.color={.69f,.68f,.64f};
    concrete.roughness=.75f;
    concrete.repeatMeters=2.6f;
    steel.color={.68f,.72f,.74f};
    Look girder=concrete;
    girder.color={.53f,.55f,.54f};
    const auto box=[&](float a,float b,float c,float d,float bottom,float top,const Look& look,int layer,float leftSlope,float rightSlope) {
        BridgeDetail::AppendBox(mesh,alongX,originX,originY,a,b,c,d,bottom,top,look,layer,start,leftSlope,rightSlope);
    };
    const float middle=(start+end)*.5f;
    if(wet) {
        box(start,end,low+.19f,high-.19f,-1.03f,-.24f,girder,1,lowSlope,highSlope);
        box(start,end,low+.025f,high-.025f,-.37f,-.045f,concrete,1,lowSlope,highSlope);
        if(pier) {
            for(int side:{0,1}) {
                const float bearing=side?high-2.f:low+2.f;
                const float slope=side?highSlope:lowSlope;
                box(middle-.72f,middle+.72f,bearing-.78f,bearing+.78f,-3.85f,-1.47f,concrete,1,slope,slope);
                box(middle-1.05f,middle+1.05f,bearing-1.66f,bearing+1.66f,-1.48f,-1.07f,concrete,1,slope,slope);
                box(middle-.38f,middle+.38f,bearing-.54f,bearing+.54f,-1.085f,-.97f,rubber,1,slope,slope);
                if(high-low<5.f) break;
            }
        }
    }
    for(unsigned side:{1u,2u}) {
        if(!(shoulderSides&side)) continue;
        const float slope=side==1u?highSlope:lowSlope;
        const float edge=side==1u?high-.15f:low+.15f;
        box(start,end,edge-.13f,edge+.13f,-.10f,.40f,concrete,4,slope,slope);
        box(start,end,edge-.072f,edge+.072f,.92f,1.04f,steel,4,slope,slope);
        box(middle-.062f,middle+.062f,edge-.065f,edge+.065f,.38f,.94f,steel,4,slope,slope);
    }
    if(joint) {
        box(middle-.055f,middle+.055f,low+.40f,high-.40f,.002f,.018f,rubber,4,lowSlope,highSlope);
        box(middle-.089f,middle-.055f,low+.40f,high-.40f,.002f,.024f,steel,4,lowSlope,highSlope);
        box(middle+.055f,middle+.089f,low+.40f,high-.40f,.002f,.024f,steel,4,lowSlope,highSlope);
    }
}

}
