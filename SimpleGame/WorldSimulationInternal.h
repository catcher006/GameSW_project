#pragma once
#include <numeric>
#include "PrototypeWorld.h"
#include "Backpack.h"
#include "FacilityArtRules.h"
#include "WorldBackground.h"
#include "ScreenScale.h"
#include "BuildingDoors.h"
#include "BuildingInterior.h"
#include "BuildingMapMetadata.h"
#include "BuildingModel.h"
#include "Renderer.h"
#include "ItemArt.h"

#include <Windows.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <random>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <future>
#include <limits>
#include <mutex>
#include <sstream>
#include <iomanip>
#include <system_error>
#include <thread>
#include <tuple>
#include "FacilityCatalog.h"
#include "FacilityBalance.h"
#include "UrbanPlanning.h"
#include "GroundMaterials.h"
#include "BlockAlleys.h"
#include "BridgeRoad.h"

namespace {
	const int kChunkTileSize = 16;
using WorldContent::FacilityType;
using WorldContent::TypeId;
constexpr float kCoastalYardMargin=9.f;
constexpr float kRiverYardMargin=8.5f;
constexpr float kBackgroundBoundaryMargin=.125f;
constexpr float kDoorReach=2.f;
constexpr float kDoorApproachDepth=6.f;
constexpr float kDoorMotionSeconds=.55f;

constexpr int exchangeGoods[]={ItemArt::Water,ItemArt::Crop,ItemArt::Ration,ItemArt::MedicalSupplies,
    ItemArt::Wood,ItemArt::Scrap,ItemArt::MachinePart,ItemArt::Fiber};
constexpr int kBarterItems[]={ItemArt::Crop,ItemArt::Wood,ItemArt::MachinePart,ItemArt::Scrap,ItemArt::Water};

inline float UpdateHumanFatigue(float fatigue,float dt,bool moving,bool sleeping) {
    return sleeping?fmaxf(0.f,fatigue-dt*2.f):fminf(100.f,fatigue+dt*(moving?.1f:.04f));
}

inline unsigned DoorKey(bool facility,int index) {
    return unsigned(index)*2u+unsigned(facility);
}

}
