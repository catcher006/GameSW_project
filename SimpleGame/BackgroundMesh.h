#pragma once
#include "BackgroundSpace.h"
#include "CameraProjection.h"

namespace Background {
struct Triangle {Point points[3],normal;Role role;unsigned sourceId;};
using Mesh=std::vector<Triangle>;

// Approximate facade footprints for diffuse ground lighting in the 2.5D scene.
// Positions, footprint half-extents and heights are in mesh-local metres.
struct GroundOccluder {
    float x, y, halfX, halfY, height;
    CameraProjection::Point tint={.72f,.59f,.46f};
};

struct GroundLightField {
    int width=0, height=0;
    float minX=0, minY=0, extentX=1, extentY=1;
    // Linear RGBA8. R is sky occlusion and GBA is diffuse return RGB. Row zero
    // starts at minY. The map bounds refer to texel edges, ready for bilinear UVs.
    std::vector<unsigned char> pixels;
    int pathLampWidth=0,pathLampHeight=0;
    float pathLampMinX=0,pathLampMinY=0,pathLampExtentX=1,pathLampExtentY=1;
    // Linear R8. This finer field contains the fixed spatial falloff of the
    // lamps. The renderer applies time-of-day intensity at draw time.
    std::vector<unsigned char> pathLamps;
};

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
}
