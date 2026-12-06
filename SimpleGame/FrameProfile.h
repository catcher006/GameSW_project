#pragma once
#include "Renderer.h"
#include "PrototypeWorld.h"
#include "Win32EventProfile.h"
#include "GameInput.h"
#include <iosfwd>

struct FrameSample {
	double time, frame, events, update, render, swap, monitoring, hud;
	std::array<float,4> positions;
	unsigned backgroundRevision;
	double gpuRenderMs=-1.0;
	unsigned outstandingGpuQueries=0;
	double presentProbeMs=0.0;
	int previousGpuReadyAtRender=-1,previousGpuReadyAtSwap=-1;
	int previousGpuReadyAfterSwap=-1,currentGpuReadyAfterSwap=-1;
	int currentGpuReadyAtSwap=-1;
	double queryReadbackMs=0,preSwapProbeMs=0,postSwapProbeMs=0;
	double flushMs=0;
	double swapStartIntervalMs=-1;
	LONGLONG swapThreadCycles=-1;
	int swapCpuBefore=-1,swapCpuAfter=-1;
};

struct StageSample {
	PrototypeWorld::RenderStageProfile world;
	double gpuBackgroundMs=-1.0;
	std::size_t backgroundTriangles=0;
	unsigned modelDraws=0,modelTriangles=0;
	Renderer::SubmissionProfile submission;
	Win32EventProfile::Sample events,hud;
	MovementPollSample movementPoll;
	double dialogueMs=0,statusMs=0;
	bool dialogueChanged=false;
};

void WriteFrameProfileHeader(std::ostream& frameProfile,bool profilePresent,bool profileStages);
void WriteFrameProfileRows(std::ostream& frameProfile,bool profilePresent,bool profileStages,
    const std::vector<FrameSample>& frames,const std::vector<StageSample>& stages);
