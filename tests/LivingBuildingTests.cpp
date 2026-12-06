#include <fstream>
#include "../SimpleGame/ModularBuildingModel.h"
#include "../SimpleGame/BuildingModel.h"
#include "../SimpleGame/BuildingDoors.h"
#include "../SimpleGame/BuildingInterior.h"
#include "../SimpleGame/FacilityArtRules.h"
#include <cassert>
#include <future>
#include <process.h>
#include <iostream>
#include <sstream>

namespace {
template<class T> void Put(std::string& bytes,size_t offset,T value) {
    assert(offset+sizeof(value)<=bytes.size());
    std::memcpy(&bytes[offset],&value,sizeof(value));
}
std::string TriangleFixture(unsigned version) {
    const size_t partOffset=version==2?132:16;
    const size_t vertexOffset=partOffset+(version==2?88:84);
    const size_t stride=version==2?52:40;
    std::string bytes(vertexOffset+3*stride,'\0');
    std::memcpy(&bytes[0],"LFBM",4);
    Put(bytes,4,std::uint32_t(version));Put(bytes,8,std::uint32_t(1));Put(bytes,12,std::uint32_t(3));
    if(version==2) {
        Put(bytes,16,std::uint32_t(1));std::memcpy(&bytes[20],"stone_test",10);
        const float properties[]={.65f,.05f,1.2f,2.f,.3f,.2f,.9f,.4f};
        for(size_t i=0;i<8;++i)Put(bytes,84+i*4,properties[i]);
        Put(bytes,116,std::uint32_t(2));Put(bytes,120,std::uint32_t(1));
    }
    std::memcpy(&bytes[partOffset],"test_floor",10);
    Put(bytes,partOffset+64,std::int32_t(0));Put(bytes,partOffset+68,std::uint32_t(ModularBuildings::Floor));
    Put(bytes,partOffset+76,std::uint32_t(0));Put(bytes,partOffset+80,std::uint32_t(3));
    for(size_t i=0;i<3;++i) {
        const float values[]={i==1?1.f:0.f,i==2?1.f:0.f,0,0,0,1,.3f,.4f,.5f,1,
            float(i)*2.f,-float(i),.2f+float(i)*.3f};
        for(size_t f=0;f<stride/4;++f)Put(bytes,vertexOffset+i*stride+f*4,values[f]);
    }
    return bytes;
}
void CheckConcurrentFirstUse() {
    using namespace ModularBuildings;
    std::promise<void> start;
    auto ready=start.get_future().share();
    auto request=[ready](int id) {ready.wait();return Get(id);};
    auto source=std::async(std::launch::async,request,SourceModel(NeighborhoodShop));
    auto shop=std::async(std::launch::async,request,NeighborhoodShop);
    auto duplicate=std::async(std::launch::async,request,NeighborhoodShop);
    start.set_value();
    const auto* base=source.get();
    const auto* variant=shop.get();
    assert(base && variant && base!=variant && duplicate.get()==variant);
    assert(base==Get(SourceModel(NeighborhoodShop)) && variant==Get(NeighborhoodShop));
    assert(base->parts.size()==variant->parts.size() && base->CornerCount()==variant->CornerCount() &&
        base->indices==variant->indices && base->vertices.size()==variant->vertices.size());
}
void CheckBinaryMaterials() {
    using namespace ModularBuildings;
    for(unsigned version:{1u,2u}) {
        auto bytes=TriangleFixture(version);std::istringstream input(bytes,std::ios::binary);Model model;
        assert(Load(input,model) && model.version==version);
        assert(model.parts.size()==1 && model.vertices.size()==3 && model.materials.size()==1);
        assert(model.parts[0].material==0);
        if(version==1)for(const auto& v:model.vertices)assert(v.u==0 && v.v==0 && v.ao==1);
        else {
            const auto& material=model.materials[0];
            assert(material.name=="stone_test" && material.roughness==.65f && material.metallic==.05f);
            assert(material.textureLayer==2 && material.mappingMode==1 && material.flags==0);
            assert(model.vertices[2].u==4 && model.vertices[2].v==-2 && model.vertices[2].ao==.8f);
        }
    }
    const auto valid=TriangleFixture(2);
    {
        auto doubled=valid;
        const size_t vertexOffset=valid.size()-3*sizeof(Vertex);
        doubled.append(valid,vertexOffset,3*sizeof(Vertex));
        Put(doubled,12,std::uint32_t(6));Put(doubled,132+80,std::uint32_t(6));
        // Same position with a different UV must remain a distinct vertex.
        Put(doubled,vertexOffset+3*sizeof(Vertex)+offsetof(Vertex,u),.25f);
        std::istringstream input(doubled,std::ios::binary);Model model;
        assert(Load(input,model) && model.CornerCount()==6 && model.vertices.size()==4);
        for(unsigned i=0;i<6;++i)
            assert(!std::memcmp(&model.Corner(model.parts[0],i),doubled.data()+vertexOffset+i*sizeof(Vertex),sizeof(Vertex)));
    }
    {
        auto customTexture=valid;Put(customTexture,116,std::uint32_t(9));
        std::istringstream input(customTexture,std::ios::binary);Model model;
        assert(Load(input,model) && model.materials[0].textureLayer==9);
    }
    for(unsigned flag:{CollisionOnly,VisualOnly,InteriorOnly,ExteriorOnly}) {
        auto flagged=valid;Put(flagged,200,std::uint32_t(Floor|flag));
        std::istringstream input(flagged,std::ios::binary);Model model;
        assert(Load(input,model) && model.parts[0].role==Floor);
        assert(model.parts[0].collisionOnly==(flag==CollisionOnly));
        assert(model.parts[0].visualOnly==(flag==VisualOnly));
        assert(model.parts[0].interiorOnly==(flag==InteriorOnly));
        assert(model.parts[0].exteriorOnly==(flag==ExteriorOnly));
    }
    for(unsigned flag:{InteriorOnly,ExteriorOnly}) {
        auto flagged=valid;Put(flagged,200,std::uint32_t(Floor|VisualOnly|flag));
        std::istringstream input(flagged,std::ios::binary);Model model;
        assert(Load(input,model) && model.parts[0].visualOnly);
    }
    auto rejected=[](const std::string& bytes) {
        Model model;std::string error;std::istringstream input(bytes,std::ios::binary);
        assert(!Load(input,model,&error) && !error.empty());
        assert(model.vertices.empty() && model.parts.empty());
    };
    for(unsigned value:{0u,257u}) {auto bad=valid;Put(bad,16,std::uint32_t(value));rejected(bad);}
    {auto bad=valid;Put(bad,216,std::uint32_t(1));rejected(bad);} // Part material index.
    for(size_t property=0;property<8;++property) {
        auto bad=valid;Put(bad,84+property*4,(std::numeric_limits<float>::quiet_NaN)());rejected(bad);
        bad=valid;Put(bad,84+property*4,property==3?0.f:-.01f);rejected(bad);
        bad=valid;Put(bad,84+property*4,property==2?4.01f:property==3?100.01f:1.01f);rejected(bad);
    }
    for(const auto& field:std::array<std::pair<size_t,unsigned>,4>{{{116,10},{120,2},{124,2},{128,1}}}) {
        auto bad=valid;Put(bad,field.first,std::uint32_t(field.second));rejected(bad);
    }
    {auto bad=valid;Put(bad,200,std::uint32_t(Floor|CollisionOnly|VisualOnly));rejected(bad);}
    for(unsigned flag:{InteriorOnly,ExteriorOnly}) {
        auto bad=valid;Put(bad,200,std::uint32_t(Floor|CollisionOnly|flag));rejected(bad);
    }
    {auto bad=valid;Put(bad,200,std::uint32_t(Floor|InteriorOnly|ExteriorOnly));rejected(bad);}
    {auto bad=valid;Put(bad,200,std::uint32_t(Floor|0x2000));rejected(bad);}
    for(size_t component:{size_t(40),size_t(44)}) {
        auto bad=valid;Put(bad,220+component,(std::numeric_limits<float>::quiet_NaN)());rejected(bad);
        bad=valid;Put(bad,220+component,1000001.f);rejected(bad);
    }
    for(float ao:{-.01f,1.01f,(std::numeric_limits<float>::quiet_NaN)()}) {
        auto bad=valid;Put(bad,268,ao);rejected(bad);
    }
    {auto bad=valid;bad.resize(bad.size()-1);rejected(bad);}
    {auto bad=valid;bad.push_back('\0');rejected(bad);}
}

// Run in its own process: model geometry and derived interior layouts share process lifetime.
// This temporary model isolates the role flags from any authored house data.
void CheckInteriorPartFlags() {
    using namespace ModularBuildings;
    Model fixture;fixture.version=2;fixture.materials.push_back(Material{});
    auto quad=[&](const char* name,unsigned role,bool collisionOnly,bool visualOnly,
                  Point a,Point b,Point c,Point d,Point normal) {
        Part part;part.name=name;part.floor=0;part.role=role;part.side=0;
        part.first=unsigned(fixture.vertices.size());part.count=6;
        part.collisionOnly=collisionOnly;part.visualOnly=visualOnly;
        for(Point p:{a,b,c,a,c,d}) {
            part.bounds.Add(p);fixture.bounds.Add(p);
            fixture.vertices.push_back({p.x,p.y,p.z,normal.x,normal.y,normal.z,1,1,1,1});
        }
        fixture.parts.push_back(part);
    };
    quad("floor",Floor,false,false,{-5,-4.8f,.3f},{5,-4.8f,.3f},
        {5,4,.3f},{-5,4,.3f},{0,0,1});
    quad("visual_wall",Wall,false,true,{-1,-1,.3f},{-1,1,.3f},
        {-1,1,2.3f},{-1,-1,2.3f},{1,0,0});
    quad("collision_wall",Wall,true,false,{1,-1,.3f},{1,1,.3f},
        {1,1,2.3f},{1,-1,2.3f},{1,0,0});
    quad("visual_floor",Floor,false,true,{-3,-1,2},{-2,-1,2},
        {-2,1,2},{-3,1,2},{0,0,1});
    *const_cast<Model*>(Get(0))=std::move(fixture);
    const auto* layout=BuildingInterior::Get(0);assert(layout);
    float height=.3f;
    assert(layout->TryMove(-1,0,.3f,height,1.f));
    height=.3f;
    assert(!layout->TryMove(1,0,.3f,height,1.f));
    height=2;
    assert(!layout->TryMove(-2.5f,0,2.f,height,1.f));
    Part fakeDoor;fakeDoor.floor=0;fakeDoor.role=Door;fakeDoor.visualOnly=true;
    fakeDoor.bounds.minimum={2,-5,.3f};fakeDoor.bounds.maximum={3,-4.6f,2.7f};
    assert(!IsOperableMainDoorPart(0,fakeDoor));
}

}

int main(int argc,char** argv) {
    if(argc==2 && std::strcmp(argv[1],"--interior-flags")==0) {
        CheckInteriorPartFlags();
        return 0;
    }
    if(argc!=1) return 2;
    using namespace ModularBuildings;
    CheckConcurrentFirstUse();
    CheckBinaryMaterials();
    unsigned totalParts=0,totalTriangles=0,operableEntrances=0;
    for(int id=0;id<Count;id++) {
        const auto* model=Get(id);assert(model && !model->vertices.empty());
        const auto size=Envelope(id);
        const auto& entry=MainEntry(id);assert(entry.position.z>=0 && entry.position.z<=(id<LivingCount?.3f:id<PublicSafetyBegin?.65f:1.14f));
        assert(entry.width>1 && entry.height>2 && std::abs(entry.position.x)<=size.x*.5f && std::abs(entry.position.y)<=size.y*.5f);
        assert(model->bounds.minimum.x>=-size.x*.5f-.02f && model->bounds.maximum.x<=size.x*.5f+.02f);
        assert(model->bounds.minimum.y>=-size.y*.5f-.02f && model->bounds.maximum.y<=size.y*.5f+.02f);
        assert(model->bounds.minimum.z>=-.01f && model->bounds.maximum.z<=size.z+.02f);
        const auto& assembly=*BuildingDoors::Get(id);
        const bool hasDoor=HasOperableMainDoor(id);
        using BuildingDoors::Style;
        const bool sliding=id==1 || id==2 || id==4;
        const bool shutter=id>=14 && id<=17;
        assert(assembly.style==(sliding?Style::Slide:shutter?Style::Shutter:Style::Hinge));
        assert(assembly.leaves.size()==size_t(!hasDoor?0:id==0 || sliding || shutter?1:2));
        bool wall=false,roof=false,floor=false;unsigned attached=0,movingParts=0;
        for(size_t i=0;i<model->parts.size();++i) {
            const auto& part=model->parts[i];
            assert(part.material<model->materials.size());
            attached+=part.roofAttached;
            wall|=part.role==Wall;roof|=part.role==Roof;floor|=part.role==Floor;
            assert(PartVisible(part,{})==(!part.collisionOnly && !part.interiorOnly));
            Visibility filter;filter.hiddenRoles=1u<<part.role;assert(!PartVisible(part,filter));
            filter={};filter.hideRoof=true;if(part.role==Roof || part.roofAttached)assert(!PartVisible(part,filter));
            filter={};filter.activeFloor=0;if(part.floor>0)assert(!PartVisible(part,filter));
            const bool moving=BuildingDoors::IsMovingPart(id,i);
            if(BuildingDoors::IsFixed(part)) assert(!moving);
            if(moving) {
                ++movingParts;
                assert(part.floor<=0 && part.role==Door);
                const auto closed=BuildingDoors::PartTransform(id,i,0.f);
                const auto mid=BuildingDoors::PartTransform(id,i,.5f);
                const auto open=BuildingDoors::PartTransform(id,i,1.f);
                assert(closed.cosine==1.f && closed.sine==0.f && closed.offset.x==0.f &&
                    closed.offset.y==0.f && closed.offset.z==0.f);
                if(sliding) assert(open.offset.x>0.f && open.offset.y==0.f && open.offset.z==0.f &&
                    std::abs(mid.offset.x-open.offset.x*.5f)<.001f);
                else if(shutter) assert(open.offset.x==0.f && open.offset.y==0.f && open.offset.z>0.f &&
                    std::abs(mid.offset.z-open.offset.z*.5f)<.001f);
                else {
                    assert(mid.cosine>.69f && mid.cosine<.72f && std::abs(open.sine)>.99f && open.offset.z==0.f);
                    const auto& pivot=assembly.leaves[assembly.partLeaf[i]].pivot;
                    const auto same=BuildingDoors::Apply(open,pivot);
                    assert(std::hypot(same.x-pivot.x,same.y-pivot.y)<.001f);
                }
            }
        }
        for(const auto& leaf:assembly.leaves) {
            const ModularBuildings::Point feet={(leaf.bounds.minimum.x+leaf.bounds.maximum.x)*.5f,
                (leaf.bounds.minimum.y+leaf.bounds.maximum.y)*.5f,leaf.bounds.minimum.z};
            const auto during=BuildingDoors::Apply(BuildingDoors::LeafTransform(assembly,leaf,.5f),feet);
            assert(BuildingDoors::Intersects(id,feet,0.f));
            assert(BuildingDoors::Intersects(id,during,.5f));
            assert(BuildingDoors::Sweeps(id,during,1.f,0.f));
        }
        assert(wall && roof && floor);
        assert(hasDoor==(movingParts>0));
        assert(hasDoor==(std::strcmp(DefinitionAt(id).slug,"trade_market")!=0));
        operableEntrances+=hasDoor;
        if(id==13)assert(attached>0);
        totalParts+=unsigned(model->parts.size());totalTriangles+=unsigned(model->CornerCount()/3);
        Model invalid;std::ifstream original(NativeModelPath(model->source),std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(original)),{});
        bytes[0]='X';std::istringstream badMagic(bytes,std::ios::binary);assert(!Load(badMagic,invalid));
        bytes[0]='L';bytes.resize(bytes.size()-1);
        std::istringstream truncated(bytes,std::ios::binary);assert(!Load(truncated,invalid));
    }
    bool mapped[Count]={};
    for(int type=0;type<int(WorldContent::kSiteTypeCount);++type) {
        const int model=ForFacility(type);
        assert(model>=0 && model<Count && !mapped[model]);
        assert(ForStreetParcel(type,false)==model && SourceModel(ForStreetParcel(type,true))==model);
        mapped[model]=true;
        assert(Get(model));
    }
    assert(ForFacility(-1)==-1 && ForFacility(40)==-1 && ForFacility(144)==-1);
    const float thresholds[]={.35f,.45f,.42f,.28f,.65f,.24f,.6f,.45f,.42f,.5f,.45f};
    for(int id=LivingCount;id<PublicSafetyBegin;++id) {
        assert(mapped[id] && DefinitionAt(id).category==Category::Industrial);
        assert(AssetPath(id).find("Models/Industrial/")!=std::string::npos);
        assert(std::abs(MainEntry(id).position.z-thresholds[id-LivingCount])<.001f);
        const auto reservation=Reservation(id);const auto envelope=Envelope(id);const auto approach=ApproachAt(id);
        assert(-reservation.minimum.y-envelope.y*.5f>=approach.south);
        assert(reservation.maximum.y-envelope.y*.5f>=approach.north);
        assert(-reservation.minimum.x-envelope.x*.5f>=approach.west);
        assert(reservation.maximum.x-envelope.x*.5f>=approach.east);
        assert(!GroundRectangles(id).empty() && !IndustrialAnchors(id).empty());
    }
    const float extraThresholds[]={.34f,1.14f,.3f,.24f,.32f,.35f,.42f,.5f,.4f,.45f,.45f,.45f,.36f,.44f,.36f};
    for(int id=PublicSafetyBegin;id<Count;++id) {
        assert(mapped[id] && DefinitionAt(id).category!=Category::Industrial && DefinitionAt(id).category!=Category::Living);
        assert(std::abs(MainEntry(id).position.z-extraThresholds[id-PublicSafetyBegin])<.001f);
        assert(!GroundRectangles(id).empty() && !ApproachAnchors(id).empty());
        const auto reservation=Reservation(id);const auto envelope=Envelope(id);const auto approach=ApproachAt(id);
        assert(-reservation.minimum.y-envelope.y*.5f>=approach.south-.001f);
        assert(reservation.maximum.y-envelope.y*.5f>=approach.north-.001f);
        assert(-reservation.minimum.x-envelope.x*.5f>=approach.west-.001f);
        assert(reservation.maximum.x-envelope.x*.5f>=approach.east-.001f);
    }
    assert(std::abs(Envelope(39).y-28.94f)<.001f);
    assert(MainEntry(33).width==2.45f && MainEntry(33).height==2.75f);
    assert(!GroundContains(15,23-26,14-16,.3f));
    assert(!GroundContains(16,25-28,5.8f-17,.3f));
    assert(!GroundContains(18,18.5f-28,11-18,.3f));
    assert(!GroundContains(18,37.5f-28,11-18,.3f));
    // The research bridge is suspended above the open ground passage between wings.
    for(float sourceX:{18.f,19.9f,21.8f})for(float sourceY:{2.f,7.9f,14.f,26.f})
        assert(!GroundContains(ResearchBegin,sourceX-21.f,sourceY-14.f,.3f));
    // The telecom connection opening must not inherit a solid box across its passage.
    for(float sourceX:{21.f,22.5f,24.f})for(float sourceY:{4.f,6.f,10.f})
        assert(!GroundContains(InfrastructureBegin+2,sourceX-21.f,sourceY-14.f,.3f));
    Part nearWall;nearWall.role=Wall;nearWall.floor=0;nearWall.bounds.minimum={-1,-1,0};nearWall.bounds.maximum={1,1,3};
    Part interiorWall=nearWall;interiorWall.interiorOnly=true;
    Part exteriorWall=nearWall;exteriorWall.exteriorOnly=true;
    Visibility inside;inside.activeFloor=0;
    assert(!PartVisible(interiorWall,{}) && PartVisible(interiorWall,inside));
    assert(PartVisible(exteriorWall,{}) && !PartVisible(exteriorWall,inside));
    const auto eye=CameraProjection::Fixed35().eye;
    assert(PartOpacity(nearWall,{}, {2,2,1.5f},eye)<1);
    assert(PartOpacity(nearWall,{}, {-3,-3,1.5f},eye)==1);
    Part farWall=nearWall;farWall.bounds.minimum.x+=12;farWall.bounds.maximum.x+=12;
    assert(PartOpacity(farWall,{}, {2,2,1.5f},eye)==1);
    for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++)if(std::abs(x)+std::abs(y)==1) {
        const Point source={3,4,5};const auto result=InverseRotate(Rotate(source,x,y),x,y);
        assert(result.x==source.x && result.y==source.y && result.z==source.z);
    }
    assert(ForFacility(0)==0 && ForFacility(14)==25 && ForFacility(20)==14 && ForFacility(39)==39);
    for(int model:{NeighborhoodShop,NeighborhoodTextile}) {
        const auto& body=DefinitionAt(model);
        const auto& base=DefinitionAt(SourceModel(model));
        const auto* mesh=Get(model);
        const auto* source=Get(SourceModel(model));
        const auto scale=AssetScale(model);
        assert(mesh && source && mesh->vertices.size()==source->vertices.size());
        assert(std::abs(body.bodyWidth-(model==NeighborhoodShop?12.f:13.f))<.001f);
        assert(std::abs(body.bodyDepth-(model==NeighborhoodShop?10.4f:9.6f))<.001f);
        assert(body.bodyHeight==base.bodyHeight && MainEntry(model).height==MainEntry(SourceModel(model)).height);
        assert(std::abs(mesh->bounds.maximum.x-source->bounds.maximum.x*scale.x)<.001f);
        assert(std::abs(mesh->bounds.minimum.y-source->bounds.minimum.y*scale.y)<.001f);
        assert(HasOperableMainDoor(model));
    }
    assert(WorldContent::FacilityParcelRadius(4)*8>=Envelope(4).x);
    std::cout<<"PASS: 40 authored models, "<<totalParts<<" named parts, "<<totalTriangles
        <<" triangles; bounds, rotations, role/floor cutaway, selective occlusion, "
        <<operableEntrances<<" operable main entrances and corrupt-file rejection\n";
    const std::string program=std::string("\"")+argv[0]+"\"";
    if(_spawnl(_P_WAIT,argv[0],program.c_str(),"--interior-flags",static_cast<char*>(nullptr))!=0) return 1;
    std::cout<<"PASS: visual-only parts do not create floor or obstacles; collision-only parts block movement\n";
}

