#pragma once
#include "FrameProfile.h"
#include "Renderer.h"
#include "BackgroundRenderMesh.h"
#include "DayLighting.h"
#include "ItemArt.h"
#include "ScreenScale.h"
#include "PlayerAnimation.h"
#include "AssetCache.h"
#include "BackgroundMaterialPack.h"
#include "BuildingDoors.h"
#include "WorldLayout.h"

#include <Windows.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")

#include <cmath>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    constexpr int kCoastalGroundLayer=2052;
    constexpr int kLandCoverLayer=2053;
    constexpr GLuint kLivingPartTextureUnit=9;
    constexpr GLuint kBuildingMaterialBlockBinding=1; // The player bone palette uses binding 0.
    constexpr GLuint kBuildingAlbedoTextureUnit=10,kBuildingSurfaceTextureUnit=11,kBuildingGroundTextureUnit=12;
    constexpr GLuint kBuildingSunTextureUnit=13;
    constexpr GLuint kDoorMotionTextureUnit=14;
    constexpr GLuint kModelBaseColorTextureUnit=15;
    constexpr int kBuildingSunSize=2048;

    inline ModularBuildings::Bounds DoorPosedBounds(const ModularBuildings::Bounds& bounds,
        const BuildingDoors::Transform& motion) {
        ModularBuildings::Bounds posed;
        for(float x:{bounds.minimum.x,bounds.maximum.x})
            for(float y:{bounds.minimum.y,bounds.maximum.y})
                for(float z:{bounds.minimum.z,bounds.maximum.z})
                    posed.Add(BuildingDoors::Apply(motion,{x,y,z}));
        return posed;
    }

	using SubmissionClock = std::chrono::steady_clock;

	inline SubmissionClock::time_point SubmissionStamp(bool profiling)
	{
		return profiling ? SubmissionClock::now() : SubmissionClock::time_point{};
	}

	inline double SubmissionMilliseconds(SubmissionClock::time_point start, SubmissionClock::time_point end)
	{
		return std::chrono::duration<double, std::milli>(end - start).count();
	}


}
