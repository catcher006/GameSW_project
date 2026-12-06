#include "../SimpleGame/BackgroundGeometry.h"
#include "../SimpleGame/BackgroundAppearance.h"
#include "../SimpleGame/WorldBackground.h"
#include "../SimpleGame/GroundMaterials.h"
#include <iostream>
#include <stdexcept>
#include <limits>

namespace {
void Check(bool okay,const char* message) {if(!okay) throw std::runtime_error(message);}
float Area(const Background::Triangle& t) {
    auto a=t.points[0],b=t.points[1],c=t.points[2];
    return std::abs((b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x))*.5f;
}
}
int main() {
    try {
        using namespace Background;
        Mesh degenerate;
        TriangleFace(degenerate,{0,0,0},{1,0,0},{2,0,0},Role::Road,0);
        Check(degenerate.empty(),"Collinear face should not emit an invalid normal");
        auto space=CameraStudySpace();Validate(space);
        std::vector<WorldTile> worldTiles={{0,0,true,false,false,true,0,WorldContent::DevelopmentStage::Ruined},
            {1,0,false,true,false,false,4,WorldContent::DevelopmentStage::Advanced}};
        const auto worldMesh=BuildWorldBackground(worldTiles,0,0,123);
        Check(!worldMesh.vertices.empty() && worldMesh.lampCount==0,"World topology adapter produced no geometry");
        bool ruinedRoad=false,advancedPaving=false;
        for(const auto& v:worldMesh.vertices) {ruinedRoad|=v.material==16;advancedPaving|=v.material==21;}
        Check(ruinedRoad && advancedPaving,"World adapter erased restoration stages");
        auto restoredTiles=worldTiles;restoredTiles[0].stage=WorldContent::DevelopmentStage::Restored;
        bool restoredRoad=false;for(const auto& v:BuildWorldBackground(restoredTiles,0,0,123).vertices) restoredRoad|=v.material==17;
        Check(restoredRoad,"Restored road failed to select its own material");
        // Detail is selected by the world request. Rebasing the camera origin
        // must preserve the topology and the absolute position of each vertex.
        for(bool detailed:{false,true}) {
            auto tiles=worldTiles;
            for(auto& tile:tiles) tile.detailedGround=detailed;
            const auto nearMesh=BuildWorldBackground(tiles,0,0,123);
            const auto farMesh=BuildWorldBackground(tiles,30,0,123);
            Check(!nearMesh.vertices.empty() && nearMesh.vertices.size()==farMesh.vertices.size(),
                "Camera rebase changed paving topology");
            for(size_t i=0;i<nearMesh.vertices.size();++i) {
                const auto& a=nearMesh.vertices[i];
                const auto& b=farMesh.vertices[i];
                Check(std::abs(a.position.x-b.position.x-120.f)<.001f &&
                    std::abs(a.position.y-b.position.y)<.001f && std::abs(a.position.z-b.position.z)<.001f &&
                    a.material==b.material,"Camera rebase changed paving position or material");
            }
        }
        const auto future=FutureStreetSpace();Validate(future);const auto futureMesh=BuildGroundMesh(future);
        int metal=0,joints=0;
        for(const auto& t:futureMesh) {
            metal+=t.role==Role::Metal;joints+=t.role==Role::Joint;
            if(t.role==Role::Paving) for(const auto& p:t.points)
                Check(std::abs(p.x)>=6 || std::abs(p.y+4)>=6,"Paving covered the reference junction");
        }
        Check(metal>100 && joints>100,"Reference drainage/slab geometry missing");
        Check(!WalkableAt(future,-25,-21) && WalkableAt(future,0,-4),"Reference landscaping blocks the wrong area");
        Check(WalkableAt(space,0,0),"Intersection should remain traversable");
        Check(!WalkableAt(space,-17,12),"Tree trunk should block walking");
        Check(WalkableAt(space,-16,12),"Tree canopy should not block ground walking");
        Check(!WalkableAt(space,26,0),"Point outside world should not be traversable");
        const auto before=BuildGroundMesh(space);
        auto appearance=AlternateAppearance();
        Check(appearance.For(Role::Road).cell!=DefaultAppearance().For(Role::Road).cell,"Appearance test did not change road material");
        const auto after=BuildGroundMesh(space);Check(before.size()==after.size(),"Appearance changed geometry");
        for(size_t i=0;i<before.size();i++) for(int p=0;p<3;p++)
            Check(before[i].points[p].x==after[i].points[p].x && before[i].points[p].y==after[i].points[p].y &&
                before[i].points[p].z==after[i].points[p].z,"Material choice changed physical vertices");
        for(const auto& triangle:before) if(triangle.role==Role::WhitePaint || triangle.role==Role::YellowPaint)
            for(const auto& p:triangle.points) Check(std::abs(p.x)>=6 || std::abs(p.y)>=6,"Paint entered the junction interior");
        space.roads[0].carriagewayWidth=20;space.roads[0].laneWidth=3.5f;space.roads[0].lanesPerDirection=2;
        float lo=100,hi=-100;
        for(const auto& triangle:BuildGroundMesh(space)) if(triangle.role==Role::Road && triangle.sourceId==10)
            for(const auto& p:triangle.points) {lo=(std::min)(lo,p.y);hi=(std::max)(hi,p.y);}
        Check(std::abs(hi-lo-20)<.001f,"Road mesh ignored physical road width");
        Space water;water.bounds={-25,-25,25,25};water.surfaces={{1,water.bounds,0,Role::Ground,Use::Walkable}};
        water.water={{40,{-5,-5,5,5},-.5f,-2.f}};Validate(water);
        Check(!WalkableAt(water,0,0) && WalkableAt(water,6,0),"Water query ignored the physical region");
        float dryArea=0,wetArea=0;
        for(const auto& triangle:BuildGroundMesh(water)) {
            if(triangle.role==Role::Ground) dryArea+=Area(triangle);
            if(triangle.role==Role::Water) {wetArea+=Area(triangle);for(const auto& p:triangle.points) Check(p.z==-.5f,"Water height came from appearance");}
        }
        Check(dryArea==2400 && wetArea==100,"Water area was not cut out of the terrain");
        const auto connected=ValidationSpace();Validate(connected);
        Check(connected.boundaries[0].bounds.maxX-connected.boundaries[0].bounds.minX==48,"City boundary width changed");
        Check(std::abs(Sample(connected,0,17).height+.35f)<.0001f,"Bank height query missed slope");
        Check(std::abs(Sample(connected,7,-8).height-.04f)<.0001f,"Intersecting sidewalk overrode carriageway height");
        Check(WalkableAt(connected,0,17) && !WalkableAt(connected,0,24),"Bank and river walking boundary disagrees");
        Check(!WalkableAt(connected,-20,14.8f) && WalkableAt(connected,0,14.8f),"Guardrail did not preserve central bank access");
        const float waterline=connected.water[0].bounds.minY;
        Check(std::abs(PatchHeight(connected.heights[0],0,waterline)-connected.water[0].surfaceHeight)<.0001f,"Bank and water have a vertical gap");
        bool slopeFound=false;
        for(const auto& t:BuildGroundMesh(connected)) if(t.sourceId==160) {
            slopeFound=true;Check(t.normal.y>0 && t.normal.z>.8f,"Bank normal does not match slope");
            for(const auto& p:t.points) Check(p.z>=connected.water[0].surfaceHeight-.0001f && p.y<=waterline+.0001f,"Dry bank protruded below the water surface");
        }
        Check(slopeFound,"Connected bank geometry missing");
        auto bad=CameraStudySpace();bad.roads[0].carriagewayWidth=-1;
        bool rejected=false;try {Validate(bad);} catch(const std::invalid_argument&) {rejected=true;}
        Check(rejected,"Invalid road dimensions were accepted");
        bad=CameraStudySpace();bad.roads[0].curbWidth=std::numeric_limits<float>::quiet_NaN();
        rejected=false;try {Validate(bad);} catch(const std::invalid_argument&) {rejected=true;}
        Check(rejected,"Nonfinite dimensions were accepted");
        bad=CameraStudySpace();bad.props[0].id=bad.surfaces[0].id;
        rejected=false;try {Validate(bad);} catch(const std::invalid_argument&) {rejected=true;}
        Check(rejected,"Duplicate feature identifiers were accepted");
        const int expected[][5][2]={{{50,0},{50,0},{50,1},{0,2},{51,0}},
            {{50,1},{50,0},{50,2},{0,2},{0,0}},{{50,2},{0,2},{51,0},{51,1},{0,0}},
            {{50,3},{50,1},{51,2},{0,3},{0,0}}};
        for(int zone=0;zone<4;zone++) for(unsigned block=0;block<100;block++) {
            const auto actual=WorldContent::UrbanGround(block,zone);const auto& fixed=expected[zone][block%(zone==0?5:4)];
            Check(actual.layer==fixed[0] && actual.quadrant==fixed[1],"Legacy game palette changed during extraction");
            const auto sidewalk=WorldContent::SidewalkGround(block);Check(sidewalk.layer==50 && sidewalk.quadrant==int(block%2),"Legacy sidewalk palette changed");
        }
        std::cout<<"PASS: geometry/appearance isolation, physical width, junction paint, canopy collision, water cutout/height, connected bank/guardrail/city boundary, invalid dimensions, unchanged legacy palettes\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<"\n";return 1;}
}
