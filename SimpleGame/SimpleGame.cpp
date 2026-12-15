#include "stdafx.h"

#include <Windows.h>
#include <iostream>
#include <fstream>
#include <future>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "Dependencies\glew.h"
#include "GlfwWindow.h"
#define GLFW_EXPOSE_NATIVE_WIN32
#include "Dependencies/GLFW/include/GLFW/glfw3native.h"
#include "PrototypeWorld.h"
#include "MonitoringLaunch.h"
#include "Renderer.h"
#include "FrameProfile.h"
#include "GameInput.h"
#include "Win32EventProfile.h"
#include "GameUi.h"

int main(int argc, char** argv)
{
	using StartupClock=std::chrono::steady_clock;
	const auto startupBegin=StartupClock::now();
	SetConsoleOutputCP(CP_UTF8);
	SetConsoleCP(CP_UTF8);
    uint32_t requestedSeed=0;
    bool useSeed=false;
    bool monitoring=true;
    bool launchMonitoring=true, audioEnabled=true;
    int fpsLimit=60;
    bool vsync=false;
    bool profileGpu=false;
    bool profilePresent=false;
    bool profileStages=false;
    std::string frameProfilePath;
    for(int argument=1;argument<argc;++argument)
    {
        const std::string option(argv[argument]);
        if(option.compare(0,6,"--fps=")==0) {
            const auto value=option.substr(6);
            fpsLimit=-1;
            if(value=="unlimited" || value=="0") fpsLimit=0;
            for(int rate : {30,60,90,120,144,165,240})
                if(value==std::to_string(rate)) fpsLimit=rate;
            if(fpsLimit<0) { std::cerr<<"Unsupported --fps value\n"; return 2; }
        }
        if(option.compare(0,8,"--vsync=")==0) {
            if(option=="--vsync=on") vsync=true;
            else if(option=="--vsync=off") vsync=false;
            else { std::cerr<<"Expected --vsync=on or --vsync=off\n"; return 2; }
        }
        if(option=="--no-audio") audioEnabled=false;
        if(option=="--no-monitoring") monitoring=false;
        if(option=="--no-monitoring-launch") launchMonitoring=false;
        if(option=="--profile-gpu") profileGpu=true;
        if(option=="--profile-present") profilePresent=true;
        if(option=="--profile-stages") profileStages=true;
        if(option.find("--frame-profile=")==0) frameProfilePath=option.substr(16);
        if(option.find("--seed=")!=0) continue;
        char* end=nullptr;
        errno=0;
        const unsigned long parsed=strtoul(argv[argument]+7,&end,10);
        if(errno || end==argv[argument]+7 || *end!='\0' ||
           parsed>(std::numeric_limits<uint32_t>::max)())
        {
            std::cerr<<"--seed에는 0부터 4294967295까지의 정수를 입력하세요.\n";
            return 2;
        }
        requestedSeed=static_cast<uint32_t>(parsed);
        useSeed=true;
    }
	std::ofstream frameProfile;
	if(!frameProfilePath.empty()) {
		frameProfile.open(frameProfilePath);
		if(!frameProfile) {
			std::cerr << "Could not open frame profile: " << frameProfilePath << '\n';
			return 2;
		}
	}
	GlfwWindow context(1280, 720, "RE:ASCEND", false, 80, 80, true);
	GLFWwindow* window = context.Get();
	if (!window) return 1;
	glfwSwapInterval(vsync ? 1 : 0);
	const auto windowCreated=StartupClock::now();
	glewExperimental = GL_TRUE;

	if (glewInit() != GLEW_OK || !glewIsSupported("GL_VERSION_3_3"))
	{
		std::cout << "OpenGL 3.3 환경을 초기화하지 못했습니다.\n";
		return 1;
	}

    auto renderer=std::make_unique<Renderer>(1280,720,Renderer::VertexArrayState::Owned);

	if (!renderer->IsInitialized())
	{
		std::cout << "렌더러를 초기화하지 못했습니다. 셰이더와 그래픽 드라이버를 확인하세요.\n";
		return 1;
	}
	HWND gameWindow = glfwGetWin32Window(window);
    bool showTitle=frameProfilePath.empty();
    for(int i=1;i<argc;++i) {
        const std::string option(argv[i]);
        if(option=="--background-pilot" || option=="--background-reference-look" || option=="--skip-title")
            showTitle=false;
    }
    const auto startup=GameUi::Initialize(window,*renderer,showTitle,audioEnabled && frameProfilePath.empty(),
                                          useSeed,requestedSeed);
    if(startup!=GameUi::Startup::Ready)
        return startup==GameUi::Startup::Cancelled?0:1;
    GameUi::World().EnableBackgroundPrefetch();
    for(int argument=1;argument<argc;++argument) {
        const std::string option(argv[argument]);
        if(option=="--background-pilot") GameUi::World().FocusBackgroundPilot();
        if(option=="--background-reference-look") GameUi::World().SetBackgroundReferenceLook(true);
    }
    std::cout << "[월드 생성] 시드 " << GameUi::World().GetWorldSeed()
              << " | N: 새 월드 | --seed=숫자: 월드 재현\n";
    GameUi::BindInput(window);
	GameUi::UpdateDialogueWindow();
	// Prepare the first playable scene while the window is still hidden.
	const auto firstFrameStart=StartupClock::now();
	renderer->SetWarmNearbyModels(true);
	GameUi::World().Render(static_cast<float>(glfwGetTime()));
	renderer->SetWarmNearbyModels(false);
    GameUi::UpdateHudWindows();
	glFinish();
	glfwSwapBuffers(window);
	const auto firstFrameReady=StartupClock::now();
    GameUi::ShowGame(window);
    GameUi::UpdateSound();
	const auto windowShown=StartupClock::now();
	if(frameProfile.is_open()) {
		auto startupMs=[startupBegin](StartupClock::time_point t) {
			return std::chrono::duration<double,std::milli>(t-startupBegin).count();
		};
		std::cout << "[StartupProfile] window_created_ms=" << startupMs(windowCreated)
			<< " first_render_started_ms=" << startupMs(firstFrameStart)
			<< " first_frame_ready_ms=" << startupMs(firstFrameReady)
			<< " window_shown_ms=" << startupMs(windowShown) << std::endl;
	}
    if(monitoring && launchMonitoring && !LaunchGameMonitoring())
        std::cerr << "[모니터링] 자동 실행 실패. Python 3 설치와 tools/monitoring 폴더를 확인하세요.\n";
	double lastFrame = glfwGetTime();
	double nextSnapshot = lastFrame;
	std::vector<FrameSample> frameSamples;
	std::vector<StageSample> stageSamples;
	const double loopStart=lastFrame;
	const bool profiling=frameProfile.is_open();
	profilePresent=profiling && profilePresent;
	profileStages=profiling && profileStages;
	profileGpu=profiling && (profileGpu || profilePresent);
	constexpr size_t gpuQueryCount=16;
	std::array<GLuint,gpuQueryCount> gpuQueries{};
	std::array<size_t,gpuQueryCount> gpuSampleIndices{};
	std::array<GLuint,gpuQueryCount*2> backgroundGpuQueries{};
	std::array<bool,gpuQueryCount> hasBackgroundGpuQueries{};
	size_t gpuRead=0,gpuWrite=0,gpuPending=0;
	auto collectGpuTimes=[&] {
		while(gpuPending) {
			GLint available=0;
			glGetQueryObjectiv(gpuQueries[gpuRead],GL_QUERY_RESULT_AVAILABLE,&available);
			if(!available) break;
			GLuint64 elapsed=0;
			glGetQueryObjectui64v(gpuQueries[gpuRead],GL_QUERY_RESULT,&elapsed);
			const auto index=gpuSampleIndices[gpuRead];
			frameSamples[index].gpuRenderMs=elapsed/1000000.0;
			if(hasBackgroundGpuQueries[gpuRead]) {
				GLuint64 begin=0,end=0;
				glGetQueryObjectui64v(backgroundGpuQueries[gpuRead*2],GL_QUERY_RESULT,&begin);
				glGetQueryObjectui64v(backgroundGpuQueries[gpuRead*2+1],GL_QUERY_RESULT,&end);
				if(end>=begin) stageSamples[index].gpuBackgroundMs=(end-begin)/1000000.0;
			}
			gpuRead=(gpuRead+1)%gpuQueryCount;
			--gpuPending;
		}
	};
    std::future<void> profileWriter;
    auto queueRows=[&](size_t count) {
        if(profileWriter.valid()) profileWriter.get();
        std::vector<FrameSample> frames(frameSamples.begin(),frameSamples.begin()+count);
        std::vector<StageSample> stages;
        if(profileStages) {
            stages.assign(stageSamples.begin(),stageSamples.begin()+count);
            stageSamples.erase(stageSamples.begin(),stageSamples.begin()+count);
        }
        frameSamples.erase(frameSamples.begin(),frameSamples.begin()+count);
        for(size_t i=0;i<gpuPending;++i) gpuSampleIndices[(gpuRead+i)%gpuQueryCount]-=count;
        profileWriter=std::async(std::launch::async,WriteFrameProfileRows,std::ref(frameProfile),profilePresent,profileStages,std::move(frames),std::move(stages));
    };
	if(profiling) {
		frameSamples.reserve(512);
		WriteFrameProfileHeader(frameProfile,profilePresent,profileStages);
		const auto ticks=glfwGetTimerValue();
		const auto elapsedNs=std::llround((glfwGetTime()-loopStart)*1000000000.0);
		std::cout << "[OpenGL] " << glGetString(GL_RENDERER) << '\n';
		std::cout << "[FrameClock] ticks=" << ticks << " frequency=" << glfwGetTimerFrequency()
			<< " elapsed_ns=" << elapsedNs << std::endl;
	}
	if(profileGpu) {
		glGenQueries(static_cast<GLsizei>(gpuQueries.size()),gpuQueries.data());
		if(profileStages) glGenQueries(static_cast<GLsizei>(backgroundGpuQueries.size()),backgroundGpuQueries.data());
	}
	Win32EventProfile windowsProfile;
	StageSample stages;
	if(profileStages) {
		stageSamples.reserve(frameSamples.capacity());
		GameUi::AttachProfiler(window,windowsProfile);
		std::cout << "[StageProfile] windows=" << windowsProfile.AttachedWindows()
			<< " queue_hook=" << windowsProfile.HasQueueHook() << '\n';
	}
	GLsync previousDraw=nullptr;
	double nextIdlePoll=0.0;
	double previousSwapStart=-1;
	const auto processorId=[]() {
		PROCESSOR_NUMBER cpu{};
		GetCurrentProcessorNumberEx(&cpu);
		return (static_cast<int>(cpu.Group)<<8) | cpu.Number;
	};
	const auto fenceStatus=[](GLsync fence) {
		if(!fence) return -1;
		const GLenum status=glClientWaitSync(fence,0,0);
		if(status==GL_TIMEOUT_EXPIRED) return 0;
		return status==GL_ALREADY_SIGNALED || status==GL_CONDITION_SATISFIED ? 1 : -1;
	};
	// An absolute render deadline avoids accumulating the work time on top of each period.
    // At low presentation rates the simulation and input still wake at least every 1/60 s.
    HANDLE pacingTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
        TIMER_MODIFY_STATE | SYNCHRONIZE);
    if(!pacingTimer) pacingTimer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    double nextRender=lastFrame;
    int previousLimit=-1;
    const auto publishSnapshotIfDue=[&](double now) {
		if(monitoring && now>=nextSnapshot) {
			GameUi::World().PublishMonitoringSnapshot();
			nextSnapshot=now+1.0;
		}
    };
    while (!glfwWindowShouldClose(window))
	{
        if(previousLimit>0) {
            const double wake=(std::min)(nextRender,lastFrame+1.0/60.0);
            const double remaining=wake-glfwGetTime();
            if(remaining>0) {
                LARGE_INTEGER due;
                due.QuadPart=-(std::max)(1LL,static_cast<long long>(std::ceil(remaining*10000000.0)));
                if(pacingTimer && SetWaitableTimer(pacingTimer,&due,0,nullptr,nullptr,FALSE))
                    WaitForSingleObject(pacingTimer,INFINITE);
                else Sleep(static_cast<DWORD>(std::ceil(remaining*1000.0)));
            }
        }
		const double start=profiling?glfwGetTime():0.0;
		const bool captureSample=profiling;
		const bool captureStages=captureSample && profileStages;
		if(captureStages) {
			stages.movementPoll = {};
			windowsProfile.Begin();
		}
		PollGameEvents(gameWindow,nextIdlePoll,captureStages ? &stages.movementPoll : nullptr);
		GameUi::FlushMapDrag();
        if(captureStages) stages.events=windowsProfile.End();
        if(GameUi::ExitRequested() || glfwWindowShouldClose(window)) break;
        if(GameUi::Paused()) {
            glfwWaitEventsTimeout(.05);
            lastFrame=glfwGetTime();previousLimit=-1;
            continue;
        }
		int width=0,height=0;
		glfwGetFramebufferSize(window,&width,&height);
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED))
		{
			glfwWaitEvents();
			lastFrame = glfwGetTime();
            previousLimit=-1;
			continue;
		}
		const double now = glfwGetTime();
		const bool foreground=GetForegroundWindow()==gameWindow;
        const bool drawable=width>0 && height>0 && glfwGetWindowAttrib(window, GLFW_VISIBLE);
        const int limit=drawable && foreground ? fpsLimit : 15;
        if(limit!=previousLimit) {
            previousLimit=limit;
            nextRender=now;
        }
        const float delta = static_cast<float>((std::min)(now - lastFrame, 0.1));
		lastFrame = now;
		UpdateMovement(window,GameUi::World(),GameUi::MovementEnabled());
        const bool wake=GameUi::World().AdvanceFrame(delta);
        if(!profiling) GameUi::AutoSave(wake);
        GameUi::UpdateSound();
        if(!drawable) {
            // Only iconification pauses game time. A hidden or empty surface still runs the world.
            publishSnapshotIfDue(now);
            nextRender=now+1.0/60.0;
            continue;
        }
        if(limit && now<nextRender) continue;
        if(limit) {
            const double period=1.0/limit;
            nextRender+=period;
            if(nextRender<=now) nextRender=now+period;
        }
        const double updated=profiling?glfwGetTime():0.0;
		const bool capturePresent=captureSample && profilePresent;
		if(captureSample && profileGpu) collectGpuTimes();
		const double queriesRead=capturePresent?glfwGetTime():updated;
		const int readyAtRender=capturePresent?fenceStatus(previousDraw):-1;
		const double renderStarted=capturePresent?glfwGetTime():updated;
		const bool measureGpu=captureSample && profileGpu && gpuPending<gpuQueryCount;
		const unsigned outstanding=static_cast<unsigned>(gpuPending);
		if(measureGpu) glBeginQuery(GL_TIME_ELAPSED,gpuQueries[gpuWrite]);
		const bool measureBackground=measureGpu && captureStages && renderer->HasPhotoAssets();
		if(measureBackground) renderer->SetBackgroundGpuQueries(&backgroundGpuQueries[gpuWrite*2]);
		if(captureStages) renderer->SetSubmissionProfile(&stages.submission);
		double u=-1,v=-1;
        const bool overWorld=GameUi::WorldPointer(window,u,v);
        auto& playerWorld=GameUi::World();
        if(playerWorld.InCombat()) {
            if(!glfwGetWindowAttrib(window,GLFW_FOCUSED) || playerWorld.Riding() ||
               playerWorld.MapOpen() || playerWorld.BagOpen()) playerWorld.EndCombat();
            else if(!overWorld) playerWorld.CancelAim();
            else playerWorld.PointCombat(float((u-.5)*renderer->ViewWidth()),float((.5-v)*renderer->ViewHeight()),false);
        }
        renderer->SetPointer(u,v);
        GameUi::World().Render(static_cast<float>(now),captureStages?&stages.world:nullptr);
		if(measureBackground) renderer->SetBackgroundGpuQueries(nullptr);
		if(captureStages) {
			renderer->SetSubmissionProfile(nullptr);
			stages.gpuBackgroundMs=-1.0;
			stages.backgroundTriangles=renderer->WorldBackgroundStats().triangles;
			const auto models=renderer->ModelStats();
			stages.modelDraws=models.models;
			stages.modelTriangles=models.triangles;
		}
		if(measureGpu) {
			glEndQuery(GL_TIME_ELAPSED);
			gpuSampleIndices[gpuWrite]=frameSamples.size();
			hasBackgroundGpuQueries[gpuWrite]=measureBackground && stages.backgroundTriangles!=0;
			gpuWrite=(gpuWrite+1)%gpuQueryCount;
			++gpuPending;
		}
		// Submit the completed frame before WGL hands the back buffer to the compositor.
		const double flushStarted=capturePresent?glfwGetTime():0.0;
		glFlush();
		const double rendered=profiling?glfwGetTime():0.0;
		int readyAtSwap=-1,previousReadyAfterSwap=-1,currentReadyAfterSwap=-1,currentReadyAtSwap=-1;
		GLsync currentDraw=nullptr;
		ULONG64 cyclesBefore=0,cyclesAfter=0;
		LONGLONG swapThreadCycles=-1;
		int cpuBefore=-1,cpuAfter=-1;
		bool cyclesAvailable=false;
		if(capturePresent) {
			// Insert the fence after this frame's draw commands. Zero-timeout
			// probes observe completion without flushing or waiting for the GPU.
			currentDraw=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
			readyAtSwap=readyAtRender==1?1:fenceStatus(previousDraw);
			currentReadyAtSwap=fenceStatus(currentDraw);
			cpuBefore=processorId();
			cyclesAvailable=QueryThreadCycleTime(GetCurrentThread(),&cyclesBefore)!=FALSE;
		}
		const double swapStarted=capturePresent?glfwGetTime():rendered;
		glfwSwapBuffers(window);
		const double swapped=profiling?glfwGetTime():0.0;
		if(capturePresent) {
			if(cyclesAvailable && QueryThreadCycleTime(GetCurrentThread(),&cyclesAfter) && cyclesAfter>=cyclesBefore)
				swapThreadCycles=static_cast<LONGLONG>(cyclesAfter-cyclesBefore);
			cpuAfter=processorId();
			previousReadyAfterSwap=readyAtSwap==1?1:fenceStatus(previousDraw);
			currentReadyAfterSwap=currentReadyAtSwap==1?1:fenceStatus(currentDraw);
			if(previousDraw) glDeleteSync(previousDraw);
			previousDraw=currentDraw;
		}
		const double probed=capturePresent?glfwGetTime():swapped;
		publishSnapshotIfDue(now);
		const double published=profiling?glfwGetTime():0.0;
		const bool dialogueWasVisible=captureStages && GameUi::DialogueVisible();
		if(captureStages) windowsProfile.Begin();
		GameUi::UpdateDialogueWindow();
		const double dialogueDone=captureStages?glfwGetTime():published;
		GameUi::UpdateHudWindows();
		if(captureStages) {
			stages.hud=windowsProfile.End();
			stages.dialogueMs=(dialogueDone-published)*1000;
			stages.statusMs=(glfwGetTime()-dialogueDone)*1000;
			const bool dialogueVisible=GameUi::DialogueVisible();
			stages.dialogueChanged=dialogueWasVisible!=dialogueVisible;
			stageSamples.push_back(stages);
		}
		if(captureSample) {
			const double end=glfwGetTime();
			frameSamples.push_back({start-loopStart,end-start,now-start,updated-now,rendered-renderStarted,
				swapped-swapStarted,published-probed,end-published,GameUi::World().GetFrameProfilePositions(),
				renderer->WorldBackgroundStats().sceneRevision,-1.0,outstanding,
				((renderStarted-updated)+(swapStarted-rendered)+(probed-swapped))*1000,
				readyAtRender,readyAtSwap,previousReadyAfterSwap,currentReadyAfterSwap,currentReadyAtSwap});
			if(capturePresent) {
				auto& sample=frameSamples.back();
				sample.queryReadbackMs=(queriesRead-updated)*1000;
				sample.preSwapProbeMs=(swapStarted-rendered)*1000;
				sample.flushMs=(rendered-flushStarted)*1000;
				sample.postSwapProbeMs=(probed-swapped)*1000;
				if(previousSwapStart>=0) sample.swapStartIntervalMs=(swapStarted-previousSwapStart)*1000;
				previousSwapStart=swapStarted;
				sample.swapThreadCycles=swapThreadCycles;
				sample.swapCpuBefore=cpuBefore;
				sample.swapCpuAfter=cpuAfter;
			}
		}
        if(profiling && frameSamples.size()>=512) {
            const size_t complete=gpuPending?gpuSampleIndices[gpuRead]:frameSamples.size();
            if(complete) queueRows(complete);
        }
	}
	if(pacingTimer) CloseHandle(pacingTimer);
	if(profiling) {
		if(previousDraw) glDeleteSync(previousDraw);
		if(profileGpu) {
			collectGpuTimes();
			glDeleteQueries(static_cast<GLsizei>(gpuQueries.size()),gpuQueries.data());
			if(profileStages) glDeleteQueries(static_cast<GLsizei>(backgroundGpuQueries.size()),backgroundGpuQueries.data());
		}
		gpuPending=0;
        if(profileWriter.valid()) profileWriter.get();
        WriteFrameProfileRows(frameProfile,profilePresent,profileStages,frameSamples,stageSamples);
	}

    GameUi::Shutdown();
    return 0;
}
