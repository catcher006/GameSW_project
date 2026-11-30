#pragma once
#include "BackgroundSpace.h"
#include <array>

// Appearance owns atlas selection, tint and repetition in metres.
namespace Background {
// One full image per map and per material; IDs 0..15 are legacy cell compatibility.
inline std::array<const wchar_t*,4> PilotMaterialFolders() {
    return {{L"Assets/Background/Materials/smart_asphalt/ruined/v01",
        L"Assets/Background/Materials/smart_asphalt/restored/v01",
        L"Assets/Background/Materials/composite_paving/ruined/v01",
        L"Assets/Background/Materials/composite_paving/restored/v01"}};
}
inline std::array<const wchar_t*,2> ReferenceMaterialPaths() {
    return {{L"Assets/Background/ReferenceStreet/reference_road/basecolor.png",
        L"Assets/Background/ReferenceStreet/reference_paving/basecolor.png"}};
}
// Junction pilot layers append to the existing 0..25 color array. Their normal and
// roughness maps occupy slots 4..7 after the four legacy pilot map sets.
inline std::array<const wchar_t*,4> JunctionPilotMaterialFolders() {
    return {{L"Assets/Background/JunctionPilot/road",L"Assets/Background/JunctionPilot/paving",
        L"Assets/Background/JunctionPilot/curb",L"Assets/Background/JunctionPilot/metal"}};
}
inline std::array<const wchar_t*,4> PreviewAtlasPaths() {
    return {{L"Assets/terrain-city-photoreal-v3.png",L"Assets/terrain-built-photoreal-v4.png",L"Assets/terrain-wilderness-photoreal-v3.png",L"Assets/terrain-natural-photoreal-v4.png"}};
}
enum class PavingFinish { Plain, FlamedStone, Basalt, Graphite, Granite };
struct Look {int cell;Point color;float repeatMeters;
    float roughness=.85f,normalStrength=0.f,detailMeters=.25f,metallic=0;
    PavingFinish pavingFinish=PavingFinish::Plain;};
struct LookOverride {unsigned id;Look look;};
struct Appearance {
    std::array<Look,size_t(Role::Count)> looks;
    std::vector<LookOverride> overrides;
    const Look& For(Role role,unsigned id=0) const {
        for(const auto& entry:overrides) if(entry.id==id) return entry.look;
        return looks.at(size_t(role));
    }
};
inline Appearance DefaultAppearance() {
    Appearance a;
    for(auto& look:a.looks) look={-1,{.7f,.7f,.7f},4};
    a.looks[size_t(Role::Ground)]={10,{.85f,.85f,.85f},6};
    a.looks[size_t(Role::Paving)]={5,{.9f,.9f,.9f},2};
    a.looks[size_t(Role::Road)]={0,{.85f,.85f,.85f},8};
    a.looks[size_t(Role::WhitePaint)]={-1,{.94f,.94f,.9f},4};
    a.looks[size_t(Role::YellowPaint)]={-1,{.95f,.67f,.04f},4};
    a.looks[size_t(Role::Curb)]={-1,{.54f,.54f,.5f},4};
    a.looks[size_t(Role::Water)]={1,{.4f,.65f,.7f},8};
    a.looks[size_t(Role::Shore)]={3,{.85f,.85f,.85f},4};
    a.looks[size_t(Role::Boundary)]={10,{.75f,.85f,.75f},6};
    a.looks[size_t(Role::Trunk)]={-1,{.24f,.14f,.07f},4};
    a.looks[size_t(Role::Canopy)]={-1,{.12f,.32f,.11f},4};
    a.looks[size_t(Role::LampPole)]={-1,{.12f,.14f,.15f},4};
    a.looks[size_t(Role::LampHead)]={-3,{.28f,.30f,.31f},4};
    a.looks[size_t(Role::Dirt)]={12,{.85f,.8f,.7f},3};
    a.looks[size_t(Role::Gravel)]={14,{.8f,.8f,.78f},2};
    a.looks[size_t(Role::Guardrail)]={-1,{.47f,.51f,.53f},4};
    a.looks[size_t(Role::Rock)]={11,{.5f,.53f,.5f},4};
    a.looks[size_t(Role::Metal)]={-1,{.52f,.57f,.6f},4,.3f,0,.25f,.85f};
    a.looks[size_t(Role::Joint)]={-1,{.065f,.075f,.08f},4};
    a.looks[size_t(Role::Guidance)]={-3,{.27f,.4f,.43f},4,.4f};
    a.looks[size_t(Role::Road)].roughness=.72f;
    a.looks[size_t(Role::Road)].normalStrength=.12f;
    a.looks[size_t(Role::Paving)].roughness=.65f;
    a.looks[size_t(Role::Paving)].normalStrength=.08f;
    for(auto role:{Role::Ground,Role::Dirt,Role::Gravel,Role::Shore,Role::Boundary}) {
        a.looks[size_t(role)].roughness=.94f;
        a.looks[size_t(role)].normalStrength=role==Role::Gravel?.22f:.12f;
    }
    return a;
}
inline Appearance FutureStreetAppearance() {
    auto a=DefaultAppearance();
    a.looks[size_t(Role::Road)]={20,{.78f,.8f,.82f},4,.48f,0,.25f};
    a.looks[size_t(Role::Paving)]={21,{.92f,.93f,.94f},2,.52f,0,.25f};
    a.looks[size_t(Role::Curb)]={-1,{.72f,.74f,.72f},4,.55f};
    a.looks[size_t(Role::Canopy)]={-1,{.11f,.27f,.065f},4,.95f};
    a.looks[size_t(Role::LampPole)]={-1,{.25f,.3f,.32f},4,.32f,0,.25f,.7f};
    return a;
}
inline Look CourtyardBasaltLook() {
    return {27,{.35f,.38f,.39f},2.f,.78f,.46f,.21f,0.f,PavingFinish::Basalt};
}
inline Look CourtyardGraphiteLook() {
    return {27,{.26f,.28f,.28f},2.f,.75f,.53f,.17f,0.f,PavingFinish::Graphite};
}
inline Look CourtyardGraniteLook() {
    return {27,{.58f,.55f,.50f},2.f,.83f,.53f,.23f,0.f,PavingFinish::Granite};
}
inline Appearance JunctionPilotAppearance() {
    auto a=FutureStreetAppearance();
    a.looks[size_t(Role::Road)]={26,{.64f,.67f,.72f},4,.43f,.64f,.25f,0};
    a.looks[size_t(Role::Paving)]={27,{.90f,.82f,.74f},2,.59f,.51f,.25f,0};
    a.looks[size_t(Role::AlleyStone)]={27,{.77f,.70f,.59f},2.f,.79f,.69f,.19f,0.f,PavingFinish::FlamedStone};
    a.looks[size_t(Role::Curb)]={28,{.99f,.95f,.90f},1,.46f,.43f,.25f,0};
    a.looks[size_t(Role::Metal)]={29,{.77f,.80f,.84f},1,.31f,.38f,.25f,.86f};
    a.looks[size_t(Role::Joint)]={-1,{.012f,.013f,.014f},4,.90f};
    // Ice-blue lens reflectance remains legible in daylight with the emitters off.
    a.looks[size_t(Role::Guidance)]={-1,{.30f,.73f,.90f},1,.36f,0,.25f,.10f};
    return a;
}
inline Appearance AlternateAppearance() {
    auto a=DefaultAppearance();
    a.looks[size_t(Role::Road)]={2,{.72f,.75f,.77f},5};
    a.looks[size_t(Role::Paving)]={4,{.9f,.85f,.8f},1.5f};
    a.looks[size_t(Role::Ground)]={9,{.8f,.85f,.8f},5};
    a.looks[size_t(Role::Road)].normalStrength=.08f;
    a.looks[size_t(Role::Paving)].normalStrength=.1f;return a;
}
inline Appearance ValidationAppearance(bool alternate=false) {
    auto a=DefaultAppearance();
    a.looks[size_t(Role::Road)]={alternate?17:16,{1,1,1},4,.72f,.35f,.25f};
    a.looks[size_t(Role::Paving)]={alternate?19:18,{1,1,1},2,.65f,.35f,.25f};
    a.overrides={{102,{4,{.88f,.86f,.83f},2}},
        {103,{5,{.9f,.9f,.88f},2}}};return a;
}
// Compatibility mapping for the existing world's texture array.
struct LegacyGroundMaterial {int layer,quadrant;};
inline LegacyGroundMaterial LegacyUrbanGround(unsigned block,int zone) {
    const LegacyGroundMaterial residential[]={{50,0},{50,0},{50,1},{0,2},{51,0}};
    const LegacyGroundMaterial commercial[]={{50,1},{50,0},{50,2},{0,2}};
    const LegacyGroundMaterial industrial[]={{50,2},{0,2},{51,0},{51,1}};
    const LegacyGroundMaterial waterfront[]={{50,3},{50,1},{51,2},{0,3}};
    if(zone==1) return commercial[block%4];if(zone==2) return industrial[block%4];
    if(zone==3) return waterfront[block%4];return residential[block%5];
}
inline LegacyGroundMaterial LegacySidewalkGround(unsigned block) {return {50,int(block%2)};}
}
