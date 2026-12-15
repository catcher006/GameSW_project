#pragma once

#include "ModularBuildingModel.h"

#include <memory>
#include <mutex>

namespace BuildingDoors {
using ModularBuildings::Point;
using ModularBuildings::Bounds;

enum class Style { Hinge, Slide, Shutter };

struct Transform {
    float cosine=1.f, sine=0.f;
    Point offset{};
};

inline Point Apply(const Transform& t,Point p) {
    return {t.cosine*p.x-t.sine*p.y+t.offset.x,
        t.sine*p.x+t.cosine*p.y+t.offset.y,p.z+t.offset.z};
}

struct Leaf {
    Bounds bounds;
    Point pivot{};
    float motion=0.f; // Hinge angle (radians) or straight travel (metres).
};

struct Assembly {
    Style style=Style::Hinge;
    std::vector<Leaf> leaves;
    std::vector<int> partLeaf;
    float sweepDistance=0.f;
};

inline bool IsFixed(const ModularBuildings::Part& part) {
    return part.name.find("_perimeter_")!=std::string::npos ||
        part.name.find("_sill_insert_")!=std::string::npos;
}

inline Assembly BuildAssembly(int id,const ModularBuildings::Model& model) {
    Assembly door;
    door.partLeaf.assign(model.parts.size(),-1);
    const auto& entry=ModularBuildings::MainEntry(id);

    // These exports contain either a single glazed panel or stacked shutter
    // sections. The remaining paired leaves have pull hardware by the seam.
    if(id==1 || ModularBuildings::SourceModel(id)==2 || id==4) door.style=Style::Slide;
    if(id>=14 && id<=17) door.style=Style::Shutter;
    const bool paired=door.style==Style::Hinge && id!=0;

    std::array<Bounds,2> bounds;
    std::array<bool,2> present={{false,false}};
    for(size_t i=0;i<model.parts.size();++i) {
        const auto& part=model.parts[i];
        if(!ModularBuildings::IsOperableMainDoorPart(id,part) || IsFixed(part)) continue;
        const float center=(part.bounds.minimum.x+part.bounds.maximum.x)*.5f;
        const int leaf=paired && center>entry.position.x+.015f?1:0;
        bounds[leaf].Add(part.bounds.minimum);
        bounds[leaf].Add(part.bounds.maximum);
        present[leaf]=true;
        door.partLeaf[i]=leaf;
    }
    constexpr float quarterTurn=1.570796327f;
    for(int slot=0;slot<int(bounds.size());++slot) {
        if(!present[slot]) continue;
        const auto& box=bounds[slot];
        Leaf leaf;
        leaf.bounds=box;
        if(door.style==Style::Hinge) {
            const bool right=id==0 || slot==1;
            leaf.pivot={right?box.maximum.x:box.minimum.x,
                (box.minimum.y+box.maximum.y)*.5f,box.minimum.z};
            // MainEntry faces local -Y, regardless of the parcel rotation.
            leaf.motion=right?quarterTurn:-quarterTurn;
            const float radius=std::hypot(box.maximum.x-box.minimum.x,box.maximum.y-box.minimum.y);
            door.sweepDistance=(std::max)(door.sweepDistance,radius*quarterTurn);
        } else {
            leaf.motion=door.style==Style::Slide?
                entry.position.x+entry.width*.5f-box.minimum.x+.04f:
                box.maximum.z-box.minimum.z+.08f;
            door.sweepDistance=(std::max)(door.sweepDistance,std::abs(leaf.motion));
        }
        const int leafIndex=int(door.leaves.size());
        for(auto& part:door.partLeaf)
            if(part==slot) part=leafIndex;
        door.leaves.push_back(leaf);
    }
    return door;
}

inline const Assembly* Get(int model) {
    if(model<0 || model>=ModularBuildings::ModelCount) return nullptr;
    static std::array<std::unique_ptr<Assembly>,ModularBuildings::ModelCount> assemblies;
    static std::array<std::once_flag,ModularBuildings::ModelCount> prepared;
    std::call_once(prepared[model],[model] {
        if(const auto* asset=ModularBuildings::Get(model))
            assemblies[model]=std::make_unique<Assembly>(BuildAssembly(model,*asset));
    });
    return assemblies[model].get();
}

inline bool IsMovingPart(int model,size_t partIndex) {
    const auto* door=Get(model);
    return door && partIndex<door->partLeaf.size() && door->partLeaf[partIndex]>=0;
}

inline Transform LeafTransform(const Assembly& door,const Leaf& leaf,float progress) {
    Transform t;
    if(door.style==Style::Slide) {
        t.offset.x=leaf.motion*progress;
    } else if(door.style==Style::Shutter) {
        t.offset.z=leaf.motion*progress;
    } else {
        const float angle=leaf.motion*progress;
        t.cosine=std::cos(angle);
        t.sine=std::sin(angle);
        const auto rotated=Apply(t,leaf.pivot);
        t.offset={leaf.pivot.x-rotated.x,leaf.pivot.y-rotated.y,0.f};
    }
    return t;
}

inline Transform PartTransform(int model,size_t partIndex,float progress) {
    const auto* door=Get(model);
    if(!door || partIndex>=door->partLeaf.size() || door->partLeaf[partIndex]<0) return {};
    return LeafTransform(*door,door->leaves[door->partLeaf[partIndex]],progress);
}

inline bool Intersects(int model,Point feet,float progress,float radius=.30f,float height=1.70f) {
    const auto* door=Get(model);
    if(!door) return false;
    for(const auto& leaf:door->leaves) {
        const auto t=LeafTransform(*door,leaf,progress);
        const auto& box=leaf.bounds;
        const float z=feet.z-t.offset.z;
        if(z+height<=box.minimum.z || z+.02f>=box.maximum.z) continue;
        const float x=feet.x-t.offset.x,y=feet.y-t.offset.y;
        const float localX=t.cosine*x+t.sine*y,localY=-t.sine*x+t.cosine*y;
        const float dx=(std::max)({box.minimum.x-localX,localX-box.maximum.x,0.f});
        const float dy=(std::max)({box.minimum.y-localY,localY-box.maximum.y,0.f});
        if(dx*dx+dy*dy<radius*radius) return true;
    }
    return false;
}

inline bool Sweeps(int model,Point feet,float from,float to,float radius=.30f,float height=1.70f) {
    const auto* door=Get(model);
    if(!door || door->leaves.empty()) return false;
    const auto& entry=ModularBuildings::MainEntry(model).position;
    if(std::abs(feet.x-entry.x)>door->sweepDistance+6.f ||
        std::abs(feet.y-entry.y)>door->sweepDistance+2.f) return false;
    const int steps=(std::max)(1,int(std::ceil(door->sweepDistance*std::abs(to-from)/.04f)));
    for(int step=1;step<=steps;++step)
        if(Intersects(model,feet,from+(to-from)*float(step)/steps,radius,height)) return true;
    return false;
}
} // namespace BuildingDoors
