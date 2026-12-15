#pragma once
#include "CameraProjection.h"
#include "FacilityCatalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <iosfwd>
#include <stdexcept>
#include <string>
#include <vector>

namespace ModularBuildings {
using Point=CameraProjection::Point;
constexpr int LivingCount=14,IndustrialCount=11,PublicSafetyCount=6,ResearchCount=4,InfrastructureCount=5;
constexpr int PublicSafetyBegin=25,ResearchBegin=31,InfrastructureBegin=35,Count=40;
constexpr int NeighborhoodShop=Count,NeighborhoodTextile=Count+1,ModelCount=Count+2;
inline int SourceModel(int id) {return id==NeighborhoodShop?2:id==NeighborhoodTextile?11:id;}
inline Point AssetScale(int id) {
    if(id==NeighborhoodShop)return {12.f/16.f,10.4f/12.8f,1.f};
    if(id==NeighborhoodTextile)return {13.f/15.6f,9.6f/11.4f,1.f};
    return {1,1,1};
}
enum class Category {Living,Industrial,PublicSafety,Research,Infrastructure};
enum Role : unsigned {Structural,Wall,Roof,Floor,Window,Door,Frame,Equipment,Canopy,Detail};
constexpr unsigned RoofAttached=0x100;
constexpr unsigned CollisionOnly=0x200,VisualOnly=0x400;
constexpr unsigned InteriorOnly=0x800,ExteriorOnly=0x1000;
struct Definition {const char* slug; float bodyWidth,bodyDepth,bodyHeight;float envelopeWidth,envelopeDepth,envelopeHeight;Category category=Category::Living;};
inline const Definition& DefinitionAt(int id) {
    static const Definition definitions[Count]={
        {"detached_residence",12,9.6f,6.75f,13.8f,11.4f,7.35f},
        {"shared_residence",28,17.6f,23.1f,28,22.616f,24.5f},
        {"daily_supply_shop",16,12.8f,5.3f,17.4f,18.7f,5.85f},
        {"trade_market",36,24,10.8f,38.64f,26.72f,10.8f},
        {"common_storage",54,32,10.36f,55.92f,39.86f,11.88f},
        {"health_center",34,24,9.85f,34.65f,35.9f,10.9f},
        {"education_archive",34,26,10.65f,35.74f,31.44f,11.12f},
        {"crop_production",36,26,7.6f,36.8f,27.02f,7.88f},
        {"livestock_food",40,27,8.75f,41.18f,29.4f,8.75f},
        {"food_processing",44,24.6f,7.6f,44.528f,29.6f,10.3f},
        {"public_wash",19.2f,13.2f,6.25f,19.92f,18.2f,6.5f},
        {"textile_workshop",15.6f,11.4f,6.18f,15.68f,16.54f,6.43f},
        {"transit_terminal",46,16.8f,8.1f,47.08f,47.14f,8.1f},
        {"public_shelter",23.2f,16,4.65f,23.32f,25.92f,5.6f},
        {"fabrication_repair_workshop",24,18,7.8f,24,18,9.2f,Category::Industrial},
        {"mineral_extraction_sorting",52,32,12.4f,52,32,16,Category::Industrial},
        {"waste_resource_recovery",56,34,11,56,34,13.8f,Category::Industrial},
        {"metal_refining_alloy_plant",60,38,14.4f,60,38,21.5f,Category::Industrial},
        {"advanced_materials_plant",56,36,12,56,36,17.2f,Category::Industrial},
        {"construction_components_factory",66,34,11.8f,66,34,14.5f,Category::Industrial},
        {"precision_parts_works",40,26,9.5f,40,26,12,Category::Industrial},
        // The elevated gantry mounts extend 3 cm south of the body origin box.
        {"civil_assembly_works",74,44,15.2f,74,44.08f,18.8f,Category::Industrial},
        {"electronics_optical_works",44,30,10.8f,44,30,13.5f,Category::Industrial},
        {"microfabrication_factory",64,40,12.4f,64,40,16.6f,Category::Industrial},
        {"biomaterials_pharma_factory",48,34,10.8f,48,34,14.5f,Category::Industrial},
        {"city_administration_hall",38,25,10.8f,38,25,13.2f,Category::PublicSafety},
        {"central_government_office",62,40,17.4f,62,40,21.8f,Category::PublicSafety},
        {"national_archive",44,30,12.5f,44,30,16,Category::PublicSafety},
        {"community_police_station",34,24,9.8f,34,24,12.2f,Category::PublicSafety},
        {"fire_rescue_station",34,25,9.4f,34,25,13.5f,Category::PublicSafety},
        {"peacetime_garrison",48,32,11.6f,48,32,14.8f,Category::PublicSafety},
        {"information_electronics_institute",42,28,11.4f,42,28,14.8f,Category::Research},
        {"mechanical_applied_physics_institute",50,34,13.2f,50,34,17.2f,Category::Research},
        {"materials_nanotechnology_institute",42,30,11.8f,42,30,15.4f,Category::Research},
        {"life_environment_institute",46,32,11.4f,46,32,14.2f,Category::Research},
        {"integrated_power_facility",62,38,12.8f,62,38,17.6f,Category::Infrastructure},
        {"integrated_water_facility",56,38,9.8f,56,38,13.8f,Category::Infrastructure},
        {"telecom_exchange_control_station",42,28,10.8f,42,28,17.4f,Category::Infrastructure},
        {"compute_data_center",52,34,13.2f,52,34,17.2f,Category::Infrastructure},
        {"public_broadcast_warning_station",38,28,10.6f,38,28.94f,18.2f,Category::Infrastructure}
    };
    if(id==NeighborhoodShop || id==NeighborhoodTextile) {
        static const auto variants=[] {
            std::array<Definition,2> result;
            for(int i=NeighborhoodShop;i<ModelCount;++i) {
                auto d=definitions[SourceModel(i)];const auto scale=AssetScale(i);
                d.slug=i==NeighborhoodShop?"neighborhood_supply_shop":"neighborhood_textile_workshop";
                d.bodyWidth*=scale.x;d.bodyDepth*=scale.y;
                d.envelopeWidth*=scale.x;d.envelopeDepth*=scale.y;result[i-Count]=d;
            }
            return result;
        }();
        return variants[id-Count];
    }
    if(id<0 || id>=Count) throw std::out_of_range("Modular building model id");
    return definitions[id];
}
inline const char* Directory(int id) {
    switch(DefinitionAt(id).category) {
    case Category::Living:return "Living";
    case Category::Industrial:return "Industrial";
    case Category::PublicSafety:return "PublicSafety";
    case Category::Research:return "Research";
    case Category::Infrastructure:return "Infrastructure";
    }return "";
}
inline std::string AssetPath(int id) {return std::string("Assets/Models/")+Directory(id)+"/"+DefinitionAt(SourceModel(id)).slug+".lfbm";}
inline int ForFacility(int type) {
    using WorldContent::FacilityType;
    using WorldContent::TypeId;
    static_assert(Count==TypeId(FacilityType::Count),"Each facility type needs a unique model");
    if(type<0 || type>=Count)return -1;
    if(type<TypeId(FacilityType::CityAdministrationHall))return type;
    if(type<TypeId(FacilityType::FabricationRepairWorkshop))
        return PublicSafetyBegin+type-TypeId(FacilityType::CityAdministrationHall);
    if(type<TypeId(FacilityType::InformationElectronicsInstitute))
        return LivingCount+type-TypeId(FacilityType::FabricationRepairWorkshop);
    return type;
}
inline int ForStreetParcel(int type,bool neighborhoodSize) {
    const int model=ForFacility(type);
    if(neighborhoodSize && model==2)return NeighborhoodShop;
    if(neighborhoodSize && model==11)return NeighborhoodTextile;
    return model;
}
// v2 UV0 has the glTF top-left image origin and already includes material
// tiling. Colors and AO are linear; v1 receives neutral UV/AO/material values.
struct Vertex {float x,y,z,nx,ny,nz,r,g,b,a;float u=0,v=0,ao=1;};
struct Material {
    std::string name="legacy";
    float roughness=.75f,metallic=0,normalStrength=0,textureScale=1;
    float detailStrength=0,weathering=0,aoStrength=1,specularLevel=.5f;
    // Mapping 0 uses local metre triplanar coordinates, 1 uses UV0. Flags bit0
    // marks dielectric glass; texture layer0 disables photographed maps and
    // layer9 uses the model's own UV-mapped basecolor image.
    unsigned textureLayer=0,mappingMode=0,flags=0;
};
struct Bounds {Point minimum={1e30f,1e30f,1e30f},maximum={-1e30f,-1e30f,-1e30f};
    void Add(Point p) {minimum={(std::min)(minimum.x,p.x),(std::min)(minimum.y,p.y),(std::min)(minimum.z,p.z)};
        maximum={(std::max)(maximum.x,p.x),(std::max)(maximum.y,p.y),(std::max)(maximum.z,p.z)};}
};
struct Part {std::string name;int floor;unsigned role,side,first,count;Bounds bounds;bool roofAttached=false;unsigned material=0;
    bool collisionOnly=false,visualOnly=false,interiorOnly=false,exteriorOnly=false;
    unsigned firstVertex=0,firstIndex=UINT32_MAX;};
struct PartIndices {std::vector<std::uint16_t> shortIndices;std::vector<unsigned> wideIndices;};
struct Model {std::vector<Part> parts;std::vector<Vertex> vertices;Bounds bounds;std::string source;std::vector<Material> materials;unsigned version=1;
    // LFBM part offsets address triangle corners. Scaled variants share this topology.
    std::shared_ptr<const PartIndices> indices;
    size_t CornerCount() const {return parts.empty()?0:size_t(parts.back().first)+parts.back().count;}
    unsigned FirstVertex(const Part& p) const {return indices?p.firstVertex:p.first;}
    unsigned LocalIndex(const Part& p,unsigned corner) const {
        const unsigned local=corner-p.first;
        if(p.firstIndex==UINT32_MAX) return local;
        return p.count<=UINT16_MAX?indices->shortIndices[p.firstIndex+local]:indices->wideIndices[p.firstIndex+local];
    }
    const Vertex& Corner(const Part& p,unsigned corner) const {return vertices[FirstVertex(p)+LocalIndex(p,corner)];}
};
struct Anchor {const char* name;unsigned side;Point position;float width,height,clearance;const char* kind="passage";};
const std::vector<Bounds>& GroundRectangles(int id);
const std::vector<Anchor>& ApproachAnchors(int id);
Point MainPassageEnd(int id);
inline const std::vector<Anchor>& IndustrialAnchors(int id) {return ApproachAnchors(id);}
inline bool GroundContains(int id,float x,float y,float clearance=0) {
    if(DefinitionAt(id).category==Category::Living) {
        const auto& body=DefinitionAt(id);
        return std::abs(x)<body.bodyWidth*.5f+clearance &&
            std::abs(y)<body.bodyDepth*.5f+clearance;
    }
    for(const auto& box:GroundRectangles(id))
        if(x>box.minimum.x-clearance && x<box.maximum.x+clearance &&
            y>box.minimum.y-clearance && y<box.maximum.y+clearance)return true;
    return false;
}
bool Load(std::istream& input,Model& target,std::string* error=nullptr);
#ifdef _WIN32
std::wstring NativeModelPath(const std::string& path);
#else
const std::string& NativeModelPath(const std::string& path);
#endif
const std::array<std::string,5>& ModelRoots();
const Model* Get(int id);

inline Point Envelope(int id) {
    // Conservative root-centred reservations are independent of file availability.
    // Geometry keeps its authored asymmetric exterior and is never fitted to this box.
    const auto& d=DefinitionAt(id);return {d.envelopeWidth,d.envelopeDepth,d.envelopeHeight};
}
struct Approaches {float south,north,west,east;};
inline Approaches ApproachAt(int id) {
    if(DefinitionAt(id).category==Category::Living)return {};
    static const Approaches values[Count-LivingCount]={
        {8,0,0,0},{11,0,11,0},{12,0,0,0},{12,0,0,5},{9,0,0,4},
        {12,0,0,0},{8,0,0,0},{26,0,0,0},{12,0,0,0},{14,5.5f,0,0},{12,5.5f,0,0},
        {6,0,0,0},
        {16,0,0,0},
        {8,0,0,0},
        {11,0,0,0},
        {12,0,0,0},
        {12,4,0,0},
        {5.5f,9,0,0},
        {18,9,0,0},
        {5,7,0,0},
        {5,7,4,0},
        {14,6,0,0},
        {4,0,0,11},
        {10,0,0,0},
        {11,0,0,0},
        {5.5f,4,9,0}
    };
    return values[id-LivingCount];
}
inline Bounds Reservation(int id,float minimumClearance=1.5f) {
    const auto size=Envelope(id);const auto c=ApproachAt(id);Bounds bounds;
    bounds.minimum={-size.x*.5f-(std::max)(minimumClearance,c.west),-size.y*.5f-(std::max)(minimumClearance,c.south),0};
    bounds.maximum={size.x*.5f+(std::max)(minimumClearance,c.east),size.y*.5f+(std::max)(minimumClearance,c.north),size.z};
    return bounds;
}
struct Entry {Point position;float width,height;float approachClearance=0;};
inline Entry MainEntry(int id) {
    // Authored entry_main anchors, in body-origin metres. Storage uses the
    // accessible administration door rather than the 1.2 m loading dock.
    static const Entry entries[Count]={
        {{2.55f,-4.8f,.3f},1.5f,2.4f},{{0,-8.8f,.3f},2.8f,2.7f},
        {{-.9f,-6.4f,.18f},2.6f,2.6f},{{0,-12,.16f},6.4f,4.96f},
        {{22.5f,-16,.24f},2.1f,2.65f},{{4,-12,.25f},3.6f,2.65f},
        {{-4,-13,.2f},3,2.65f},{{0,-13,.2f},3.4f,2.95f},
        {{-8,-13.5f,.15f},4,3.1f},{{10.55f,-12.3f,.22f},2.4f,2.66f},
        {{5.75f,-6.656f,.18f},2.14f,2.52f},{{5.18f,-5.776f,.16f},1.68f,2.5f},
        {{-13.8f,-8.479f,.24f},4.8f,3.4f},{{0,-8.067f,.2f},3.2f,2.6f},
        {{10,-7.8f,.35f},1.5f,2.5f,3},{{22.5f,-15,.45f},1.8f,2.8f,3.2f},
        {{24.3f,-13.5f,.42f},1.8f,2.8f,3},{{18.5f,-19,.28f},2.4f,2.8f,3},
        {{20.5f,-16.5f,.65f},2.2f,2.8f,4},{{28.5f,-17,.24f},2.4f,2.8f,3},
        {{17.8f,-13,.6f},2,2.5f,3},{{30,-22,.45f},2.6f,2.9f,4},
        {{16.6f,-14.75f,.42f},2,2.5f,3},{{20.5f,-19.88f,.5f},2.4f,2.8f,5},
        {{16,-15.8f,.45f},2.4f,2.75f,5},
        {{-8.5f,-12.5f,0.34f},6.4f,3.15f,6},
        {{0,-15.7f,1.14f},4.8f,3.6f,16},
        {{-11.5f,-15,0.3f},4.8f,2.95f,6.5f},
        {{-8.6f,-12,0.24f},4.4f,2.95f,5.5f},
        {{13.5f,-11.1f,0.32f},2.2f,2.65f,4},
        {{16.5f,-15,0.35f},3,2.8f,5},
        {{13,-14,0.42f},2.8f,2.8f,4.8f},
        {{13.2f,-17,0.5f},2.8f,2.85f,5.5f},
        {{14.4f,-15,0.4f},2.45f,2.75f,4.5f},
        {{14.3f,-16,0.45f},2.6f,2.85f,5},
        {{26.3f,-19,0.45f},2.4f,2.8f,4},
        {{20.4f,-19,0.45f},2.5f,2.8f,4},
        {{14,-14,0.36f},2.6f,2.8f,4},
        {{15.5f,-17,0.44f},2.4f,2.8f,4.5f},
        {{13,-14,0.36f},3,2.75f,5.5f}
    };
    if(id<0 || id>=ModelCount)throw std::out_of_range("Modular building entry id");
    auto entry=entries[SourceModel(id)];const auto scale=AssetScale(id);
    entry.position.x*=scale.x;entry.position.y*=scale.y;entry.width*=scale.x;
    return entry;
}
inline Point Rotate(Point p,int facingX,int facingY) {
    return {-facingY*p.x-facingX*p.y,facingX*p.x-facingY*p.y,p.z};
}
inline Point InverseRotate(Point p,int facingX,int facingY) {return Rotate(p,-facingX,facingY);}
inline Bounds RotateBounds(const Bounds& bounds,int facingX,int facingY) {
    Bounds result;
    for(float x:{bounds.minimum.x,bounds.maximum.x}) for(float y:{bounds.minimum.y,bounds.maximum.y})
        for(float z:{bounds.minimum.z,bounds.maximum.z})result.Add(Rotate({x,y,z},facingX,facingY));
    return result;
}
inline bool IsOperableMainDoorPart(int id,const Part& part) {
    if(id<0 || id>=ModelCount || part.visualOnly || part.floor>0 || part.role!=Door || part.roofAttached) return false;
    const auto& entry=MainEntry(id);
    const auto& lo=part.bounds.minimum;
    const auto& hi=part.bounds.maximum;
    constexpr float edgeTolerance=.08f,doorDepthTolerance=1.f;
    return lo.x<=entry.position.x+entry.width*.5f+edgeTolerance &&
        hi.x>=entry.position.x-entry.width*.5f-edgeTolerance &&
        lo.y<=entry.position.y+doorDepthTolerance && hi.y>=entry.position.y-doorDepthTolerance &&
        lo.z<=entry.position.z+entry.height+edgeTolerance && hi.z>=entry.position.z-edgeTolerance;
}
inline bool HasOperableMainDoor(int id) {
    const auto* model=Get(id);
    return model && std::any_of(model->parts.begin(),model->parts.end(),
        [id](const Part& part) {return IsOperableMainDoorPart(id,part);});
}
// Joined wings keep their original facade labels, even along shared seams.
// A row of full-width racks seals the west loading bay, and the generator
// casings enclose entire accessible slabs. Preserve them only in the street view.
inline bool SealedBay(const Part& part) {
    return part.name.find("ph05_storage_side_racking_")==0 ||
        part.name.find("ph36_convert_module_")==0;
}
inline bool ShellPart(const Part& part) {
    return part.role==Wall || part.role==Window || part.role==Door || part.role==Frame ||
        part.role==Canopy || (part.side && part.role==Detail);
}
struct Visibility {
    int activeFloor=-1;
    bool hideRoof=false;
    unsigned hiddenRoles=0;
    float doorProgress=0.f;
    bool cutaway=false;
    int entranceModel=-1;
};
inline bool PartVisible(const Part& part,const Visibility& v) {
    // Keep only the usable exterior entrance in the ground-floor cutaway.
    if(v.cutaway && v.activeFloor==0 && part.role==Door && !part.collisionOnly &&
       !(v.hiddenRoles&(1u<<Door)) && IsOperableMainDoorPart(v.entranceModel,part)) return true;
    // Show the supporting storeys using the same aligned indoor shell as the slab.
    if(v.cutaway && (std::max)(0,part.floor)<v.activeFloor) {
        if(part.collisionOnly || part.exteriorOnly || part.roofAttached || (v.hiddenRoles&(1u<<part.role))) return false;
        return part.role==Floor || part.role==Wall || part.role==Window || part.role==Door ||
            part.role==Frame || (part.role==Structural && part.side) || part.name.find("stair")!=std::string::npos;
    }
    if(v.cutaway && (ShellPart(part) || SealedBay(part) || part.exteriorOnly ||
        (part.side && part.role==Equipment) ||
        (part.role==Structural && part.side && part.name.find("step")==std::string::npos))) return false;
    return !part.collisionOnly && !(part.interiorOnly && v.activeFloor<0) && !(part.exteriorOnly && v.activeFloor>=0) &&
        !(v.hiddenRoles&(1u<<part.role)) && !(v.hideRoof && (part.role==Roof || part.roofAttached)) &&
        (v.activeFloor<0 || part.floor<=v.activeFloor);
}
inline bool Occludes(const Bounds& bounds,Point origin,Point direction) {
    float nearT=.05f,farT=250.f;
    const float lo[]={bounds.minimum.x,bounds.minimum.y,bounds.minimum.z};
    const float hi[]={bounds.maximum.x,bounds.maximum.y,bounds.maximum.z};
    const float o[]={origin.x,origin.y,origin.z},d[]={direction.x,direction.y,direction.z};
    for(int i=0;i<3;i++) {
        if(std::abs(d[i])<1e-6f) {if(o[i]<lo[i] || o[i]>hi[i])return false;continue;}
        float a=(lo[i]-o[i])/d[i],b=(hi[i]-o[i])/d[i];if(a>b)std::swap(a,b);
        nearT=(std::max)(nearT,a);farT=(std::min)(farT,b);if(nearT>farT)return false;
    }return true;
}
inline float PartOpacity(const Part& part,const Visibility& visibility,Point player,Point eye,
    const Bounds* posedBounds=nullptr) {
    if(!PartVisible(part,visibility))return 0;
    // A ground-floor door is the only remaining facade landmark in the cutaway.
    // Keep its silhouette legible even when the player stands directly behind it.
    const bool entrance=visibility.cutaway && visibility.activeFloor==0 && part.role==Door;
    const auto& bounds=posedBounds?*posedBounds:part.bounds;
    if(bounds.maximum.z>.8f &&
        (Occludes(bounds,player,eye) || Occludes(bounds,{player.x,player.y,player.z-.65f},eye)))return entrance?.78f:.28f;
    return 1;
}
}
