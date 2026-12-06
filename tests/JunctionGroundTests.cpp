#include "../SimpleGame/WorldBackground.h"
#include "../SimpleGame/BridgeRoad.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool value,const char* message) {
    if(!value) throw std::runtime_error(message);
}
bool Near(float a,float b,float epsilon=.0002f) {return std::abs(a-b)<epsilon;}
std::uint64_t LegacyFingerprint(const Background::RenderMesh& mesh) {
    std::uint64_t hash=1469598103934665603ull;
    auto number=[&](float value) {
        std::uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
        for(int byte=0;byte<4;byte++) {hash^=(bits>>(byte*8))&255u;hash*=1099511628211ull;}
    };
    for(const auto& v:mesh.vertices) for(float value:{v.position.x,v.position.y,v.position.z,
        v.normal.x,v.normal.y,v.normal.z,v.r,v.g,v.b,v.a,v.u,v.v,v.material,
        v.roughness,v.normalStrength,v.detailMeters,v.metallic}) number(value);
    return hash;
}
void CheckLegacyComparisonGeometry() {
    using namespace Background;
    using Stage=WorldContent::DevelopmentStage;
    const std::vector<WorldTile> tiles={
        {-3,2,true,false,false,true,0,Stage::Ruined},
        {0,0,false,true,false,false,5,Stage::Ruined},
        {1,1,false,true,false,false,10,Stage::Stabilized},
        {2,3,true,false,false,false,0,Stage::Restored},
        {-1,-2,false,true,false,false,3,Stage::Restored},
        {4,1,true,false,false,false,0,Stage::Advanced},
        {-5,-1,false,true,false,false,12,Stage::Advanced},
        {30,30,false,true,false,false,15,Stage::Ruined}};
    const auto mesh=BuildWorldBackground(tiles,0,0,14641u);
    Check(mesh.vertices.size()==2832,"The legacy comparison mesh changed size");
    Check(LegacyFingerprint(mesh)==18067004828481030649ull,
        "The legacy comparison geometry/materials/UV changed");
    for(const auto& v:mesh.vertices)
        Check(v.emissiveR==0 && v.emissiveG==0 && v.emissiveB==0 && v.occlusion==1,
            "Pilot lighting leaked into legacy geometry");
}
Background::WorldTile RoadTile(int x=0,int y=0) {
    using namespace Background;
    WorldTile tile={x,y,true,false,false,false,0,WorldContent::DevelopmentStage::Advanced};
    tile.detailedGround=true;tile.roadNeighbors=5;tile.roadAlongX=true;tile.guidancePowered=true;return tile;
}
Background::WorldTile PavingTile(int x=0,int y=0) {
    using namespace Background;
    WorldTile tile={x,y,false,true,false,false,1,WorldContent::DevelopmentStage::Advanced};
    tile.detailedGround=true;return tile;
}
bool Emits(const Background::RenderMesh& mesh) {
    for(const auto& v:mesh.vertices) if(v.emissiveR+v.emissiveG+v.emissiveB>.0001f) return true;
    return false;
}
bool HasMaterial(const Background::RenderMesh& mesh,int material) {
    for(const auto& v:mesh.vertices) if(int(v.material)==material) return true;
    return false;
}
void CheckFiniteAndLow(const Background::RenderMesh& mesh,int tileX,int tileY,int originX,int originY,float limit=.141f) {
    Check(!mesh.vertices.empty() && mesh.vertices.size()%3==0,"Pilot geometry is empty or incomplete");
    const float centerX=(tileX-originX)*4.f,centerY=(tileY-originY)*4.f;
    for(const auto& v:mesh.vertices) {
        for(float value:{v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,
            v.u,v.v,v.r,v.g,v.b,v.a,v.material,v.roughness,v.normalStrength,v.detailMeters,
            v.metallic,v.emissiveR,v.emissiveG,v.emissiveB,v.occlusion,v.pavingFinish})
            Check(std::isfinite(value),"Pilot geometry contains nonfinite values");
        Check(v.position.x>=centerX-2.001f && v.position.x<=centerX+2.001f &&
            v.position.y>=centerY-2.001f && v.position.y<=centerY+2.001f,
            "A pilot component escaped its tile and may overlap a neighboring path");
        Check(v.position.z>=-.081f && v.position.z<=limit,
            "Low pilot background geometry risks obscuring image actors/buildings");
        const float length=std::sqrt(v.normal.x*v.normal.x+v.normal.y*v.normal.y+v.normal.z*v.normal.z);
        Check(Near(length,1.f,.001f),"Pilot surface normals are not normalized");
        Check(v.roughness>=.08f && v.roughness<=1.f && v.metallic>=0 && v.metallic<=1.f,
            "Pilot material response is outside its supported range");
        Check(v.occlusion>=0 && v.occlusion<=1.f && v.emissiveR>=0 && v.emissiveG>=0 && v.emissiveB>=0,
            "Pilot occlusion/emission contains invalid values");
    }
}
void CheckGeometryContract() {
    using namespace Background;
    const unsigned seed=6817;
    for(int stage=0;stage<4;stage++) for(unsigned edges=0;edges<16;edges++) {
        auto road=RoadTile(-7,3);road.stage=WorldContent::DevelopmentStage(stage);road.roadNeighbors=edges;
        auto paving=PavingTile(-7,3);paving.stage=road.stage;paving.roadEdges=edges;
        const auto roadMesh=BuildWorldBackground({road},-7,3,seed),walkMesh=BuildWorldBackground({paving},-7,3,seed);
        CheckFiniteAndLow(roadMesh,-7,3,-7,3);CheckFiniteAndLow(walkMesh,-7,3,-7,3);
        Check(HasMaterial(roadMesh,26) && !HasMaterial(roadMesh,27),"Road tiles contain paving or lack road material");
        Check(HasMaterial(walkMesh,27) && !HasMaterial(walkMesh,26),"Paving tiles cover the carriageway");
        if(edges!=0) Check(HasMaterial(walkMesh,28) && HasMaterial(walkMesh,29),
            "A road-facing walk edge lacks physical curb/drain materials");
        if(stage<=1) Check(!Emits(roadMesh) && !Emits(walkMesh),"Unrestored surfaces acquired powered guidance");
    }
    auto road=RoadTile();
    const auto normal=BuildWorldBackground({road},0,0,seed);
    Check(Emits(normal),"Powered advanced nonjunction road has no functional guidance");
    road.guidancePowered=false;
    Check(!Emits(BuildWorldBackground({road},0,0,seed)),"An unpowered advanced street lights its guidance");
    road.stage=WorldContent::DevelopmentStage::Restored;
    Check(!Emits(BuildWorldBackground({road},0,0,seed)),"An unpowered restored street lights its guidance");
    road.guidancePowered=true;
    Check(Emits(BuildWorldBackground({road},0,0,seed)),"Restored guidance did not return to service");
    road.junction=true;
    const auto junction=BuildWorldBackground({road},0,0,11);
    Check(!Emits(junction) && !HasMaterial(junction,29),"Guidance or a service hatch obstructs the junction interior");
    road.junction=false;road.crossing=true;
    const auto crossing=BuildWorldBackground({road},0,0,11);
    Check(!Emits(crossing) && !HasMaterial(crossing,29),"Guidance or a service hatch obstructs the crossing approach");
    auto bridge=RoadTile();bridge.bridge=true;
    auto legacyBridge=bridge;legacyBridge.detailedGround=false;
    Check(LegacyFingerprint(BuildWorldBackground({bridge},0,0,seed))==
        LegacyFingerprint(BuildWorldBackground({legacyBridge},0,0,seed)),"The pilot changed bridge geometry");
}
float VisibleHeight(const Background::RenderMesh& mesh,float x,float y,int material=-1,int finish=-1) {
    float highest=-10;
    const auto& vertices=mesh.vertices;
    for(size_t i=0;i<vertices.size();i+=3) {
        if(material>=0 && int(vertices[i].material)!=material) continue;
        if(finish>=0 && int(vertices[i].pavingFinish)!=finish) continue;
        const auto a=vertices[i].position,b=vertices[i+1].position,c=vertices[i+2].position;
        const float det=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        if(det<=.000001f) continue;
        const float p=((x-a.x)*(c.y-a.y)-(y-a.y)*(c.x-a.x))/det;
        const float q=((b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x))/det;
        if(p<-.00001f || q<-.00001f || p+q>1.00001f) continue;
        const float height=a.z+p*(b.z-a.z)+q*(c.z-a.z);
        if(height<highest) continue;
        highest=height;
    }
    return highest;
}
void CheckBridgeDepth() {
    for(bool alongX:{false,true}) {
        // At station 1 the slab widens from [-1,1] tiles to [-2,2].
        float corners[]={1.f,2.f,1.f,-2.f,0.f,-1.f,0.f,1.f};
        if(!alongX) for(int i=0;i<8;i+=2) std::swap(corners[i],corners[i+1]);
        Background::RenderMesh tapered;
        Background::AppendBridgeStructure(tapered,corners,0,0,3,true,false,false);
        bool low=false,high=false;
        for(const auto& v:tapered.vertices) {
            const auto p=v.position;
            if(!Near(alongX?p.x:p.y,4.f) || !Near(p.z,1.04f)) continue;
            const float side=alongX?p.y:p.x;
            high|=Near(side,8.f-.15f+.072f);
            low|=Near(side,-8.f+.15f-.072f);
        }
        Check(low && high,"Tapered parapets did not follow the end of the road");
    }

    using namespace Background;
    const float xSpan[]={.5f,2.5f,.5f,-2.5f,-.5f,-2.5f,-.5f,2.5f};
    const float ySpan[]={2.5f,.5f,-2.5f,.5f,-2.5f,-.5f,2.5f,-.5f};
    for(const auto* span:{&xSpan,&ySpan}) {
        RenderMesh mesh;
        AppendBridgeRoad(mesh,*span,0,0,61,WorldContent::DevelopmentStage::Advanced,true,false,3u);
        const float roadHeight=VisibleHeight(mesh,0.f,0.f,26);
        Check(roadHeight>-.1f && roadHeight<.1f,"Bridge asphalt lost the shared road datum");
        const auto structureStart=mesh.vertices.size();
        AppendBridgeStructure(mesh,*span,0,0,3u,true,true,true);
        Check(mesh.layers.size()*3==mesh.vertices.size(),"Bridge mesh has an incomplete render layer");
        bool hasPier=false,hasFascia=false,hasRail=false,hasFlushJoint=false;
        for(std::size_t i=structureStart;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            const float lateral=span==&xSpan?v.position.y:v.position.x;
            const int material=int(v.material);
            hasPier|=material==28 && v.position.z<-2.f;
            hasFascia|=material==28 && v.position.z<-.2f && std::abs(lateral)>9.5f;
            hasRail|=material==29 && v.position.z>.8f && std::abs(lateral)>9.5f;
            hasFlushJoint|=material==-1 && v.position.z>0.f && v.position.z<.04f;
            if(v.position.z>.12f)
                Check(std::abs(lateral)>9.5f,"Bridge structure protrudes into a vehicle lane");
        }
        Check(hasPier && hasFascia && hasRail && hasFlushJoint,
            "Bridge lacks a pier, deck fascia, guardrail or flush expansion joint");
        Check(Near(VisibleHeight(mesh,0.f,0.f,26),roadHeight),"Bridge structure raises the vehicle surface");
    }
}
void CheckContinuousStreetSurfaces() {
    using namespace Background;
    for(auto stage:{WorldContent::DevelopmentStage::Ruined,WorldContent::DevelopmentStage::Restored}) {
        for(bool alongX:{true,false}) {
            auto road=RoadTile(),next=RoadTile(alongX?1:0,alongX?0:1);
            road.stage=next.stage=stage;
            road.roadAlongX=next.roadAlongX=alongX;
            road.roadNeighbors=next.roadNeighbors=alongX?5:10;
            const auto mesh=BuildWorldBackground({road,next},0,0,13);
            for(float along:{1.f,1.98f,2.f,2.02f,3.f}) for(float across:{-.02f,0.f,.02f}) {
                const float height=VisibleHeight(mesh,alongX?along:across,alongX?across:along,26);
                Check(Near(height,.008f),"Road deck breaks at a tile border or former panel seam");
            }
        }
    }
    auto walk=PavingTile(),next=PavingTile(1,0);
    walk.roadEdges=next.roadEdges=0;
    const auto paving=BuildWorldBackground({walk,next},0,0,13);
    const float surface=VisibleHeight(paving,1.9f,.55f);
    Check(Near(surface,.12f) && Near(VisibleHeight(paving,2.f,.55f),surface) &&
        Near(VisibleHeight(paving,2.1f,.55f),surface),"Sidewalk paving shows an artificial tile border");
    Check(VisibleHeight(paving,.47f,.55f)<surface-.001f &&
        Near(VisibleHeight(paving,.47f,-.55f),surface) &&
        VisibleHeight(paving,2.06f,-.55f)<surface-.001f &&
        Near(VisibleHeight(paving,2.06f,.55f),surface),"Sidewalk joints do not stagger across adjoining rows");
}
void CheckRecessesAndApproach() {
    using namespace Background;
    auto walk=PavingTile();
    const auto standard=BuildWorldBackground({walk},0,0,13);
    const float curb=VisibleHeight(standard,1.94f,-1.89f);
    float drain=10.f;
    for(float x=1.35f;x<1.82f;x+=.035f) for(float y=-1.9f;y<1.9f;y+=.04f)
        drain=(std::min)(drain,VisibleHeight(standard,x,y));
    Check(drain>-.1f && curb>drain+.05f,"Drainage has no recessed bed or contains a geometry hole");
    walk.crossing=true;
    const auto ramp=BuildWorldBackground({walk},0,0,13);
    const float rampEdge=VisibleHeight(ramp,1.94f,-1.89f);
    Check(rampEdge>=0 && rampEdge<curb-.06f,"Crossing edge did not lower to an accessible approach");
    Check(Near(VisibleHeight(ramp,-.65f,-1.3f),.12f),"Crossing ramp never joins the normal sidewalk height");
}
void CheckContinuousWalkingGrade() {
    using namespace Background;
    constexpr int firstX=18,firstY=-11;
    auto first=PavingTile(firstX,firstY),second=PavingTile(firstX+1,firstY);
    first.roadEdges=second.roadEdges=0;
    const std::vector<WorldTile> tiles={first,second};
    const auto heightAt=[=](float x,float y) {
        return .16f*(x-firstX+.5f)+.04f*(y-firstY);
    };
    const auto raised=BuildWorldBackground(tiles,firstX,firstY,51,heightAt);
    const auto rebased=BuildWorldBackground(tiles,firstX+1,firstY-1,51,heightAt);
    const auto control=BuildWorldBackground(tiles,firstX,firstY,51);
    for(float x:{1.90f,1.99f,2.f,2.01f,2.10f,3.f}) {
        constexpr float y=.55f;
        const float grade=heightAt(firstX+x*.25f,firstY+y*.25f);
        const float surface=VisibleHeight(raised,x,y,27);
        Check(Near(surface,VisibleHeight(control,x,y,27)+grade,.001f),
            "Walking surface does not follow the shared grade through a tile seam");
        Check(Near(surface,VisibleHeight(rebased,x-4.f,y+4.f,27),.001f),
            "Moving the background origin shifts the grade");
    }
    bool hasSlope=false;
    for(const auto& vertex:raised.vertices)
        if(int(vertex.material)==27 && vertex.normal.z>.9f && vertex.normal.x<-.035f) {hasSlope=true;break;}
    Check(hasSlope,"Graded paving retained flat lighting normals");
    const auto road=RoadTile(firstX,firstY);
    Check(LegacyFingerprint(BuildWorldBackground({road},firstX,firstY,51,heightAt))==
        LegacyFingerprint(BuildWorldBackground({road},firstX,firstY,51)),
        "Courtyard grade altered the carriageway");
}
void CheckPlainAlleys() {
    using namespace Background;
    auto straight=PavingTile(),turn=PavingTile(1,0),branch=PavingTile(1,1),floor=PavingTile(2,0);
    for(auto* tile:{&straight,&turn,&branch,&floor}) {
        tile->walk=false;
        tile->roadEdges=0;
        tile->blockFloor=true;
    }
    straight.alley=turn.alley=branch.alley=true;
    straight.alleyEdges=5u;turn.alleyEdges=6u;branch.alleyEdges=8u;
    const auto mesh=BuildWorldBackground({straight,turn,branch,floor},0,0,61);
    constexpr int flamed=int(PavingFinish::FlamedStone),granite=int(PavingFinish::Granite);
    const auto hasTread=[&](float x,float y) {
        return Near(VisibleHeight(mesh,x,y,27,flamed),.126f,.004f);
    };
    for(float x:{1.91f,1.99f,2.f,2.01f,2.09f,3.2f}) for(float y:{-1.10f,0.f,1.10f})
        Check(hasTread(x,y),"A level alley narrows or breaks at the join to a turn");
    for(float y:{1.91f,1.99f,2.f,2.01f,2.09f,3.7f}) for(float x:{2.90f,4.f,5.10f})
        Check(hasTread(x,y),"The adjoining turn does not join the next alley at full width");
    Check(!hasTread(0.f,1.16f) && !hasTread(5.8f,0.f) &&
          VisibleHeight(mesh,8.f,0.f,27,granite)>.10f && !hasTread(8.f,0.f),
        "Alley paving spills past its width or onto an unconnected block tile");
    for(const auto& position:mesh.vertices) {
        Check(position.material==27.f &&
            (position.pavingFinish==flamed || position.pavingFinish==granite),
            "Interior block geometry contains a non-paving fixture");
        Check(position.normal.z>.999f && position.position.z>=.108f && position.position.z<=.127f &&
            position.emissiveR==0.f && position.emissiveG==0.f && position.emissiveB==0.f,
            "The level block or its alley contains a wall, recess or light");
    }
}
void CheckRaisedAlleys() {
    using namespace Background;
    constexpr float testRise=.48f;
    auto ramp=PavingTile(),turn=PavingTile(1,0),run=PavingTile(1,1);
    for(auto* tile:{&ramp,&turn,&run}) {
        tile->walk=false;
        tile->roadEdges=0;
        tile->blockFloor=tile->alley=true;
    }
    ramp.alleyEdges=5u;
    turn.alleyEdges=6u;
    run.alleyEdges=10u;
    ramp.alleyProfile={.18f,{{.27f,0.f,0.f,0.f}}};
    turn.alleyProfile={.36f,{{0.f,testRise,.27f,0.f}}};
    run.alleyProfile={testRise,{{0.f,testRise,0.f,testRise}}};
    const std::vector<WorldTile> tiles={ramp,turn,run};
    const auto mesh=BuildWorldBackground(tiles,0,0,61);
    const auto shifted=BuildWorldBackground(tiles,1,1,61);
    constexpr int flamed=int(PavingFinish::FlamedStone);
    Check(Near(VisibleHeight(mesh,-2.f,0.f,27,flamed),.126f,.004f),
        "The raised alley creates a lip at its ground-level approach");
    Check(VisibleHeight(mesh,4.f,4.f,27,flamed)>.59f && !Emits(mesh),
        "The raised tread is missing its visible rise or has acquired decoration");
    for(const auto& tile:tiles) {
        for(float x:{-1.99f,-1.23f,-1.09f,-.4f,0.f,.4f,1.09f,1.23f,1.99f})
        for(float y:{-1.99f,-1.23f,-1.09f,-.4f,0.f,.4f,1.09f,1.23f,1.99f}) {
            const float rise=AlleySurface::HeightOffsetAt(tile.alleyEdges,tile.alleyProfile,x,y);
            if(rise<.02f) continue;
            const float wx=tile.x*4.f+x,wy=tile.y*4.f+y;
            const float height=VisibleHeight(mesh,wx,wy,27);
            Check(Near(height,.12f+rise,.008f),"Walking height does not match the raised stone mesh");
            Check(Near(height,VisibleHeight(shifted,wx-4.f,wy-4.f,27),.002f),
                "Moving the mesh origin shifts a raised alley");
        }
    }
    for(float across:{-1.08f,0.f,1.08f}) {
        Check(Near(VisibleHeight(mesh,2.f,across,27,flamed),.396f,.004f) &&
              Near(VisibleHeight(mesh,4.f+across,2.f,27,flamed),.606f,.004f),
            "The raised tread loses its width or elevation at a turn seam");
    }
    bool fascia=false;
    for(const auto& v:mesh.vertices) {
        fascia|=int(v.pavingFinish)==int(PavingFinish::Plain) && v.normal.z>.15f &&
            v.normal.z<.65f && v.position.z>.50f;
    }
    Check(fascia,"The raised tread has no real sloped stone side");
}
void CheckRecessedAlleys() {
    using namespace Background;
    auto ramp=PavingTile(),turn=PavingTile(1,0),run=PavingTile(1,1);
    for(auto* tile:{&ramp,&turn,&run}) {
        tile->walk=false;
        tile->roadEdges=0;
        tile->blockFloor=tile->alley=true;
    }
    ramp.alleyEdges=5u;
    turn.alleyEdges=6u;
    run.alleyEdges=10u;
    const float depth=AlleySurface::MaximumDepth;
    ramp.alleyProfile={-.09f,{{-.16f,0.f,0.f,0.f}}};
    turn.alleyProfile={-.23f,{{0.f,-depth,-.16f,0.f}}};
    run.alleyProfile={-depth,{{0.f,-depth,0.f,-depth}}};
    const std::vector<WorldTile> tiles={ramp,turn,run};
    const auto mesh=BuildWorldBackground(tiles,0,0,61);
    const auto shifted=BuildWorldBackground(tiles,1,1,61);
    constexpr int flamed=int(PavingFinish::FlamedStone),granite=int(PavingFinish::Granite);
    Check(Near(VisibleHeight(mesh,-2.f,0.f,27,flamed),.126f,.004f),
        "The recessed alley drops abruptly at its ground-level entrance");
    Check(Near(VisibleHeight(mesh,4.f,4.f,27),.126f-depth,.004f) && !Emits(mesh),
        "Flat block paving covers the recessed tread or a decorative light was added");
    // This sample is in the level half of a corner cell whose other half
    // slopes down. Cutting the whole cell requires restoring this half.
    Check(Near(VisibleHeight(mesh,5.25f,-1.25f,27,granite),.12f,.002f),
        "Cutting the bevel left a hole in the surrounding level paving");
    bool shoulder=false;
    for(const auto& tile:tiles) {
        for(float x:{-1.99f,-1.23f,-1.09f,-.4f,0.f,.4f,1.09f,1.23f,1.99f})
        for(float y:{-1.99f,-1.23f,-1.09f,-.4f,0.f,.4f,1.09f,1.23f,1.99f}) {
            const float offset=AlleySurface::HeightOffsetAt(tile.alleyEdges,tile.alleyProfile,x,y);
            if(offset>-.02f) continue;
            const float wx=tile.x*4.f+x,wy=tile.y*4.f+y;
            const float height=VisibleHeight(mesh,wx,wy,27);
            Check(Near(height,.12f+offset,.008f),"Walking height does not match the exposed recessed mesh");
            Check(Near(height,VisibleHeight(shifted,wx-4.f,wy-4.f,27),.002f),
                "Moving the mesh origin shifts the recessed alley");
            shoulder|=!AlleySurface::TreadContains(tile.alleyEdges,x,y);
        }
    }
    Check(shoulder,"The recessed fixture did not measure a physical stone side");
    for(float across:{-1.08f,0.f,1.08f}) {
        Check(Near(VisibleHeight(mesh,2.f,across,27,flamed),.126f-.16f,.004f) &&
              Near(VisibleHeight(mesh,4.f+across,2.f,27,flamed),.126f-depth,.004f),
            "The recessed tread loses its width or elevation at a turn seam");
    }
}
void CheckCameraOriginStability() {
    using namespace Background;
    auto hatch=RoadTile(4,5),crossing=PavingTile(6,5),legacy=PavingTile(7,5);
    hatch.roadNeighbors=15;
    crossing.crossing=true;
    legacy.detailedGround=false;
    const std::vector<WorldTile> tiles={hatch,RoadTile(4,6),PavingTile(5,5),crossing,legacy};
    // This seed gives the road fixture a service hatch and the origin change
    // crosses the old detail cutoff for drains, crossing slits and the hatch.
    constexpr unsigned seed=(4u*73856093u)^(5u*19349663u);
    Check(HasMaterial(BuildWorldBackground({hatch},4,4,seed),29),"The origin fixture is missing a service hatch");
    const float span[]={.5f,2.5f,.5f,-2.5f,-.5f,-2.5f,-.5f,2.5f};
    const auto build=[&](int x,int y) {
        auto mesh=BuildWorldBackground(tiles,x,y,seed);
        AppendBridgeRoad(mesh,span,x,y,seed,WorldContent::DevelopmentStage::Advanced,true,false,3u);
        return mesh;
    };
    const auto reference=build(4,4);
    for(const auto& origin:std::array<std::array<int,2>,3>{{{{0,0}},{{8,4}},{{-8,-8}}}}) {
        const auto shifted=build(origin[0],origin[1]);
        Check(reference.vertices.size()==shifted.vertices.size() && reference.layers==shifted.layers,
            "Changing the mesh origin alters the topology of drains, crossings, hatches or bridge marks");
        for(size_t i=0;i<reference.vertices.size();++i) {
            const auto& a=reference.vertices[i];const auto& b=shifted.vertices[i];
            Check(Near(a.position.x+16.f,b.position.x+origin[0]*4.f) &&
                Near(a.position.y+16.f,b.position.y+origin[1]*4.f) && Near(a.position.z,b.position.z),
                "A street fixture shifts in world space after a mesh rebase");
            Check(Near(a.u,b.u) && Near(a.v,b.v) && a.material==b.material &&
                Near(a.normal.x,b.normal.x) && Near(a.normal.y,b.normal.y) && Near(a.normal.z,b.normal.z) &&
                Near(a.r,b.r) && Near(a.g,b.g) && Near(a.b,b.b),
                "A street fixture changes its texture, finish or normals after a mesh rebase");
        }
    }
}
}
int main() {
    try {
        CheckLegacyComparisonGeometry();
        CheckGeometryContract();
        CheckContinuousStreetSurfaces();
        CheckBridgeDepth();
        CheckRecessesAndApproach();
        CheckContinuousWalkingGrade();
        CheckPlainAlleys();
        CheckRaisedAlleys();
        CheckRecessedAlleys();
        CheckCameraOriginStability();
        std::cout<<"PASS: street materials, continuous roads, staggered paving, lowered crossings, recessed drains, level, raised and recessed connected alleys, continuous walking grade, stage/power guidance, world-locked street and bridge fixtures\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
}
