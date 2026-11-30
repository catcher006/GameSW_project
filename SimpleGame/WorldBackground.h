#pragma once
#include "BackgroundRenderer.h"
#include "AssetDevelopment.h"
#include "JunctionGround.h"
#include <cstdint>

// Render-only adapter. Tile topology and movement remain owned by PrototypeWorld.
namespace Background {
struct WorldTile {
    int x,y;bool road,walk,bridge,junction;
    unsigned roadEdges; // Neighbor road bits +X,+Y,-X,-Y on paving cells.
    WorldContent::DevelopmentStage stage;
    bool detailedGround=false;
    unsigned roadNeighbors=0; // Same cardinal order, including offscreen neighbors.
    bool crossing=false; // Crosswalks and approach paths keep unobstructed, unlit surfaces.
    bool roadAlongX=false;
    bool guidancePowered=false; // Physical restoration alone never supplies electricity.
    bool blockFloor=false,alley=false;
    unsigned alleyEdges=0;
    AlleySurface::Profile alleyProfile={};
    float bankFadeStart=0.f,bankFadeEnd=0.f;
};

inline RenderMesh BuildWorldBackground(const std::vector<WorldTile>& tiles,int originX,int originY,unsigned seed,
    const JunctionGround::WalkGrade& walkGrade={},
    const JunctionGround::WalkGrade& riverBankClearance={}) {
    RenderMesh result;const auto base=FutureStreetAppearance();
    for(const auto& tile:tiles) {
        Mesh geometry;const float x=(tile.x-originX)*4.f-2,y=(tile.y-originY)*4.f-2;
        const Rect r={x,y,x+4,y+4};const unsigned id=unsigned((tile.x*73856093u)^(tile.y*19349663u)^seed);
        const bool ruined=tile.stage==WorldContent::DevelopmentStage::Ruined;
        const bool advanced=tile.stage==WorldContent::DevelopmentStage::Advanced;
        const bool restored=tile.stage==WorldContent::DevelopmentStage::Restored;
        if(tile.detailedGround && !tile.bridge && (tile.road || tile.walk || tile.blockFloor || tile.alley)) {
            const size_t first=result.vertices.size();
            JunctionGround::AppendTile(result,{r,originX,originY,id,tile.roadEdges,tile.roadNeighbors,
                tile.road,tile.walk,tile.junction,tile.crossing,tile.stage,tile.roadAlongX,tile.guidancePowered,
                tile.blockFloor,tile.alley,tile.alleyEdges,tile.alleyProfile},walkGrade);
            if(riverBankClearance && tile.bankFadeEnd>tile.bankFadeStart) {
                for(size_t i=first;i<result.vertices.size();++i) {
                    auto& vertex=result.vertices[i];
                    const float wx=originX+vertex.position.x*.25f;
                    const float wy=originY+vertex.position.y*.25f;
                    const float clearance=riverBankClearance(wx,wy)+.24f*std::sin(wx*.38f+wy*.14f);
                    const float coverage=(std::max)(0.f,(std::min)(1.f,(clearance-tile.bankFadeStart)/
                        (tile.bankFadeEnd-tile.bankFadeStart)));
                    vertex.a*=coverage*coverage*(3.f-2.f*coverage);
                }
            }
            continue;
        }
        if(tile.road) Floor(geometry,r,0,Role::Road,id);
        if(tile.walk) {
            Floor(geometry,r,.085f,Role::Joint,id);
            const float inset=ruined?.035f:.01f;
            for(int row=0;row<2;row++) for(int col=0;col<2;col++) {
                Rect p={x+col*2+inset,y+row*2+inset,x+(col+1)*2-inset,y+(row+1)*2-inset};
                // Local loss of a panel edge is physical shallow damage, not a global tint.
                if(ruined && ((id+row*5+col*13)%11)==0) p.maxX-=.16f;
                Floor(geometry,p,.12f,Role::Paving,id);
            }
            for(int edge=0;edge<4;edge++) if(tile.roadEdges&(1u<<edge)) {
                // Edge-local geometry works at T junctions, road ends and width changes.
                auto strip=[&](float a,float b,float inner,float outer) {
                    if(edge==0) return Rect{x+4-outer,y+a,x+4-inner,y+b};
                    if(edge==1) return Rect{x+a,y+4-outer,x+b,y+4-inner};
                    if(edge==2) return Rect{x+inner,y+a,x+outer,y+b};
                    return Rect{x+a,y+inner,x+b,y+outer};
                };
                Block(geometry,strip(0,4,0,.12f),0,.13f,Role::Curb,id);
                // Grating rests on paving; no false collision holes are introduced.
                Floor(geometry,strip(.12f,3.88f,.15f,.48f),.123f,Role::Joint,id);
                for(float margin:{.15f,.445f}) Block(geometry,strip(.12f,3.88f,margin,margin+.035f),.12f,.03f,Role::Metal,id);
                // At this scale the visible bar tops give the grating its
                // silhouette. Keep them across rebases without tiny side walls.
                for(float a=.15f;a<3.85f;a+=.18f)
                    Floor(geometry,strip(a,(std::min)(a+.055f,3.85f),.185f,.445f),.135f,Role::Metal,id);
            }
        }
        for(const auto& triangle:geometry) {
            auto look=base.For(triangle.role);
            if(triangle.role==Role::Road) {look.cell=advanced?20:restored?17:16;look.normalStrength=advanced?0:.35f;}
            if(triangle.role==Role::Paving) {look.cell=advanced?21:restored?19:18;look.normalStrength=advanced?0:.35f;}
            if(ruined && triangle.role==Role::Metal) {look.color={.24f,.25f,.23f};look.roughness=.8f;look.metallic=.35f;}
            for(const auto& p:triangle.points) result.vertices.push_back({{p.x,p.y,p.z},
                {triangle.normal.x,triangle.normal.y,triangle.normal.z},look.color.x,look.color.y,look.color.z,1,
                (p.x+originX*4)/look.repeatMeters,(p.y+originY*4)/look.repeatMeters,float(look.cell),
                look.roughness,look.normalStrength,look.detailMeters,look.metallic});
        }
    }
    result.layers.assign(result.vertices.size()/3,3);return result;
}
}
