#pragma once
namespace WorldContent {
// Physical restoration is independent of recognition, knowledge and sign readability.
enum class DevelopmentStage { Ruined, Stabilized, Restored, Advanced };
struct StageAssetOverride { DevelopmentStage stage; int ruinedLayer, replacementLayer; };
// Register a complete, cell-compatible atlas here when a restoration art pack exists.
// A missing stage deliberately keeps the authentic ruined image; tint is not restoration.
inline int AssetLayerForStage(int ruinedLayer, DevelopmentStage stage) {
    static const StageAssetOverride overrides[] = {
        {DevelopmentStage::Ruined, -1, -1}
    };
    for (const auto& entry : overrides)
        if (entry.stage == stage && entry.ruinedLayer == ruinedLayer && entry.replacementLayer >= 0)
            return entry.replacementLayer;
    return ruinedLayer;
}
}
