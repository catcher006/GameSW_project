#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <vector>

struct RenderStageProfile {
    double setupMs=0,backgroundPreparationMs=0,groundMs=0;
    double backgroundDrawMs=0,actorsMs=0,frameEndMs=0;
};

struct SubmissionProfile
{
	double batchSetupMs = 0;
	double vaoQueryMs = 0;
	double bufferUploadMs = 0;
	double batchDrawMs = 0;
	double postMs = 0;
};

struct WindowMessageSample {
    double handledMs = 0.0;
    double slowestMs = 0.0;
    unsigned messageCount = 0;
    unsigned queuedCount = 0;
    unsigned queuedKeys = 0;
    unsigned queuedCharacters = 0;
    unsigned slowestMessage = 0;
    unsigned slowestWindow = 0;
    unsigned lastQueuedMessage = 0;
};

struct MovementPollSample {
    double queueMs = 0.0;
    double dispatchMs = 0.0;
    double glfwMs = 0.0;
    unsigned movementKeydowns = 0;
};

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
	std::int64_t swapThreadCycles=-1;
	int swapCpuBefore=-1,swapCpuAfter=-1;
};

struct StageSample {
	RenderStageProfile world;
	double gpuBackgroundMs=-1.0;
	std::size_t backgroundTriangles=0;
	unsigned modelDraws=0,modelTriangles=0;
	SubmissionProfile submission;
	WindowMessageSample events,hud;
	MovementPollSample movementPoll;
	double dialogueMs=0,statusMs=0;
	bool dialogueChanged=false;
};

void WriteFrameProfileHeader(std::ostream& frameProfile,bool profilePresent,bool profileStages);
void WriteFrameProfileRows(std::ostream& frameProfile,bool profilePresent,bool profileStages,
    const std::vector<FrameSample>& frames,const std::vector<StageSample>& stages);
