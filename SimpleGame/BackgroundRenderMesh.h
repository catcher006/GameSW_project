#pragma once
#include "BackgroundGeometry.h"
#include "BackgroundAppearance.h"
#include "CameraProjection.h"
#include "GroundIndirectLight.h"
#include <stdexcept>
#include <utility>

namespace Background {
struct RenderVertex {CameraProjection::Point position,normal;float r,g,b,a,u,v,material;
    float roughness=.85f,normalStrength=0.f,detailMeters=.25f,metallic=0;
    float emissiveR=0,emissiveG=0,emissiveB=0,occlusion=1;
    float drainageProximity=0,pavingFinish=0;};
struct RenderMesh {
    std::vector<RenderVertex> vertices;
    std::vector<int> layers;
    Mesh ground;
    std::array<CameraProjection::Point,2> lamps={};
    int lampCount=0;
    GroundLightField groundLight;
};
// CPU-only conversion. No window API, OpenGL context or image decoding is required.
namespace Detail {
class RenderMeshBuilder {
    using Point=CameraProjection::Point;
    using Vertex=RenderVertex;
    RenderMesh result;
    std::vector<Vertex>& scene=result.vertices;
    std::vector<int>& sceneLayers=result.layers;
    Mesh& groundMesh=result.ground;
    std::array<Point,2>& lampPositions=result.lamps;
    const Space& backgroundSpace;
    const Appearance& backgroundLook;
    static void Require(bool value,const char* reason) {if(!value) throw std::invalid_argument(reason);}
void Quad(Point a,Point b,Point c,Point d,Point normal,Point color,int material=-1,float repeat=4) {
    Vertex v[4];Point corners[]={a,b,c,d};
    for(int i=0;i<4;i++) v[i]={corners[i],normal,color.x,color.y,color.z,1,
        normal.z>.9f?corners[i].x/repeat:0,normal.z>.9f?corners[i].y/repeat:0,float(material)};
    for(int i:{0,1,2,0,2,3}) scene.push_back(v[i]);
}
void Flat(float x0,float y0,float x1,float y1,float z,Point color,int material=-1,float repeat=4) {
    Quad({x0,y0,z},{x1,y0,z},{x1,y1,z},{x0,y1,z},{0,0,1},color,material,repeat);
}
void Box(float x,float y,float z,float w,float d,float h,Point color,int material=-1) {
    float X=x+w,Y=y+d,Z=z+h;
    Quad({x,y,z},{X,y,z},{X,y,Z},{x,y,Z},{0,-1,0},color,material);
    Quad({X,y,z},{X,Y,z},{X,Y,Z},{X,y,Z},{1,0,0},color,material);
    Quad({X,Y,z},{x,Y,z},{x,Y,Z},{X,Y,Z},{0,1,0},color,material);
    Quad({x,Y,z},{x,y,z},{x,y,Z},{x,Y,Z},{-1,0,0},color,material);
    Flat(x,y,X,Y,Z,color,material);
}
void StyledBox(float x,float y,float z,float w,float d,float h,const Look& look) {
    const size_t first=scene.size();Box(x,y,z,w,d,h,{look.color.x,look.color.y,look.color.z},look.cell);
    for(size_t i=first;i<scene.size();i++) {scene[i].roughness=look.roughness;scene[i].metallic=look.metallic;
        scene[i].pavingFinish=static_cast<float>(look.pavingFinish);}
}
void Tree(const Background::Prop& prop) {
    const float x=prop.position.x,y=prop.position.y,z=prop.position.z;
    const bool shrub=prop.kind==Background::PropKind::Shrub;
    const float rx=prop.size.x*.5f,ry=prop.size.y*.5f,rz=prop.size.z*(shrub?.5f:.35483871f);
    const float centerZ=z+prop.size.z-rz;
    const auto trunk=backgroundLook.For(Background::Role::Trunk),leaf=backgroundLook.For(Background::Role::Canopy);
    if(prop.kind==Background::PropKind::StreetTree) {
        Box(x-.19f,y-.19f,z,.38f,.38f,prop.size.z*.6f,{trunk.color.x,trunk.color.y,trunk.color.z},trunk.cell);
        // Branch-supported overlapping foliage masses replace the single spherical canopy.
        const float angles[]={.2f,1.3f,2.5f,3.6f,4.8f};
        for(int i=0;i<5;i++) {
            const float dx=std::cos(angles[i])*prop.size.x*.22f,dy=std::sin(angles[i])*prop.size.y*.22f;
            const float branchZ=z+prop.size.z*(.48f+.045f*i);
            Box(x+(std::min)(0.f,dx),y+(std::min)(0.f,dy),branchZ,
                std::abs(dx)+.13f,std::abs(dy)+.13f,.12f,{trunk.color.x,trunk.color.y,trunk.color.z});
            auto crown=prop;crown.kind=PropKind::Shrub;crown.position={x+dx,y+dy,branchZ};
            crown.size={prop.size.x*.67f,prop.size.y*.67f,prop.size.z*.36f};
            Tree(crown);
        }return;
    }
    if(!shrub) Box(x-prop.collisionSize.x*.5f,y-prop.collisionSize.y*.5f,z,prop.collisionSize.x,prop.collisionSize.y,
        prop.collisionSize.z,{trunk.color.x,trunk.color.y,trunk.color.z},trunk.cell);
    // Temporary geometry: canopy shape, height and shadow can be checked without art.
    const float pi=3.14159265359f;
    auto p=[&](float latitude,float longitude) {
        return Point{x+rx*std::sin(latitude)*std::cos(longitude),
            y+ry*std::sin(latitude)*std::sin(longitude),centerZ+rz*std::cos(latitude)};
    };
    for(int row=0;row<8;row++) for(int col=0;col<12;col++) {
        Point corners[]={p(row*pi/8,col*2*pi/12),p((row+1)*pi/8,col*2*pi/12),
            p((row+1)*pi/8,(col+1)*2*pi/12),p(row*pi/8,(col+1)*2*pi/12)};
        for(int i:{0,1,2,0,2,3}) {
            Point n=CameraProjection::Unit({(corners[i].x-x)/(rx*rx),(corners[i].y-y)/(ry*ry),(corners[i].z-centerZ)/(rz*rz)});
            scene.push_back({corners[i],n,leaf.color.x,leaf.color.y,leaf.color.z,1,0,0,float(leaf.cell)});
        }
    }
}
void Build() {
    scene.clear();
    groundMesh=Background::BuildGroundMesh(backgroundSpace);
    for(const auto& triangle:groundMesh) {
        const auto& look=backgroundLook.For(triangle.role,triangle.sourceId);
        Require(look.repeatMeters>0,"Invalid material repeat scale");
        Require(std::isfinite(look.roughness+look.normalStrength+look.detailMeters+look.metallic) &&
            look.roughness>=.08f && look.roughness<=1 && look.normalStrength>=0 &&
            look.normalStrength<=1 && look.detailMeters>0 && look.metallic>=0 && look.metallic<=1,"Invalid surface response");
        for(const auto& p:triangle.points) scene.push_back({{p.x,p.y,p.z},
            {triangle.normal.x,triangle.normal.y,triangle.normal.z},look.color.x,look.color.y,look.color.z,1,
            p.x/look.repeatMeters,p.y/look.repeatMeters,float(look.cell),
            look.roughness,look.normalStrength,look.detailMeters,look.metallic,
            0.f,0.f,0.f,1.f,0.f,static_cast<float>(look.pavingFinish)});
    }
    int lampIndex=0;
    for(const auto& prop:backgroundSpace.props) {
        if(prop.kind==Background::PropKind::Tree || prop.kind==Background::PropKind::Shrub || prop.kind==Background::PropKind::StreetTree) Tree(prop);
        else if(prop.kind==Background::PropKind::Planter) {
            const auto rim=backgroundLook.For(Role::Metal,prop.id);const float x=prop.position.x-prop.size.x*.5f,
                y=prop.position.y-prop.size.y*.5f,z=prop.position.z,w=prop.size.x,d=prop.size.y,h=prop.size.z;
            StyledBox(x,y,z,w,.12f,h,rim);StyledBox(x,y+d-.12f,z,w,.12f,h,rim);
            StyledBox(x,y,z,.12f,d,h,rim);StyledBox(x+w-.12f,y,z,.12f,d,h,rim);
        } else if(prop.kind==Background::PropKind::Bollard) {
            const auto metal=backgroundLook.For(Role::Metal),light=backgroundLook.For(Role::Guidance);
            StyledBox(prop.position.x-.12f,prop.position.y-.12f,prop.position.z,.24f,.24f,prop.size.z,metal);
            StyledBox(prop.position.x-.125f,prop.position.y-.125f,prop.position.z+.75f,.25f,.25f,.035f,light);
        }
        else if(prop.kind==Background::PropKind::Guardrail) {
            const auto look=backgroundLook.For(Background::Role::Guardrail,prop.id);
            const Point color={look.color.x,look.color.y,look.color.z};
            const float x=prop.position.x-prop.size.x*.5f,y=prop.position.y-prop.size.y*.5f,z=prop.position.z;
            Box(x,y,z+prop.size.z*.65f,prop.size.x,prop.size.y,.22f,color,look.cell);
            for(float offset=.2f;offset<prop.size.x;offset+=2)
                Box(x+offset,y,z,.12f,prop.size.y,prop.size.z*.8f,color,look.cell);
        } else if(prop.kind==Background::PropKind::Rock) {
            const auto look=backgroundLook.For(Background::Role::Rock,prop.id);
            Box(prop.position.x-prop.size.x*.5f,prop.position.y-prop.size.y*.5f,prop.position.z,
                prop.size.x,prop.size.y,prop.size.z,{look.color.x,look.color.y,look.color.z},look.cell);
        } else {
            const auto pole=backgroundLook.For(Background::Role::LampPole),head=backgroundLook.For(Background::Role::LampHead);
            const float x=prop.position.x,y=prop.position.y,z=prop.position.z,w=prop.collisionSize.x,d=prop.collisionSize.y;
            StyledBox(x-w*.5f,y-d*.5f,z,w,d,prop.size.z-.18f,pole);
            StyledBox(x-w*.5f,y-d*.5f,z+prop.size.z-.18f,prop.size.x,prop.size.y,.18f,head);
            Require(lampIndex<2,"Preview supports two lamps");
            lampPositions[lampIndex++]={x+prop.size.x-1.5f*w,y,z+prop.size.z-.23f};
        }
    }
    result.lampCount=lampIndex;
    sceneLayers.assign(scene.size()/3,3);
    for(size_t i=0;i<groundMesh.size();i++) {
        const auto role=groundMesh[i].role;
        sceneLayers[i]=role==Background::Role::Road?1:
            role==Background::Role::WhitePaint || role==Background::Role::YellowPaint?2:
            role==Background::Role::Curb?3:0;
    }
}

public:
    RenderMeshBuilder(const Space& space,const Appearance& appearance):backgroundSpace(space),backgroundLook(appearance) {}
    RenderMesh Finish() {Build();return std::move(result);}
};
}
inline RenderMesh BuildRenderMesh(const Space& space,const Appearance& appearance) {
    return Detail::RenderMeshBuilder(space,appearance).Finish();
}
}
