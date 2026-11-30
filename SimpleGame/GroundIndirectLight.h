#pragma once

#include "CameraProjection.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Background {

// Approximate facade footprints for diffuse ground lighting in the 2.5D scene.
// Positions, footprint half-extents and heights are in mesh-local metres.
struct GroundOccluder {
    float x, y, halfX, halfY, height;
    CameraProjection::Point tint={.72f,.59f,.46f};
};

// Pedestrian lamp offsets and orientations use the same mesh-local metres.
struct GroundPathLight {
    float x,y;
    float forwardX=0,forwardY=0;
    float strength=1.f;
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

inline void BakeGroundPathLights(GroundLightField& field,const std::vector<GroundPathLight>& lights) {
    if(lights.empty()) return;
    // The inner reach leaves room for the bilinear support without spilling
    // beyond 3.5 m from an emitter.
    constexpr float spacing=.5f,reach=2.78f,padding=reach+spacing;
    const float maxX=field.minX+field.extentX,maxY=field.minY+field.extentY;
    float lowX=maxX,lowY=maxY,highX=field.minX,highY=field.minY;
    auto visible=[&](const GroundPathLight& light) {
        return light.strength>0 && light.strength<=1 &&
            std::isfinite(light.x+light.y+light.forwardX+light.forwardY) &&
            light.x+reach>=field.minX && light.x-reach<=maxX &&
            light.y+reach>=field.minY && light.y-reach<=maxY;
    };
    for(const auto& light:lights) if(visible(light)) {
        lowX=(std::min)(lowX,light.x-padding);lowY=(std::min)(lowY,light.y-padding);
        highX=(std::max)(highX,light.x+padding);highY=(std::max)(highY,light.y+padding);
    }
    if(lowX>=highX || lowY>=highY) return;
    // Crop to the visible fixtures while retaining the same sample lattice as
    // the camera moves. Every boundary is a multiple of the texel spacing.
    field.pathLampMinX=std::floor((std::max)(lowX,field.minX)/spacing)*spacing;
    field.pathLampMinY=std::floor((std::max)(lowY,field.minY)/spacing)*spacing;
    const float endX=std::ceil((std::min)(highX,maxX)/spacing)*spacing;
    const float endY=std::ceil((std::min)(highY,maxY)/spacing)*spacing;
    field.pathLampExtentX=endX-field.pathLampMinX;
    field.pathLampExtentY=endY-field.pathLampMinY;
    field.pathLampWidth=int(field.pathLampExtentX/spacing);
    field.pathLampHeight=int(field.pathLampExtentY/spacing);
    const float firstX=field.pathLampMinX+spacing*.5f,firstY=field.pathLampMinY+spacing*.5f;
    std::vector<float> energy(size_t(field.pathLampWidth)*field.pathLampHeight,0.f);
    auto smooth=[](float value) {
        const float t=(std::max)(0.f,(std::min)(1.f,value));
        return t*t*(3.f-2.f*t);
    };
    for(const auto& light:lights) if(visible(light)) {
        const int x0=(std::max)(0,int(std::floor((light.x-reach-firstX)/spacing)));
        const int y0=(std::max)(0,int(std::floor((light.y-reach-firstY)/spacing)));
        const int x1=(std::min)(field.pathLampWidth-1,int(std::ceil((light.x+reach-firstX)/spacing)));
        const int y1=(std::min)(field.pathLampHeight-1,int(std::ceil((light.y+reach-firstY)/spacing)));
        const float direction=std::hypot(light.forwardX,light.forwardY);
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
            const float dx=firstX+x*spacing-light.x,dy=firstY+y*spacing-light.y;
            const float distance2=dx*dx+dy*dy;
            if(distance2>=reach*reach) continue;
            const float distance=std::sqrt(distance2);
            float beam=1.f;
            if(direction>.001f && distance>.001f) {
                const float cosine=(dx*light.forwardX+dy*light.forwardY)/(distance*direction);
                beam=.08f+.92f*smooth((cosine+.30f)/.86f);
            }
            const float cutoff=smooth((reach-distance)/.91f);
            const float source=light.strength*beam*cutoff/(1.f+.47f*distance2);
            float& sample=energy[size_t(y)*field.pathLampWidth+x];
            sample+=(1.f-sample)*source;
        }
    }
    field.pathLamps.resize(energy.size());
    for(size_t i=0;i<energy.size();++i) field.pathLamps[i]=static_cast<unsigned char>(energy[i]*255.f+.5f);
}

inline GroundLightField BuildGroundLightField(int radiusTiles,const std::vector<GroundOccluder>& occluders,
    const std::vector<GroundPathLight>& lights={}) {
    if(radiusTiles<0 || (occluders.empty() && lights.empty())) return {};
    constexpr float spacing=2.f;
    GroundLightField field;
    // Both this spacing and the bounds are multiples of 2 m. Moving the mesh
    // origin by a 4 m world tile keeps every overlapping sample at the same point.
    field.width=field.height=radiusTiles*4+2;
    field.extentX=field.extentY=float(field.width)*spacing;
    field.minX=field.minY=-field.extentX*.5f;
    const float first=field.minX+spacing*.5f;
    BakeGroundPathLights(field,lights);
    if(occluders.empty()) return field;

    struct Sample {float occlusion=0, red=0, green=0, blue=0;};
    std::vector<Sample> samples(size_t(field.width)*field.height);
    auto smooth=[](float value) {
        const float t=(std::max)(0.f,(std::min)(1.f,value));
        return t*t*(3.f-2.f*t);
    };
    for(const auto& wall:occluders) {
        if(wall.height<=0 || wall.halfX<=0 || wall.halfY<=0 ||
            !std::isfinite(wall.x+wall.y+wall.halfX+wall.halfY+wall.height+
                wall.tint.x+wall.tint.y+wall.tint.z)) continue;
        const float skyReach=(std::min)(24.f,6.f+wall.height*1.1f);
        const float bounceReach=(std::min)(18.f,5.f+wall.height*.83f);
        const float lowX=(wall.x-wall.halfX-skyReach-first)/spacing;
        const float lowY=(wall.y-wall.halfY-skyReach-first)/spacing;
        const float highX=(wall.x+wall.halfX+skyReach-first)/spacing;
        const float highY=(wall.y+wall.halfY+skyReach-first)/spacing;
        const float last=float(field.width-1);
        if(lowX>last || lowY>last || highX<0 || highY<0) continue;
        const int x0=int(std::floor((std::max)(0.f,lowX)));
        const int y0=int(std::floor((std::max)(0.f,lowY)));
        const int x1=int(std::ceil((std::min)(last,highX)));
        const int y1=int(std::ceil((std::min)(last,highY)));

        const float skyAtWall=.47f+.36f*smooth(wall.height/15.f);
        const float bounceAtWall=.14f+.27f*smooth(wall.height/13.f);
        for(int y=y0;y<=y1;++y) {
            const float dy=std::abs(first+y*spacing-wall.y)-wall.halfY;
            const float outsideY=(std::max)(0.f,dy);
            for(int x=x0;x<=x1;++x) {
                const float dx=std::abs(first+x*spacing-wall.x)-wall.halfX;
                const float outsideX=(std::max)(0.f,dx);
                const float distance=std::sqrt(outsideX*outsideX+outsideY*outsideY);
                if(distance>=skyReach) continue;
                const float horizon=wall.height/(wall.height+distance*.80f);
                const float sky=skyAtWall*horizon*smooth(1.f-distance/skyReach);
                // The perimeter of the facade returns light to the ground.
                // Mask the interior so the occluder cannot brighten its own floor.
                const float inside=(std::max)(0.f,-(std::max)(dx,dy));
                const float bounce=bounceAtWall*smooth(1.f-distance/bounceReach)*smooth(1.f-inside/3.f);
                auto& sample=samples[size_t(y)*field.width+x];
                sample.occlusion+=(1.f-sample.occlusion)*sky;
                sample.red+=bounce*wall.tint.x;
                sample.green+=bounce*wall.tint.y;
                sample.blue+=bounce*wall.tint.z;
            }
        }
    }

    field.pixels.resize(samples.size()*4);
    auto encode=[](float value,float limit) {
        return static_cast<unsigned char>((std::max)(0.f,(std::min)(value,limit))*255.f+.5f);
    };
    for(size_t i=0;i<samples.size();++i) {
        const auto& sample=samples[i];
        field.pixels[i*4]=encode(sample.occlusion,.90f);
        field.pixels[i*4+1]=encode(sample.red,.48f);
        field.pixels[i*4+2]=encode(sample.green,.48f);
        field.pixels[i*4+3]=encode(sample.blue,.48f);
    }
    return field;
}

} // namespace Background
