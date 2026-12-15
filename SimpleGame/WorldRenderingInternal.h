#pragma once
#include "FrameProfile.h"
#include "PrototypeWorld.h"
#include "FacilityArtRules.h"
#include "BuildingModel.h"
#include "Renderer.h"
#include "ItemArt.h"
#include "ScreenScale.h"
#include "WorldBackground.h"
#include "BridgeRoad.h"
#include "BuildingInterior.h"
#include "GroundMaterials.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace {
	inline void LandscapePatch(Renderer* renderer, float x, float y, float rx, float ry,
		float seed, float r, float g, float b, float alpha = 1.f)
	{
		float points[18];
		for (int i = 0; i < 9; ++i)
		{
			static const float unitX[]={1.f,0.766044f,0.173648f,-0.5f,-0.939693f,-0.939693f,-0.5f,0.173648f,0.766044f};
			static const float unitY[]={0.f,0.642788f,0.984808f,0.866025f,0.342020f,-0.342020f,-0.866025f,-0.984808f,-0.642788f};
			const float radius = 0.90f + 0.025f * ((i * 7 + static_cast<int>(seed * 3)) % 5);
			points[i * 2] = x + unitX[i] * rx * radius;
			points[i * 2 + 1] = y + unitY[i] * ry * radius;
		}
		renderer->DrawPolygon(points, 9, r, g, b, alpha);
	}
}
