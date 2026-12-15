#include "stdafx.h"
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

    ModularBuildings::Bounds DoorPosedBounds(const ModularBuildings::Bounds& bounds,
        const BuildingDoors::Transform& motion) {
        ModularBuildings::Bounds posed;
        for(float x:{bounds.minimum.x,bounds.maximum.x})
            for(float y:{bounds.minimum.y,bounds.maximum.y})
                for(float z:{bounds.minimum.z,bounds.maximum.z})
                    posed.Add(BuildingDoors::Apply(motion,{x,y,z}));
        return posed;
    }

	using SubmissionClock = std::chrono::steady_clock;

	SubmissionClock::time_point SubmissionStamp(bool profiling)
	{
		return profiling ? SubmissionClock::now() : SubmissionClock::time_point{};
	}

	double SubmissionMilliseconds(SubmissionClock::time_point start, SubmissionClock::time_point end)
	{
		return std::chrono::duration<double, std::milli>(end - start).count();
	}


}

struct Renderer::ProfileOutput
{
	struct Sample
	{
		float elapsedSeconds, fps, averageFrameMs, minimumFrameMs, maximumFrameMs;
		float averageDrawCalls, averageSceneBatches, averageInstances, averageInstanceUploadKib;
		std::uint32_t lastDrawCalls, lastSceneBatches, lastInstances;
		std::uint64_t memoryHits, diskHits, cacheWrites;
	};

	std::string sessionId;
	std::ofstream file;
	std::array<Sample,64> samples = {};
	std::mutex mutex;
	std::condition_variable ready;
	std::size_t first = 0, count = 0;
	bool stopping = false;
	std::thread worker;

	ProfileOutput()
	{
		CreateDirectoryA("PerformanceLogs", nullptr);
		sessionId = std::to_string(GetTickCount64());
		std::ifstream existing("PerformanceLogs/render_profile_v1.csv", std::ios::binary | std::ios::ate);
		const bool needsHeader = !existing || existing.tellg() == std::streampos(0);
		file.open("PerformanceLogs/render_profile_v1.csv", std::ios::out | std::ios::app);
		if (!file)
			std::cout << "[프로파일] CSV 로그 파일을 열 수 없습니다.\n";
		else if (needsHeader)
			file << "session_id,elapsed_seconds,fps,average_frame_ms,minimum_frame_ms,"
				<< "maximum_frame_ms,average_draw_calls,last_draw_calls,average_scene_batches,"
				<< "last_scene_batches,average_triangle_instances,last_triangle_instances,"
				<< "average_instance_upload_kib,mesh_cache_memory_hits,mesh_cache_disk_hits,"
				<< "mesh_cache_writes\n";
		file.flush();
		worker = std::thread([this] { WriteSamples(); });
	}

	~ProfileOutput()
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			stopping = true;
		}
		ready.notify_one();
		worker.join();
	}

	void Submit(const Sample& sample)
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			// Keep recent diagnostics without blocking a frame if the output stalls.
			if (count == samples.size())
			{
				first = (first + 1) % samples.size();
				--count;
			}
			samples[(first + count) % samples.size()] = sample;
			++count;
		}
		ready.notify_one();
	}

	void WriteSamples()
	{
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		for (;;)
		{
			Sample sample;
			{
				std::unique_lock<std::mutex> lock(mutex);
				ready.wait(lock, [this] { return stopping || count > 0; });
				if (count == 0) return;
				sample = samples[first];
				first = (first + 1) % samples.size();
				--count;
			}
			WriteSample(sample);
		}
	}

	void WriteSample(const Sample& sample)
	{
		if (file.is_open())
		{
			file << std::fixed << std::setprecision(3)
				<< sessionId << ',' << sample.elapsedSeconds << ',' << sample.fps << ','
				<< sample.averageFrameMs << ',' << sample.minimumFrameMs << ',' << sample.maximumFrameMs << ','
				<< sample.averageDrawCalls << ',' << sample.lastDrawCalls << ','
				<< sample.averageSceneBatches << ',' << sample.lastSceneBatches << ','
				<< sample.averageInstances << ',' << sample.lastInstances << ','
				<< sample.averageInstanceUploadKib << ',' << sample.memoryHits << ','
				<< sample.diskHits << ',' << sample.cacheWrites << '\n';
			file.flush();
		}
		std::ostringstream console;
		console << std::fixed << std::setprecision(1)
			<< "[프로파일] FPS: " << sample.fps
			<< " | Frame ms avg/min/max: " << sample.averageFrameMs << '/'
			<< sample.minimumFrameMs << '/' << sample.maximumFrameMs
			<< " | Draw calls/frame: " << sample.averageDrawCalls
			<< " | Last draw calls: " << sample.lastDrawCalls
			<< " | Scene batches/frame: " << sample.averageSceneBatches
			<< " | Triangle instances/frame: " << sample.averageInstances
			<< " | Cache M/D/W: " << sample.memoryHits << '/'
			<< sample.diskHits << '/' << sample.cacheWrites << '\n';
		std::cout << console.str();
	}
};

Renderer::Renderer(int windowSizeX, int windowSizeY, VertexArrayState vertexArrayState)
	: m_VertexArrayState(vertexArrayState)
{
	Initialize(windowSizeX, windowSizeY);
}

Renderer::~Renderer()
{
	DeleteGraphicsResources();
}

bool Renderer::IsInitialized() const
{
	return m_Initialized;
}

void Renderer::Initialize(int windowSizeX, int windowSizeY)
{
	m_WindowSizeX = static_cast<unsigned int>(windowSizeX);
	m_WindowSizeY = static_cast<unsigned int>(windowSizeY);
	m_SolidShader = CompileShaders("./Shaders/SolidRect.vs", "./Shaders/SolidRect.fs");
	m_PostProcessShader = CompileShaders("./Shaders/PostProcess.vs", "./Shaders/PostProcess.fs");

	m_Instances.reserve(32768);
	glGenBuffers(1, &m_InstanceVbo);
	glGenBuffers(1, &m_UnitTriangleVbo);
	glGenBuffers(1, &m_FullscreenVbo);

	const float unitTriangle[] =
	{
		0.f, 0.f,
		1.f, 0.f,
		0.f, 1.f,
	};

	glBindBuffer(GL_ARRAY_BUFFER, m_UnitTriangleVbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(unitTriangle), unitTriangle, GL_STATIC_DRAW);

	const float fullscreenVertices[] =
	{
		-1.f, -1.f, 0.f,  1.f, -1.f, 0.f,  1.f, 1.f, 0.f,
		-1.f, -1.f, 0.f,  1.f, 1.f, 0.f, -1.f, 1.f, 0.f,
	};
	glBindBuffer(GL_ARRAY_BUFFER, m_FullscreenVbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(fullscreenVertices), fullscreenVertices, GL_STATIC_DRAW);

	m_Initialized = m_SolidShader != 0 && m_PostProcessShader != 0 &&
		m_InstanceVbo != 0 && m_UnitTriangleVbo != 0 && m_FullscreenVbo != 0 &&
		CreateVertexArrays() && CreateFrameBuffer();

	if (m_Initialized)
	{
		InitializeUniforms();
		m_PhotoAssetsReady = LoadPhotoAssets();
		InitializeProfileLog();
	}

	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Renderer::InitializeUniforms()
{
	GLint previousProgram = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
	glUseProgram(m_SolidShader);
	const auto location = [this](const char* name) { return glGetUniformLocation(m_SolidShader, name); };
	const struct { const char* name; GLint value; } constants[] = {
		{"u_PhotoAssets", 0}, {"u_SpriteAssets", 1}, {"u_AddressAssets", 2}, {"u_PlayerAssets", 3},
		{"u_WorldBackground", 4}, {"u_IsolatedGround", 5}, {"u_FutureProps", 6}, {"u_GroundReflection", 7},
		{"u_LandCover", 8}, {"u_LandLight", 9}, {"u_SpriteLayerOffset", kSpriteLayerOffset},
		{"u_ReflectionLayerOffset", kReflectionLayerOffset},
	};
	for (const auto& uniform : constants) glUniform1i(location(uniform.name), uniform.value);
	glUniform2f(location("u_Coast"), WorldContent::kCoastWest, WorldContent::kCoastSouth);
	glUniform3f(location("u_Geography"), WorldContent::kGeographyScale,
        WorldContent::kCoastNorthGate, WorldContent::kCoastBayHalfWidth);
	glUniform2f(location("u_RiverBounds"), WorldContent::kRiverMinX, WorldContent::kRiverMaxX);
	m_SceneUniforms = {
		location("u_TerrainCamera"), location("u_TerrainHalfHeight"), location("u_TerrainProjection"), location("u_UseIsolatedGround"),
		location("u_WorldSun"), location("u_WorldSunStrength"), location("u_WaterAmbient"), location("u_WaterSunColor"), location("u_Rain"), location("u_Seasons"),
		location("u_Viewport"), location("u_SurfaceTime"), location("u_LandCoverMapping"),
		location("u_HasLandLight"), location("u_LandLightMapping"),
		location("u_PlayerNextFrame"), location("u_PlayerFrameBlend"),
		location("u_ActorDepth"), location("u_ActorProjection"),
	};
	glUseProgram(m_PostProcessShader);
	glUniform1i(glGetUniformLocation(m_PostProcessShader, "u_Scene"), 0);
    glUniform1i(glGetUniformLocation(m_PostProcessShader,"u_Targets"),1);
    m_BeamLimitsLocation=glGetUniformLocation(m_PostProcessShader,"u_BeamLimits[0]");
    m_BeamLocation=glGetUniformLocation(m_PostProcessShader,"u_Beam");
    m_PointerLocation=glGetUniformLocation(m_PostProcessShader,"u_Pointer");
    m_LootHintLocation=glGetUniformLocation(m_PostProcessShader,"u_LootHint");
    glUniform1i(glGetUniformLocation(m_PostProcessShader,"u_LootAtlas"),2);
    m_BatchPickLocation=location("u_Pick");
	glUseProgram(previousProgram);
}

bool Renderer::CreateVertexArrays()
{
	const GLint localPosition = glGetAttribLocation(m_SolidShader, "a_LocalPosition");
	const GLint fullscreenPosition = glGetAttribLocation(m_PostProcessShader, "a_Position");
	if (localPosition < 0 || fullscreenPosition < 0) return false;
	const struct { const char* name; GLint components; std::size_t offset; } attributes[] = {
		{"a_TriangleA", 2, offsetof(TriangleInstance, ax)},
		{"a_TriangleB", 2, offsetof(TriangleInstance, bx)},
		{"a_TriangleC", 2, offsetof(TriangleInstance, cx)},
		{"a_InstanceColor", 4, offsetof(TriangleInstance, r)},
		{"a_UvA", 2, offsetof(TriangleInstance, ua)},
		{"a_UvB", 2, offsetof(TriangleInstance, ub)},
		{"a_UvC", 2, offsetof(TriangleInstance, uc)},
		{"a_TextureLayer", 1, offsetof(TriangleInstance, layer)},
	};
	GLint locations[sizeof(attributes) / sizeof(attributes[0])];
	for (std::size_t i = 0; i < sizeof(locations) / sizeof(locations[0]); ++i) {
		locations[i] = glGetAttribLocation(m_SolidShader, attributes[i].name);
		if (locations[i] < 0) return false;
	}

	GLint previousVao = 0;
	glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
	glGenVertexArrays(1, &m_SceneVao);
	glGenVertexArrays(1, &m_FullscreenVao);
	if (!m_SceneVao || !m_FullscreenVao) return false;
	glBindVertexArray(m_SceneVao);
	glBindBuffer(GL_ARRAY_BUFFER, m_UnitTriangleVbo);
	glEnableVertexAttribArray(localPosition);
	glVertexAttribPointer(localPosition, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glBindBuffer(GL_ARRAY_BUFFER, m_InstanceVbo);
	for (std::size_t i = 0; i < sizeof(locations) / sizeof(locations[0]); ++i) {
		const auto& attribute = attributes[i];
		glEnableVertexAttribArray(locations[i]);
		glVertexAttribPointer(locations[i], attribute.components, GL_FLOAT, GL_FALSE, sizeof(TriangleInstance),
			reinterpret_cast<const void*>(attribute.offset));
		glVertexAttribDivisor(locations[i], 1);
	}
	glBindVertexArray(m_FullscreenVao);
	glBindBuffer(GL_ARRAY_BUFFER, m_FullscreenVbo);
	glEnableVertexAttribArray(fullscreenPosition);
	glVertexAttribPointer(fullscreenPosition, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
	glBindVertexArray(previousVao);
	return true;
}

bool Renderer::LoadPhotoAssets()
{
    const struct {int layer;const wchar_t* name;bool fourCells;} assets[]={
        {0,L"terrain-city-photoreal-v3.png",false},
        {1,L"terrain-wilderness-photoreal-v3.png",false},
        {5,L"street-props-future-ruin.png",true},
        {7,L"characters-future-ruin.png",true},
        {8,L"world-items-cutout-future-ruin.png",true},
        {11,L"address-sign-street-v2.png",false},
        {12,L"bridge-pier-future-ruin.png",false},
        {13,L"street-variants-future-ruin.png",true},
        {17,L"terrain-variants-natural-v2.png",false},
        {23,L"nature-props-future-ruin.png",true},
        {35,L"street-furniture-future-ruin.png",true},
        {36,L"nature-trees-future-ruin.png",true},
        {50,L"terrain-built-photoreal-v4.png",false},
        {51,L"terrain-natural-photoreal-v4.png",false},
    };
    wchar_t modulePath[MAX_PATH]={};
    GetModuleFileNameW(nullptr,modulePath,MAX_PATH);
    std::wstring executableDir(modulePath);
    const size_t slash=executableDir.find_last_of(L"\\/");
    if(slash!=std::wstring::npos) executableDir.resize(slash+1);
    const std::wstring paths[]={executableDir+L"..\\SimpleGame\\Assets\\",
        executableDir+L"..\\..\\SimpleGame\\Assets\\",executableDir+L"Assets\\",
        L"Assets\\",L"SimpleGame\\Assets\\"};
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok) return false;
    const int side=1024,artLayers=int(sizeof(assets)/sizeof(assets[0])),shadowSlot=artLayers,emptySlot=artLayers+1;
    glGenTextures(1,&m_PhotoTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,emptySlot+1,0,
        GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenTextures(1,&m_SpriteTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_SpriteTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,512,512,kSpriteCellCount,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
    // Logical IDs are shared with the shader and sprite metadata. Only backed images need storage.
    GLint photoSlots[kPhotoLayerCount];
    std::fill_n(photoSlots,kPhotoLayerCount,emptySlot);
    photoSlots[16]=shadowSlot;
    int spriteLayer=0;
    int cachedAssets=0;
    bool loaded=true;
    for(int slot=0;slot<artLayers;++slot)
    {
        const auto& asset=assets[slot];
        const int layer=asset.layer;
        photoSlots[layer]=slot;
        const bool fourCellAtlas=asset.fourCells;
        std::wstring sourcePath;
        for(const auto& root:paths) if(GetFileAttributesW((root+asset.name).c_str())!=INVALID_FILE_ATTRIBUTES) {sourcePath=root+asset.name;break;}
        std::vector<unsigned char> bytes(size_t(side)*side*4);
        const unsigned processingVersion=layer>=50?2:1;
        const bool cached=!sourcePath.empty() && AssetCache::Load(sourcePath,bytes,processingVersion);
        if(cached) ++cachedAssets;
        if(!cached) {
        std::unique_ptr<Gdiplus::Bitmap> source;
        for(const std::wstring& root:paths)
        {
            auto candidate=std::make_unique<Gdiplus::Bitmap>((root+asset.name).c_str());
            if(candidate->GetLastStatus()==Gdiplus::Ok)
            {
                source=std::move(candidate);
                break;
            }
        }
        if(!source) {std::wcerr<<L"Missing asset: "<<asset.name<<L"\n";loaded=false;break;}
        Gdiplus::Bitmap canvas(side,side,PixelFormat32bppARGB);
        Gdiplus::Graphics graphics(&canvas);
        graphics.Clear(Gdiplus::Color(0,0,0,0));
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if(fourCellAtlas)
        {
            // Atlas sources may be wide or tall. Fit each cell separately,
            // retaining the original object's aspect before alpha trimming.
            const int sourceCellW=source->GetWidth()/2;
            const int sourceCellH=source->GetHeight()/2;
            for(int quadrant=0;quadrant<4;++quadrant)
            {
                const float fit=(std::min)(496.f/sourceCellW,496.f/sourceCellH);
                const int w=int(sourceCellW*fit),h=int(sourceCellH*fit);
                const int dx=(quadrant%2)*512+8+(496-w)/2;
                const int dy=(quadrant/2)*512+8+(496-h)/2;
                std::unique_ptr<Gdiplus::Bitmap> cell(source->Clone(
                    Gdiplus::Rect((quadrant%2)*sourceCellW,(quadrant/2)*sourceCellH,sourceCellW,sourceCellH),PixelFormat32bppARGB));
                graphics.DrawImage(cell.get(),Gdiplus::Rect(dx,dy,w,h),
                    0,0,sourceCellW,sourceCellH,Gdiplus::UnitPixel);
            }
        }
        else if(layer>=50)
        {
            // Ground atlases fill every pixel, including the filter footprint
            // at their edges. They must not receive sprite letterboxing.
            Gdiplus::ImageAttributes edgeSampling;
            edgeSampling.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
            graphics.DrawImage(source.get(),Gdiplus::Rect(0,0,side,side),
                0,0,source->GetWidth(),source->GetHeight(),Gdiplus::UnitPixel,&edgeSampling);
        }
        else
        {
            const float fit=(std::min)(float(side)/source->GetWidth(),
                float(side)/source->GetHeight());
            const int width=int(source->GetWidth()*fit);
            const int height=int(source->GetHeight()*fit);
            graphics.DrawImage(source.get(),(side-width)/2,(side-height)/2,width,height);
        }
        Gdiplus::Rect bounds(0,0,side,side);
        Gdiplus::BitmapData pixels={};
        if(canvas.LockBits(&bounds,Gdiplus::ImageLockModeRead,
            PixelFormat32bppARGB,&pixels)!=Gdiplus::Ok) {loaded=false;break;}
        for(int y=0;y<side;++y)
            std::memcpy(bytes.data()+size_t(y)*side*4,
                static_cast<const unsigned char*>(pixels.Scan0)+y*pixels.Stride,
                size_t(side)*4);
        canvas.UnlockBits(&pixels);
        if(layer>=2 && layer!=17 && layer<50)
        {
            const int regions=fourCellAtlas?4:1;
            for(int quadrant=0;quadrant<regions;++quadrant)
            {
                const int span=fourCellAtlas?512:side;
                const int rx=fourCellAtlas?(quadrant%2)*512:0;
                const int ry=fourCellAtlas?(quadrant/2)*512:0;
                std::vector<unsigned char> visited(size_t(span)*span,0),keep(size_t(span)*span,0);
                std::vector<int> largest;
                // Segment opaque pixels first: a faint alpha bridge must not
                // connect an unrelated object to the principal silhouette.
                for(int y=0;y<span;++y) for(int x=0;x<span;++x)
                {
                    const int seed=y*span+x;
                    if(visited[seed] || bytes[(size_t(ry+y)*side+rx+x)*4+3]<32) continue;
                    visited[seed]=1;
                    std::vector<int> part(1,seed);
                    for(size_t head=0;head<part.size();++head)
                    {
                        const int cx=part[head]%span,cy=part[head]/span;
                        for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
                        {
                            const int nx=cx+dx,ny=cy+dy;
                            if(nx<0 || nx>=span || ny<0 || ny>=span) continue;
                            const int next=ny*span+nx;
                            if(visited[next] || bytes[(size_t(ry+ny)*side+rx+nx)*4+3]<32) continue;
                            visited[next]=1;part.push_back(next);
                        }
                    }
                    if(part.size()>largest.size()) largest=std::move(part);
                }
                for(int pixel:largest) keep[pixel]=1;
                // Retain only the soft antialias fringe adjacent to the body.
                for(int pixel:largest)
                {
                    const int x=pixel%span,y=pixel/span;
                    for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx)
                    {
                        const int nx=x+dx,ny=y+dy;
                        if(nx>=0 && nx<span && ny>=0 && ny<span &&
                            bytes[(size_t(ry+ny)*side+rx+nx)*4+3]<32)
                            keep[ny*span+nx]=1;
                    }
                }
                for(int y=0;y<span;++y) for(int x=0;x<span;++x)
                    if(!keep[y*span+x]) {
                        const size_t offset=(size_t(ry+y)*side+rx+x)*4;
                        bytes[offset]=bytes[offset+1]=bytes[offset+2]=bytes[offset+3]=0;
                    }
            }
        }
        if(!sourcePath.empty()) AssetCache::Save(sourcePath,bytes,processingVersion);
        }
        // All screen sprites use their visible pixels as the geometry.
        // This removes the transparent margin that made feet and walls float.
        if(layer>=2 && layer!=17 && layer<50)
        {
            const int regions=fourCellAtlas?4:1;
            for(int quadrant=0;quadrant<regions;++quadrant)
            {
                const int rx=fourCellAtlas?(quadrant%2)*512:0;
                const int ry=fourCellAtlas?(quadrant/2)*512:0;
                const int span=fourCellAtlas?512:side;
                int left=rx+span,top=ry+span,right=rx-1,bottom=ry-1;
                for(int y=ry;y<ry+span;++y)
                    for(int x=rx;x<rx+span;++x)
                        if(bytes[(size_t(y)*side+x)*4+3]>32)
                        {
                            left=(std::min)(left,x);right=(std::max)(right,x);
                            top=(std::min)(top,y);bottom=(std::max)(bottom,y);
                        }
                if(right>=left && bottom>=top)
                {
                    // Keep linear filtering inside this cell at atlas seams.
                    const float minX=fourCellAtlas?float(rx)+0.5f:0.f;
                    const float minY=fourCellAtlas?float(ry)+0.5f:0.f;
                    const float maxX=fourCellAtlas?float(rx+span)-0.5f:float(side);
                    const float maxY=fourCellAtlas?float(ry+span)-0.5f:float(side);
                    m_SpriteBounds[layer][quadrant]={
                        (std::max)(float(left),minX)/side,
                        (std::max)(float(top),minY)/side,
                        (std::min)(float(right+1),maxX)/side,
                        (std::min)(float(bottom+1),maxY)/side,true,layer};
                }
            }
        }
        for(int q=0;q<(fourCellAtlas?4:1);++q) {
            const auto& b=m_SpriteBounds[layer][q];if(!b.valid) continue;
            auto& mask=m_AlphaMasks[layer][q];mask.resize(4096);
            for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
                int ix=(std::min)(side-1,int((b.u0+(b.u1-b.u0)*(x+.5f)/64)*side));
                int iy=(std::min)(side-1,int((b.v0+(b.v1-b.v0)*(y+.5f)/64)*side));
                mask[y*64+x]=bytes[(size_t(iy)*side+ix)*4+3];
            }
        }
        if(layer==11) {
            m_AddressBase.resize(256*256*4);
            for(int y=0;y<256;++y) for(int x=0;x<256;++x)
                std::memcpy(&m_AddressBase[(y*256+x)*4],&bytes[(size_t(y*4)*side+x*4)*4],4);

        }
        if(fourCellAtlas)
        {
            glBindTexture(GL_TEXTURE_2D_ARRAY,m_SpriteTextureArray);
            for(int quadrant=0;quadrant<4;++quadrant)
            {
                const int rx=(quadrant%2)*512,ry=(quadrant/2)*512;
                std::vector<unsigned char> isolated(size_t(512)*512*4);
                for(int y=0;y<512;++y)
                    std::memcpy(isolated.data()+size_t(y)*512*4,
                        bytes.data()+(size_t(ry+y)*side+rx)*4,size_t(512)*4);
                glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,spriteLayer,512,512,1,GL_BGRA,GL_UNSIGNED_BYTE,isolated.data());
                auto& region=m_SpriteBounds[layer][quadrant];
                region.u0=region.u0*2.f-float(quadrant%2);
                region.u1=region.u1*2.f-float(quadrant%2);
                region.v0=region.v0*2.f-float(quadrant/2);
                region.v1=region.v1*2.f-float(quadrant/2);
                region.textureLayer=kSpriteLayerOffset+spriteLayer++;
                if(!region.valid) std::cerr<<"Empty sprite cell: layer "<<layer<<" quadrant "<<quadrant<<"\n";
            }
            glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
        }
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,slot,side,side,1,
            GL_BGRA,GL_UNSIGNED_BYTE,bytes.data());
    }
    if(loaded)
    {
        // Radial alpha shadow is generated once, then uses the same batch.
        std::vector<unsigned char> shadow(size_t(side)*side*4,0);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,emptySlot,side,side,1,GL_BGRA,GL_UNSIGNED_BYTE,shadow.data());
        GLint previousProgram=0;
        glGetIntegerv(GL_CURRENT_PROGRAM,&previousProgram);
        glUseProgram(m_SolidShader);
        glUniform1iv(glGetUniformLocation(m_SolidShader,"u_PhotoSlots[0]"),kPhotoLayerCount,photoSlots);
        glUseProgram(previousProgram);
        for(int y=0;y<side;++y) for(int x=0;x<side;++x)
        {
            const float dx=(float(x)-side*0.5f)/(side*0.5f);
            const float dy=(float(y)-side*0.5f)/(side*0.5f);
            const float falloff=(std::max)(0.f,1.f-dx*dx-dy*dy);
            const size_t offset=(size_t(y)*side+x)*4;
            shadow[offset]=shadow[offset+1]=shadow[offset+2]=255;
            shadow[offset+3]=static_cast<unsigned char>(170.f*falloff*falloff);
        }
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,shadowSlot,side,side,1,
            GL_BGRA,GL_UNSIGNED_BYTE,shadow.data());
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glBindTexture(GL_TEXTURE_2D_ARRAY,m_SpriteTextureArray);
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY,0);
    Gdiplus::GdiplusShutdown(token);
    std::cout<<"[Assets] processed atlas cache "<<cachedAssets<<"/"<<artLayers<<std::endl;
    if(loaded) {m_PlayerAnimationReady=LoadPlayerAnimation();m_FuturePropsReady=LoadFutureProps();}
    if(!loaded)
    {
        glDeleteTextures(1,&m_PhotoTextureArray);
        m_PhotoTextureArray=0;
        glDeleteTextures(1,&m_SpriteTextureArray); m_SpriteTextureArray=0;
        std::cerr<<"Photo assets missing: falling back to procedural shapes.\n";
    }
    return loaded;
}

void Renderer::ResizePickTexture()
{
    m_PickOwner=nullptr;
    glBindTexture(GL_TEXTURE_2D,m_PickTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R16UI,m_WindowSizeX,m_WindowSizeY,0,GL_RED_INTEGER,GL_UNSIGNED_SHORT,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
}

bool Renderer::CreateFrameBuffer()
{
	glGenFramebuffers(1, &m_SceneFrameBuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFrameBuffer);

	glGenTextures(1, &m_SceneTexture);
	glBindTexture(GL_TEXTURE_2D, m_SceneTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_WindowSizeX, m_WindowSizeY, 0, GL_RGBA, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_SceneTexture, 0);
    // One extra 16-bit output shares the real visibility, animation and depth pass.
    glGenTextures(1,&m_PickTexture);
    ResizePickTexture();
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,m_PickTexture,0);
    const GLenum outputs[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2,outputs);

	glGenRenderbuffers(1, &m_DepthBuffer);
	glBindRenderbuffer(GL_RENDERBUFFER, m_DepthBuffer);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_WindowSizeX, m_WindowSizeY);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_DepthBuffer);

	const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);

	if (status != GL_FRAMEBUFFER_COMPLETE)
	{
		std::cout << "장면 프레임버퍼를 만들 수 없습니다. 상태: " << status << "\n";
		return false;
	}

	return true;
}

void Renderer::DeleteGraphicsResources()
{
    DeletePlayerModel();
	m_ProfileOutput.reset();
    for(auto& model:m_LivingGpu) {
        if(model.vao)glDeleteVertexArrays(1,&model.vao);
        if(model.vbo)glDeleteBuffers(1,&model.vbo);
        if(model.ebo)glDeleteBuffers(1,&model.ebo);
        if(model.materialBuffer)glDeleteBuffers(1,&model.materialBuffer);
        if(model.basecolor)glDeleteTextures(1,&model.basecolor);
    }
    if(m_LivingOpaqueProgram.id)glDeleteProgram(m_LivingOpaqueProgram.id);
    if(m_LivingCoverageProgram.id)glDeleteProgram(m_LivingCoverageProgram.id);
    if(m_BuildingShadowProgram.id)glDeleteProgram(m_BuildingShadowProgram.id);
    if(m_BuildingSunProgram.id)glDeleteProgram(m_BuildingSunProgram.id);
    if(m_BuildingSunFramebuffer)glDeleteFramebuffers(1,&m_BuildingSunFramebuffer);
    for(auto& shadow:m_BuildingShadowCache)if(shadow.texture)glDeleteTextures(1,&shadow.texture);
    if(m_LivingPartBuffer)glDeleteBuffers(1,&m_LivingPartBuffer);
    if(m_LivingPartTexture)glDeleteTextures(1,&m_LivingPartTexture);
    if(m_DoorMotionBuffer)glDeleteBuffers(1,&m_DoorMotionBuffer);
    if(m_DoorMotionTexture)glDeleteTextures(1,&m_DoorMotionTexture);
    if(m_RoomMap) {glDeleteTextures(1,&m_RoomMap);m_RoomMap=0;}
    if(m_BuildingAlbedoTexture)glDeleteTextures(1,&m_BuildingAlbedoTexture);
    if(m_BuildingSurfaceTexture)glDeleteTextures(1,&m_BuildingSurfaceTexture);
    if(m_ModelFallbackTexture)glDeleteTextures(1,&m_ModelFallbackTexture);
	if (m_DepthBuffer != 0) glDeleteRenderbuffers(1, &m_DepthBuffer);

    if(m_PlayerTextureArray!=0) glDeleteTextures(1,&m_PlayerTextureArray);
    if(m_FuturePropTextureArray!=0) glDeleteTextures(1,&m_FuturePropTextureArray);
    glDeleteTextures(GLsizei(m_AddressPages.size()),m_AddressPages.data());
    if(m_PhotoTextureArray!=0) glDeleteTextures(1,&m_PhotoTextureArray);
    if(m_LandCoverTexture!=0) glDeleteTextures(1,&m_LandCoverTexture);
    if(m_SpriteTextureArray!=0) glDeleteTextures(1,&m_SpriteTextureArray);
	if (m_SceneTexture != 0) glDeleteTextures(1, &m_SceneTexture);

	if (m_SceneFrameBuffer != 0) glDeleteFramebuffers(1, &m_SceneFrameBuffer);
    if(m_PickTexture) glDeleteTextures(1,&m_PickTexture);
    if(m_LootAtlas) glDeleteTextures(1,&m_LootAtlas);
	if (m_SceneVao != 0) glDeleteVertexArrays(1, &m_SceneVao);
	if (m_FullscreenVao != 0) glDeleteVertexArrays(1, &m_FullscreenVao);

	if (m_FullscreenVbo != 0) glDeleteBuffers(1, &m_FullscreenVbo);

	if (m_UnitTriangleVbo != 0) glDeleteBuffers(1, &m_UnitTriangleVbo);

	if (m_InstanceVbo != 0) glDeleteBuffers(1, &m_InstanceVbo);

	if (m_PostProcessShader != 0) glDeleteProgram(m_PostProcessShader);

	if (m_SolidShader != 0) glDeleteProgram(m_SolidShader);
}

void Renderer::SetObjectScale(float pivotX, float pivotY, float scale)
{
    m_ObjectPivotX=pivotX*2.f/ViewWidth();
    m_ObjectPivotY=pivotY*2.f/ViewHeight();
    m_ObjectScale=scale;
}

void Renderer::ResetObjectScale()
{
    m_ObjectScale=1.f;
}

void Renderer::Resize(int width,int height)
{
    if(width<=0 || height<=0 || (m_WindowSizeX==unsigned(width) && m_WindowSizeY==unsigned(height))) return;
    m_WindowSizeX=unsigned(width);m_WindowSizeY=unsigned(height);
    m_Instances.clear();
    m_BatchUsesSceneTextures=m_BatchUsesPlayerFrames=false;
    glBindTexture(GL_TEXTURE_2D,m_SceneTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,width,height,0,GL_RGBA,GL_FLOAT,nullptr);
    ResizePickTexture();
    glBindRenderbuffer(GL_RENDERBUFFER,m_DepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,width,height);
    glBindRenderbuffer(GL_RENDERBUFFER,0);
    glBindTexture(GL_TEXTURE_2D,0);
    glViewport(0,0,width,height);
}
void Renderer::WarmSceneAssets(bool home) {
    // GL calls stay on the context thread while terrain or the saved world is decoded.
    if(!HasPhotoAssets()) return;
    // Allocate terrain shaders and render targets while the CPU constructs the world.
    PrepareTerrainRenderer();
    if(m_LivingOpaqueProgram.id && (!home || m_LivingGpu[0].vao)) return;
    GLint vao=0,program=0,buffer=0,unit=0,uniformBuffer=0;
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING,&uniformBuffer);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&buffer);
    glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    glGetIntegerv(GL_ACTIVE_TEXTURE,&unit);
    PrepareLivingModel(ModularBuildings::ModelCount+ItemArt::Water,SupplyMesh::asset(ItemArt::Water));
    if(home) {
        if(const auto* model=ModularBuildings::Get(0)) PrepareLivingModel(0,*model);
    }
    glBindBuffer(GL_UNIFORM_BUFFER,uniformBuffer);
    glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,buffer);
    glUseProgram(program);glActiveTexture(unit);
}

void Renderer::PrepareTerrainRenderer() {
    if(!m_WorldBackground) {
        Background::RendererConfig config;
        if(GetFileAttributesW(L"Shaders/Background.vs")==INVALID_FILE_ATTRIBUTES) {
            wchar_t module[MAX_PATH]={};
            GetModuleFileNameW(nullptr,module,MAX_PATH);
            const std::wstring path(module);
            config.assetRoot=path.substr(0,path.find_last_of(L"\\\\/"));
        }
        auto terrain=std::make_unique<Background::BackgroundRenderer>();
        terrain->Initialize(m_WindowSizeX,m_WindowSizeY,config);
        m_WorldBackground=std::move(terrain);
    }
}

void Renderer::UploadWorldBackground(Background::RenderMesh mesh,float originX,float originY,Background::RenderMesh* previous) {
    FlushBatch();
    PrepareTerrainRenderer();
    m_WorldBackground->SetMesh(std::move(mesh),previous);
    UpdateLandLightBounds(originX,originY);
}

void Renderer::StageWorldBackground(Background::RenderMesh mesh) {
    m_WorldBackground->StageMesh(std::move(mesh));
}

void Renderer::AdvanceWorldBackgroundUpload() {
    m_WorldBackground->AdvanceMeshUpload();
}

bool Renderer::IsWorldBackgroundUploadReady() const {
    return m_WorldBackground && m_WorldBackground->IsStagedMeshUploaded();
}

void Renderer::CommitWorldBackground(float originX,float originY) {
    FlushBatch();
    m_WorldBackground->CommitStagedMesh();
    UpdateLandLightBounds(originX,originY);
}

void Renderer::UpdateLandLightBounds(float originX,float originY) {
    const auto& field=m_WorldBackground->SceneMesh().groundLight;
    m_LandLightBounds[0]=originX+field.minX;
    m_LandLightBounds[1]=originY+field.minY;
    m_LandLightBounds[2]=1.f/field.extentX;
    m_LandLightBounds[3]=1.f/field.extentY;
}
void Renderer::DrawWorldBackground(const Background::RenderMesh* changedMesh,const CameraProjection::Camera& camera,float hour,
    bool surfaceReflections,DayLighting::Weather weather) {
    if(changedMesh) UploadWorldBackground(*changedMesh,0.f,0.f);
    else FlushBatch();
    if(!m_WorldBackground) return;
    m_WorldBackground->Resize(m_WindowSizeX,m_WindowSizeY);
    Background::FrameOptions options;
    options.antialias=true;
    options.transparentBackground=true;
    options.resolveDepth=false;
    options.groundLighting=surfaceReflections;
    if(m_BackgroundGpuQueries) glQueryCounter(m_BackgroundGpuQueries[0],GL_TIMESTAMP);
    auto viewCamera=camera;
    viewCamera.zoom*=m_ViewZoom;
    m_WorldBackground->RenderToTexture(viewCamera,DayLighting::WithWeather(hour,weather),options);
    if(m_BackgroundGpuQueries) glQueryCounter(m_BackgroundGpuQueries[1],GL_TIMESTAMP);
    // This renderer owns the complete frame. Only the draw state used by its
    // following 2D batch needs restoration, while the standalone module Render
    // entry point retains full caller-state preservation.
    glBindFramebuffer(GL_FRAMEBUFFER,m_SceneFrameBuffer);
    glViewport(0,0,m_WindowSizeX,m_WindowSizeY);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    m_GroundReflectionReady=surfaceReflections && m_WorldBackground->ReflectionTexture()!=0;
    m_BuildingGroundReady=m_WorldBackground->ColorTexture()!=0;
    const float w=ViewWidth()*.5f,h=ViewHeight()*.5f;
    const float points[]={-w,-h,w,-h,w,h,-w,h},uv[]={0,0,1,0,1,1,0,1};
    DrawTexturedQuad(points,uv,4096);
}
void Renderer::SetWorldLight(const DayLighting::State& state) {
    const float brightness=.24f+.76f*state.strength;
    m_WorldTint={brightness*(.8f+.2f*state.sunColor.x),brightness*(.8f+.2f*state.sunColor.y),brightness*(.8f+.2f*state.sunColor.z)};
    m_WorldSun=CameraProjection::Unit(state.direction);m_WorldSunStrength=state.strength;m_WorldShadows=true;
    m_WaterAmbient=state.ambient;
    m_Rain=state.rain;
    m_Seasons=state.seasons;
    m_WaterSunColor=state.sunColor;
}

void Renderer::SetWorldLayout(WorldContent::LayoutVersion version)
{
    if(version==m_WorldLayout) return;
    m_WorldLayout=version;
    m_LandCoverSide=0;
    glUseProgram(m_SolidShader);
    glUniform2f(glGetUniformLocation(m_SolidShader,"u_Coast"),WorldContent::CoastWest(version),WorldContent::CoastSouth(version));
}

void Renderer::BeginPicking(const void* owner,int site,int floor,bool canPickBackpack)
{
    m_PickOwner=owner;
    m_PickSite=site;
    m_PickFloor=floor;
    m_CanPickBackpack=canPickBackpack;
}

unsigned Renderer::RegisterPick(PickKind kind,int index,bool inReach)
{
    // Zero belongs to scenery. 32767 is reserved for the ground backpack.
    if(!m_PickOwner || m_PickTargets.size()>=32766) return 0;
    m_PickTargets.push_back({kind,index});
    return unsigned(m_PickTargets.size())|(inReach?0x8000u:0u);
}

void Renderer::TagLoot(unsigned pick,int item,float distance,float x,float y)
{
    const unsigned id=pick&32767u;
    if(!id || id>m_PickTargets.size() || item<0 || item>ItemArt::Count) return;
    if(m_LootRows.size()<=id) m_LootRows.resize(id+1);
    m_LootRows[id]=static_cast<unsigned char>(item+1);
    if((pick&32768u) && (!m_ClosePick || distance<m_CloseDistance)) {
        m_CloseItem=item;m_ClosePick=id;m_CloseDistance=distance;
        m_CloseX=m_WindowSizeX*.5f+x*m_ViewZoom;
        m_CloseY=m_WindowSizeY*.5f+y*m_ViewZoom;
    }
}

Renderer::Pick Renderer::FocusedLoot(const void* owner,int site,int floor) const
{
    if(!owner || owner!=m_PickOwner || site!=m_PickSite || floor!=m_PickFloor || m_LootRows.empty()) return {};
    if(m_PointerX>=0 && m_PointerY>=0 && m_PointerX<1 && m_PointerY<1) {
        const auto hit=PickAt(owner,site,floor,float((m_PointerX-.5)*ViewWidth()),float((.5-m_PointerY)*ViewHeight()));
        for(size_t i=1;i<m_LootRows.size();++i)
            if(m_LootRows[i] && m_PickTargets[i-1].kind==hit.kind && m_PickTargets[i-1].index==hit.index) return hit;
    }
    return m_ClosePick?m_PickTargets[m_ClosePick-1]:Pick{};
}

// One byte per pick ID followed by cached Korean glyph masks. Hover never
// stalls the render loop with a synchronous read of the selection buffer.
void Renderer::BindLootLabels(bool hover)
{
    const bool mouse=hover && !m_LootRows.empty();
    glUniform4i(m_LootHintLocation,m_CloseItem+1,int(m_CloseX),int(m_CloseY),mouse?int(m_LootRows.size()):0);
    if(!mouse && !m_ClosePick) return;
    glActiveTexture(GL_TEXTURE2);
    if(!m_LootAtlas) {
        constexpr int w=256,h=32*(ItemArt::Count+2);
        BITMAPINFO info={};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        unsigned char* bits=nullptr;
        HDC dc=CreateCompatibleDC(nullptr);
        HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&bits),nullptr,0);
        HFONT font=CreateFontW(-16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"맑은 고딕");
        if(!dc || !bitmap || !font || !bits) {
            if(font) DeleteObject(font);
            if(bitmap) DeleteObject(bitmap);
            if(dc) DeleteDC(dc);
            glUniform4i(m_LootHintLocation,0,0,0,0);glActiveTexture(GL_TEXTURE0);return;
        }
        auto prevBitmap=SelectObject(dc,bitmap),prevFont=SelectObject(dc,font);
        PatBlt(dc,0,0,w,h,BLACKNESS);
        SetTextColor(dc,RGB(255,255,255));SetBkMode(dc,TRANSPARENT);
        for(int i=0;i<=ItemArt::Count+1;++i) {
            RECT key={0,i*32,32,i*32+32},name={41,i*32,251,i*32+32};
            DrawTextW(dc,L"E",1,&key,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
            const wchar_t* label=i>ItemArt::Count?L"가까이 다가가세요":i==ItemArt::Count?L"고철 · 기계부품":ItemArt::Name(i);
            DrawTextW(dc,label,-1,&name,
                DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            if(i<=ItemArt::Count) {
                RECT action={151,i*32,193,i*32+32};
                DrawTextW(dc,i==ItemArt::Cache?L"열기":i==ItemArt::Count?L"회수":L"줍기",-1,&action,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
            }
        }
        GdiFlush();
        std::vector<unsigned char> mask(w*h);
        for(int i=0;i<w*h;++i) mask[i]=bits[4*i];
        SelectObject(dc,prevFont);SelectObject(dc,prevBitmap);
        DeleteObject(font);DeleteObject(bitmap);DeleteDC(dc);
        glGenTextures(1,&m_LootAtlas);
        glBindTexture(GL_TEXTURE_2D,m_LootAtlas);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,w,128+h,0,GL_RED,GL_UNSIGNED_BYTE,nullptr);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,128,w,h,GL_RED,GL_UNSIGNED_BYTE,mask.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    } else glBindTexture(GL_TEXTURE_2D,m_LootAtlas);
    if(mouse) {
        const auto count=m_LootRows.size();
        const int rows=(int(count)+255)/256;
        m_LootRows.resize(rows*256);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,256,rows,GL_RED,GL_UNSIGNED_BYTE,m_LootRows.data());
        m_LootRows.resize(count);
    }
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::SetBatchPick(unsigned id)
{
    if(id==m_BatchPick) return;
    FlushBatch();
    m_BatchPick=id;
}

Renderer::Pick Renderer::PickAt(const void* owner,int site,int floor,float x,float y) const
{
    if(!owner || owner!=m_PickOwner || site!=m_PickSite || floor!=m_PickFloor) return {};
    const double u=double(x)/ViewWidth()+.5,v=.5-double(y)/ViewHeight();
    if(!(u>=0 && v>=0 && u<1 && v<1)) return {};
    // Only deliberate input (click or F) reads a pixel. Hover stays on the GPU.
    GLint previous=0,pack=0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&previous);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
    if(pack) glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    // Pixel pack skips are global. Never let a capture reader redirect
    // this one-pixel read past our four-byte destination.
    GLint rows=0,pixels=0,swap=0;
    glGetIntegerv(GL_PACK_SKIP_ROWS,&rows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&pixels);
    glGetIntegerv(GL_PACK_SWAP_BYTES,&swap);
    if(rows) glPixelStorei(GL_PACK_SKIP_ROWS,0);
    if(pixels) glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    if(swap) glPixelStorei(GL_PACK_SWAP_BYTES,0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,m_SceneFrameBuffer);
    GLint sceneReadBuffer=0;
    glGetIntegerv(GL_READ_BUFFER,&sceneReadBuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    GLuint id=0;
    glReadPixels(int(u*m_WindowSizeX),int(m_WindowSizeY)-1-int(v*m_WindowSizeY),
        1,1,GL_RED_INTEGER,GL_UNSIGNED_INT,&id);
    glReadBuffer(sceneReadBuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,previous);
    if(rows) glPixelStorei(GL_PACK_SKIP_ROWS,rows);
    if(pixels) glPixelStorei(GL_PACK_SKIP_PIXELS,pixels);
    if(swap) glPixelStorei(GL_PACK_SWAP_BYTES,swap);
    if(pack) glBindBuffer(GL_PIXEL_PACK_BUFFER,pack);
    id&=0x7fffu;
    if(id==32767) return {PickKind::Backpack,0};
    return id && id<=m_PickTargets.size()?m_PickTargets[id-1]:Pick{};
}

void Renderer::BeginFrame(float elapsedSeconds)
{
    m_PickOwner=nullptr;
    m_BatchPick=0;
    m_PickTargets.clear();
    m_LootRows.clear();
    m_CloseItem=-1;m_ClosePick=0;
    m_Beam[2]=m_Beam[3]=0;
    m_BeamHand={};
    std::fill_n(m_BeamLimits,17,8.f);
    SetClothing(0,0,false);
	if (m_SubmissionProfile) *m_SubmissionProfile = {};
    m_LivingStats={};
    m_BuildingLightingStats={};
    ResetWorldLight();
    ResetObjectScale();
    m_GroundReflectionReady=false;
    m_BuildingGroundReady=false;
    m_LandLighting=false;
	m_DrawCallsThisFrame = 0;
	m_TriangleInstancesThisFrame = 0;
	m_SceneBatchFlushesThisFrame = 0;
	m_CurrentFrameSeconds = elapsedSeconds;

	if (m_LastFrameStartSeconds >= 0.f)
	{
		const float frameSeconds = m_CurrentFrameSeconds - m_LastFrameStartSeconds;

		if (frameSeconds >= 0.f)
		{
			if (m_FrameTimeSamplesInProfileWindow == 0 || frameSeconds < m_MinFrameSeconds) m_MinFrameSeconds = frameSeconds;
			if (frameSeconds > m_MaxFrameSeconds) m_MaxFrameSeconds = frameSeconds;
			++m_FrameTimeSamplesInProfileWindow;
		}
	}

	m_LastFrameStartSeconds = m_CurrentFrameSeconds;

	if (m_ProfileWindowStartSeconds < 0.f)
	{
		m_ProfileWindowStartSeconds = elapsedSeconds;
	}

	m_Instances.clear();
    m_BatchUsesSceneTextures=m_BatchUsesPlayerFrames=false;
	glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFrameBuffer);
	glViewport(0, 0, m_WindowSizeX, m_WindowSizeY);
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glClearColor(0.012f, 0.023f, 0.032f, 1.f);
    glDepthMask(GL_TRUE);glClearDepth(1.0);
	const GLfloat clearScene[]={.012f,.023f,.032f,1.f};
    const GLuint clearTargets[]={0,0,0,0};
    glClearBufferfv(GL_COLOR,0,clearScene);
    glClearBufferuiv(GL_COLOR,1,clearTargets);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void Renderer::DrawRain(DayLighting::Weather weather,float seconds)
{
    const float precipitation=weather.rain+weather.snow;
    const float foliage=(weather.calendar.spring+weather.calendar.autumn)*(1.f-weather.cloud)*m_WorldSunStrength;
    if(precipitation<.002f && foliage<.01f) return;
    FlushBatch();
    // The streaks are translucent and cannot become a target or erase the ID
    // of a resident, door or item behind them.
    glColorMaski(1,GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
    const float w=ViewWidth(),h=ViewHeight(),pixel=1.f/ViewZoom();
    const float glint=1.f+.9f*(1.f-m_WorldSunStrength);
    const float cx=(m_TerrainCameraX-m_TerrainCameraY)*m_TerrainHalfWidth;
    const float cy=(m_TerrainCameraX+m_TerrainCameraY)*m_TerrainHalfHeight;
    const float t=std::fmod(seconds,6.f*DayLighting::SecondsPerHour);
    const float wind=std::copysign(.24f*t-.065f/.23f*std::cos(.23f*t),weather.drift);
    const int count=precipitation<.002f?0:(std::min)(1500,int(m_WindowSizeX*m_WindowSizeY/1850.f));
    unsigned seed=0xbf0ae4c5u;
    auto random=[&]() {
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        return float(seed>>8)/16777216.f;
    };
    auto wrap=[](float value,float span) {
        return value-span*std::floor(value/span)-span*.5f;
    };
    for(int i=0;i<count;++i) {
        const float plane=random(),u=random(),v=random(),weight=random();
        const float alpha=DayLighting::Smooth(weight*.73f,weight*.73f+.26f,precipitation);
        if(alpha<=0.f) continue;
        if(std::fmod(u*73.17f+v*29.5f,1.f)<weather.snow/precipitation) {
            const float depth=.70f+.4f*plane;
            const float x=wrap(u*w+(wind*31.f+9.f*std::sin(t*1.9f+v*54.f))*pixel-cx*depth,w+5.f*pixel);
            const float y=wrap(v*h-(18.f+plane*34.f)*t*pixel-cy*depth,h+5.f*pixel);
            const float radius=(.64f+plane*1.05f)*pixel;
            DrawLine(x-radius,y,x+radius,y,2.f*radius,.90f,.95f,1.f,(.42f+.40f*plane)*alpha);
            continue;
        }
        const float fall=137.f+plane*119.f;
        const float length=(6.f+plane*8.f)*pixel;
        const float depth=.74f+.36f*plane;
        const float x=wrap(u*w+fall*wind*pixel-cx*depth,w+length);
        const float y=wrap(v*h-fall*t*pixel-cy*depth,h+length*2.f);
        DrawLine(x,y,x+weather.drift*length,y-length,(.75f+plane*.44f)*pixel,
            .73f*glint,.86f*glint,glint,(.13f+.24f*plane)*alpha);
    }
    if(foliage>.01f) {
        // A separate stream keeps the same leaves in view as showers come and go.
        seed=0x76ef135bu;
        const bool autumn=weather.calendar.autumn>weather.calendar.spring;
        const int n=(std::min)(64,int(m_WindowSizeX*m_WindowSizeY/28500.f));
        for(int i=0;i<n;++i) {
            const float u=random(),v=random(),z=random();
            const float phase=t*(1.8f+z)+v*31.f,depth=.75f+.25f*z;
            const float x=wrap(u*w+(16.f*t+13.f*std::sin(phase))*pixel-cx*depth,w+8.f*pixel);
            const float y=wrap(v*h-(12.f+z*21.f)*t*pixel-cy*depth,h+8.f*pixel);
            const float r=pixel*(.75f+1.4f*z);
            DrawLine(x-r,y,x+r,y+r*std::cos(phase),r*(1.1f+.5f*std::sin(phase)),
                1.f,autumn?.48f+.26f*u:.81f,autumn?.17f:.87f,foliage*(.48f+.34f*z));
        }
    }
    FlushBatch();
    glColorMaski(1,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
}

void Renderer::BeginInteriorLayer()
{
    FlushBatch();
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void Renderer::EndFrame()
{
	FlushBatch();
	auto* const profile = m_SubmissionProfile;
	const bool profiling = profile != nullptr;
	const auto postStart = SubmissionStamp(profiling);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, m_WindowSizeX, m_WindowSizeY);
	glDisable(GL_BLEND);
	glUseProgram(m_PostProcessShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, m_SceneTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,m_PickTexture);
    glActiveTexture(GL_TEXTURE0);
    const bool hover=m_PickOwner && m_PointerX>=0 && m_PointerY>=0 && m_PointerX<1 && m_PointerY<1;
    BindLootLabels(hover);
    glUniform4fv(m_BeamLocation,1,m_Beam);
    if(m_Beam[2]!=0.f || m_Beam[3]!=0.f) glUniform1fv(m_BeamLimitsLocation,17,m_BeamLimits);
    glUniform3i(m_PointerLocation,hover?int(m_PointerX*m_WindowSizeX):-1,
        hover?int(m_WindowSizeY)-1-int(m_PointerY*m_WindowSizeY):-1,m_CanPickBackpack);
	const bool preserveVao = m_VertexArrayState == VertexArrayState::Preserve;
	const auto queryStart = SubmissionStamp(profiling);
	GLint previousVao = 0;
	if (preserveVao) glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
	const auto queryEnd = preserveVao ? SubmissionStamp(profiling) : queryStart;
	glBindVertexArray(m_FullscreenVao);
	glDrawArrays(GL_TRIANGLES, 0, 6);
	++m_DrawCallsThisFrame;
	glBindVertexArray(previousVao);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	if (profile)
	{
		const auto postEnd = SubmissionClock::now();
		profile->vaoQueryMs += SubmissionMilliseconds(queryStart, queryEnd);
		profile->postMs += SubmissionMilliseconds(postStart, queryStart)
			+ SubmissionMilliseconds(queryEnd, postEnd);
	}
	LogFrameProfile();
}

void Renderer::PrepareBuildingMaterials()
{
    if(m_BuildingAlbedoTexture) return;
    namespace Pack=BuildingMaterialPack;
    std::wstring exe(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,&exe[0],DWORD(exe.size()));
    if(!n || n>=exe.size()) throw std::runtime_error("Cannot locate building materials");
    exe.resize(n);exe.resize(exe.find_last_of(L"\\/")+1);
    std::ifstream pack(exe+Pack::FileName,std::ios::binary|std::ios::ate);
    Pack::Header header={};
    if(pack.tellg()!=Pack::FileSize || !pack.seekg(0).read(reinterpret_cast<char*>(&header),sizeof(header)) ||
       header.magic!=Pack::Magic || header.version!=1 || header.checksum!=Pack::Checksum(&header,offsetof(Pack::Header,checksum)))
        throw std::runtime_error("Invalid building material pack header");
    std::vector<unsigned char> pixels(Pack::LayerBytes);
    GLuint textures[2]={};
    glGenTextures(2,textures);
    for(int map=0;map<2;++map) {
        glActiveTexture(GL_TEXTURE0+(map?kBuildingSurfaceTextureUnit:kBuildingAlbedoTextureUnit));
        glBindTexture(GL_TEXTURE_2D_ARRAY,textures[map]);
        glTexImage3D(GL_TEXTURE_2D_ARRAY,0,map?GL_RGBA8:GL_SRGB8_ALPHA8,Pack::Side,Pack::Side,Pack::Layers,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        for(int layer=0;layer<Pack::Layers;++layer) {
            if(layer==0) {
                std::fill(pixels.begin(),pixels.end(),map?128:255);
                if(map) for(size_t i=3;i<pixels.size();i+=4) pixels[i]=255;
            } else if(!pack.read(reinterpret_cast<char*>(pixels.data()),pixels.size()) ||
                      Pack::Checksum(pixels.data(),pixels.size())!=header.pixels[map][layer-1]) {
                glDeleteTextures(2,textures);
                glActiveTexture(GL_TEXTURE0);
                throw std::runtime_error("Invalid building material pixels");
            }
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,Pack::Side,Pack::Side,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        }
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    }
    std::copy_n(header.means,m_BuildingTextureMeans.size(),m_BuildingTextureMeans.begin());
    m_BuildingAlbedoTexture=textures[0];m_BuildingSurfaceTexture=textures[1];
    // Keep the model-specific sampler complete for models that use only the
    // shared material array; some OpenGL drivers inspect inactive branches.
    const unsigned char white[]={255,255,255,255};
    glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);
    glGenTextures(1,&m_ModelFallbackTexture);glBindTexture(GL_TEXTURE_2D,m_ModelFallbackTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,white);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::PrepareLivingModel(int id, const ModularBuildings::Model& model)
{
    if(m_LivingGpu[id].vao) return;
    const auto uploadBegin=SubmissionClock::now();
    if(!m_LivingOpaqueProgram.id) {
        PrepareBuildingMaterials();
        // Two RGBA texels per part store the XY yaw and XYZ translation.
        const std::array<float,8> identity={{1.f,0.f,0.f,0.f,0.f,0.f,0.f,0.f}};
        glGenBuffers(1,&m_DoorMotionBuffer);
        glBindBuffer(GL_TEXTURE_BUFFER,m_DoorMotionBuffer);
        glBufferData(GL_TEXTURE_BUFFER,sizeof(identity),identity.data(),GL_STREAM_DRAW);
        glGenTextures(1,&m_DoorMotionTexture);
        glActiveTexture(GL_TEXTURE0+kDoorMotionTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_DoorMotionTexture);
        glTexBuffer(GL_TEXTURE_BUFFER,GL_RGBA32F,m_DoorMotionBuffer);
        glBindBuffer(GL_TEXTURE_BUFFER,0);
        glActiveTexture(GL_TEXTURE0);
        const auto initialize=[this](LivingProgram& program,const char* fragmentDefine) {
            program.id=CompileShaders("./Shaders/LivingBuilding.vs","./Shaders/LivingBuilding.fs",fragmentDefine);
            if(!program.id) throw std::runtime_error("Living building shader unavailable; restore Shaders/LivingBuilding.vs and .fs");
            const auto uniform=[&](const char* name) {return glGetUniformLocation(program.id,name);};
            glUniformBlockBinding(program.id,glGetUniformBlockIndex(program.id,"BuildingMaterials"),kBuildingMaterialBlockBinding);
            program.viewport=uniform("u_Viewport");
            program.origin=uniform("u_Origin");
            program.facing=uniform("u_Facing");
            program.pixelsPerMetre=uniform("u_PixelsPerMetre");
            program.rootDepth=uniform("u_RootDepth");
            program.sun=uniform("u_Sun");
            program.tint=uniform("u_Tint");
            program.room=uniform("u_Room");
            program.sunStrength=uniform("u_SunStrength");program.sunColor=uniform("u_SunColor");program.ambient=uniform("u_Ambient");program.life=uniform("u_SiteLife");
            program.hasGroundColor=uniform("u_HasGroundColor");
            program.hasSunShadow=uniform("u_HasSunShadow");program.lightFromLocal=uniform("u_LightFromLocal");
            program.shadowBias=uniform("u_ShadowBias");program.time=uniform("u_Time");
            program.surfaceEffects=uniform("u_SurfaceEffects");
            program.skipPartOpacity=uniform("u_SkipPartOpacity");
            program.useDoorMotion=uniform("u_UseDoorMotion");
            program.held=uniform("u_HandPose");
            program.wheelRoll=uniform("u_WheelRoll");
            program.pick=uniform("u_Pick");
            program.guard=uniform("u_Guard");
            program.joints=uniform("u_Joints[0]");
            glUseProgram(program.id);
            glUniform1i(uniform("u_RoomMap"),7);
            glUniform1i(uniform("u_BaseColor"),kBuildingAlbedoTextureUnit);
            glUniform1i(uniform("u_Surface"),kBuildingSurfaceTextureUnit);
            glUniform1i(uniform("u_ModelBaseColor"),kModelBaseColorTextureUnit);
            glUniform1i(uniform("u_GroundColor"),kBuildingGroundTextureUnit);
            glUniform1i(uniform("u_SunShadow"),kBuildingSunTextureUnit);
            glUniform1i(uniform("u_DoorMotion"),kDoorMotionTextureUnit);
            glUniform2f(uniform("u_ShadowTexel"),1.f/kBuildingSunSize,1.f/kBuildingSunSize);
            glUniform4fv(uniform("u_TextureMean"),9,m_BuildingTextureMeans.data());
        };
        initialize(m_LivingOpaqueProgram,"OPAQUE_LIVING_BUILDING");
        initialize(m_LivingCoverageProgram,nullptr);
        glUseProgram(m_LivingCoverageProgram.id);
        glUniform1i(glGetUniformLocation(m_LivingCoverageProgram.id,"u_PartOpacity"),kLivingPartTextureUnit);
        auto& shadow=m_BuildingShadowProgram;
        shadow.id=CompileShaders("./Shaders/BuildingShadow.vs","./Shaders/BuildingShadow.fs");
        if(!shadow.id)throw std::runtime_error("Building ground shadow shader unavailable");
        const auto uniform=[&](const char* name) {return glGetUniformLocation(shadow.id,name);};
        shadow.viewport=uniform("u_Viewport");shadow.origin=uniform("u_Origin");shadow.facing=uniform("u_Facing");
        shadow.pixelsPerMetre=uniform("u_PixelsPerMetre");shadow.sun=uniform("u_Sun");shadow.depth=uniform("u_GroundDepth");
        shadow.opacity=uniform("u_Opacity");shadow.skipPartOpacity=uniform("u_SkipPartOpacity");
        shadow.useDoorMotion=uniform("u_UseDoorMotion");
        glUseProgram(shadow.id);glUniform1i(uniform("u_PartOpacity"),kLivingPartTextureUnit);
        glUniform1i(uniform("u_DoorMotion"),kDoorMotionTextureUnit);
        auto& sun=m_BuildingSunProgram;
        sun.id=CompileShaders("./Shaders/BuildingSun.vs","./Shaders/BuildingSun.fs");
        if(!sun.id)throw std::runtime_error("Building surface shadow shader unavailable");
        sun.lightFromLocal=glGetUniformLocation(sun.id,"u_LightFromLocal");
        sun.skipPartOpacity=glGetUniformLocation(sun.id,"u_SkipPartOpacity");
        sun.useDoorMotion=glGetUniformLocation(sun.id,"u_UseDoorMotion");
        glUseProgram(sun.id);glUniform1i(glGetUniformLocation(sun.id,"u_PartOpacity"),kLivingPartTextureUnit);
        glUniform1i(glGetUniformLocation(sun.id,"u_DoorMotion"),kDoorMotionTextureUnit);
    }
    const bool hasModelTexture=std::any_of(model.materials.begin(),model.materials.end(),
        [](const ModularBuildings::Material& material){return material.textureLayer==9;});
    // The LFBM format caps the table at 256 materials. Its std140 array fits
    // within the minimum 16 KiB uniform block guaranteed by OpenGL 3.3.
    std::array<std::array<float,12>,256> materials={};
    for(size_t i=0;i<model.materials.size();++i) {
        const auto& material=model.materials[i];
        materials[i]={{material.roughness,material.metallic,material.normalStrength,material.textureScale,
            material.detailStrength,material.weathering,material.aoStrength,material.specularLevel,
            float(material.textureLayer),float(material.mappingMode),float(material.flags),
            material.name=="INFRASTRUCTURE_water"?1.f:0.f}};
    }
    LivingGpuModel gpu;
    struct GpuVertex {ModularBuildings::Vertex vertex;GLuint attributes;};
    static_assert(sizeof(GpuVertex)==56,"Building vertex layout");
    size_t drawableVertices=0,drawableCorners=0;
    for(size_t part=0;part<model.parts.size();++part) {
        const auto& range=model.parts[part];
        if(range.collisionOnly || !range.count) continue;
        const size_t end=part+1<model.parts.size()?model.FirstVertex(model.parts[part+1]):model.vertices.size();
        drawableVertices+=end-model.FirstVertex(range);
        drawableCorners+=range.count;
    }
    // Triangle soup can cost less as a direct stream than a second buffer of indices.
    const bool direct=drawableCorners*sizeof(GpuVertex)<=drawableVertices*sizeof(GpuVertex)+drawableCorners*sizeof(GLuint);
    std::vector<GpuVertex> vertices;
    vertices.reserve(direct?drawableCorners:drawableVertices);
    std::vector<GLuint> indices;
    if(!direct) indices.reserve(drawableCorners);
    const auto* door=id<ModularBuildings::ModelCount?BuildingDoors::Get(id):nullptr;
    for(unsigned part=0;part<model.parts.size();part++) {
        const auto& range=model.parts[part];
        if(range.collisionOnly || !range.count) continue;
        if(range.interiorOnly) ++gpu.interiorParts;
        else {
            const GLint first=GLint(direct?vertices.size():indices.size());
            const bool adjacent=!gpu.exteriorFirsts.empty() &&
                gpu.exteriorFirsts.back()+gpu.exteriorCounts.back()==first;
            if(adjacent) gpu.exteriorCounts.back()+=range.count;
            else {
                gpu.exteriorCounts.push_back(GLsizei(range.count));
                gpu.exteriorFirsts.push_back(first);
                if(!direct) gpu.exteriorOffsets.push_back(reinterpret_cast<const void*>(size_t(first)*sizeof(GLuint)));
            }
            gpu.exteriorIndices+=range.count;
        }
        // LFBM permits at most 20,000 parts and 256 materials. The two shadow
        // programs need only the door and transmissive flags, not the material table.
        const bool movingPart=door && part<door->partLeaf.size() && door->partLeaf[part]>=0;
        const GLuint attributes=part | (range.material<<16) | (movingPart?1u<<24:0u) |
            ((model.materials[range.material].flags&1u)<<25);
        const unsigned first=model.FirstVertex(range);
        const size_t end=part+1<model.parts.size()?model.FirstVertex(model.parts[part+1]):model.vertices.size();
        const GLuint base=GLuint(vertices.size());
        const size_t count=direct?range.count:end-first;
        for(size_t i=0;i<count;++i) {
            const auto& vertex=model.vertices[first+(direct?model.LocalIndex(range,range.first+unsigned(i)):i)];
            vertices.push_back({vertex,attributes});
            if(vertex.a!=1.f) {
                gpu.opaque=false;
                if(!range.interiorOnly) gpu.exteriorOpaque=false;
            }
        }
        if(!direct) {
            for(unsigned i=range.first;i<range.first+range.count;++i)
                indices.push_back(base+model.LocalIndex(range,i));
        }
    }
    if(hasModelTexture) {
        // The image is an explicit sibling of the LFBM, so the same asset
        // lookup root that selected the mesh also selects its own texture.
        if(model.source.size()<5 || model.source.substr(model.source.size()-5)!=".lfbm")
            throw std::runtime_error("Model-specific building texture has no LFBM source");
        const auto path=model.source.substr(0,model.source.size()-5)+".basecolor.png";
        const std::wstring wide=ModularBuildings::NativeModelPath(path);
        struct ImageRuntime {
            ULONG_PTR token=0;
            ImageRuntime() {Gdiplus::GdiplusStartupInput input;
                if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)
                    throw std::runtime_error("Building model image decoder unavailable");}
            ~ImageRuntime() {if(token)Gdiplus::GdiplusShutdown(token);}
        } runtime;
        Gdiplus::Bitmap bitmap(wide.c_str());
        const auto width=bitmap.GetWidth(),height=bitmap.GetHeight();
        if(bitmap.GetLastStatus()!=Gdiplus::Ok || !width || !height || width>8192 || height>8192)
            throw std::runtime_error("Model-specific building texture missing or invalid: "+path);
        // GDI+ exposes 32bpp ARGB as little-endian BGRA. Upload that layout
        // directly. Only non-contiguous scanlines need a temporary copy.
        std::vector<unsigned char> packed;
        Gdiplus::BitmapData data={};Gdiplus::Rect rect(0,0,INT(width),INT(height));
        if(bitmap.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok)
            throw std::runtime_error("Model-specific building texture decode failed: "+path);
        const size_t rowBytes=size_t(width)*4;
        const void* pixels=data.Scan0;
        if(data.Stride!=INT(rowBytes)) {
            packed.resize(rowBytes*height);
            for(UINT y=0;y<height;++y)
                std::memcpy(packed.data()+size_t(y)*rowBytes,
                    static_cast<const unsigned char*>(data.Scan0)+ptrdiff_t(y)*data.Stride,rowBytes);
            pixels=packed.data();
        }
        glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);
        glGenTextures(1,&gpu.basecolor);glBindTexture(GL_TEXTURE_2D,gpu.basecolor);
        glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,GLsizei(width),GLsizei(height),0,GL_BGRA,GL_UNSIGNED_BYTE,pixels);
        bitmap.UnlockBits(&data);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glGenerateMipmap(GL_TEXTURE_2D);
        glActiveTexture(GL_TEXTURE0);
    }
    glGenBuffers(1,&gpu.materialBuffer);
    glBindBuffer(GL_UNIFORM_BUFFER,gpu.materialBuffer);
    glBufferData(GL_UNIFORM_BUFFER,sizeof(materials),materials.data(),GL_STATIC_DRAW);
    glGenVertexArrays(1,&gpu.vao);glGenBuffers(1,&gpu.vbo);
    glBindVertexArray(gpu.vao);glBindBuffer(GL_ARRAY_BUFFER,gpu.vbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(GpuVertex),vertices.data(),GL_STATIC_DRAW);
    if(!direct) {
        glGenBuffers(1,&gpu.ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gpu.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(GLuint),indices.data(),GL_STATIC_DRAW);
    }
    const int components[]={3,3,4,1,2,1};const size_t offsets[]={0,12,24,52,40,48};
    for(int a=0;a<6;a++) {
        glEnableVertexAttribArray(a);
        if(a==3) glVertexAttribIPointer(a,1,GL_UNSIGNED_INT,sizeof(GpuVertex),reinterpret_cast<void*>(offsets[a]));
        else glVertexAttribPointer(a,components[a],GL_FLOAT,GL_FALSE,sizeof(GpuVertex),reinterpret_cast<void*>(offsets[a]));
    }
    gpu.indices=GLsizei(drawableCorners);
    m_LivingGpu[id]=std::move(gpu);
    m_LivingStats.meshMs+=SubmissionMilliseconds(uploadBegin,SubmissionClock::now());
}

void Renderer::DrawLivingMesh(const LivingGpuModel& mesh,bool exterior)
{
    glBindVertexArray(mesh.vao);
    if(exterior) {
        if(mesh.exteriorCounts.empty()) return;
        if(mesh.ebo) glMultiDrawElements(GL_TRIANGLES,mesh.exteriorCounts.data(),GL_UNSIGNED_INT,
            mesh.exteriorOffsets.data(),GLsizei(mesh.exteriorCounts.size()));
        else glMultiDrawArrays(GL_TRIANGLES,mesh.exteriorFirsts.data(),mesh.exteriorCounts.data(),GLsizei(mesh.exteriorCounts.size()));
        ++m_DrawCallsThisFrame;
        m_TriangleInstancesThisFrame+=mesh.exteriorIndices/3;
    } else {
        if(mesh.ebo) glDrawElements(GL_TRIANGLES,mesh.indices,GL_UNSIGNED_INT,nullptr);
        else glDrawArrays(GL_TRIANGLES,0,mesh.indices);
        ++m_DrawCallsThisFrame;
        m_TriangleInstancesThisFrame+=mesh.indices/3;
    }
}

const Renderer::BuildingSunShadow* Renderer::PrepareBuildingSunShadow(int id,const ModularBuildings::Model& model,
    int facingX,int facingY,bool exterior,bool usePartOpacity,float doorProgress,const ModularBuildings::Bounds& bounds)
{
    if(!m_BuildingSunShadowsEnabled || m_WorldSunStrength<=.01f || m_WorldSun.z<=.05f)return nullptr;
    // This cache is bounded independently of the number of authored parts.
    // Small sun steps avoid rerasterizing static geometry on every clock tick.
    const std::array<int,3> sun={{int(std::lround(m_WorldSun.x*512.f)),
        int(std::lround(m_WorldSun.y*512.f)),int(std::lround(m_WorldSun.z*512.f))}};
    std::uint64_t mask=1469598103934665603ull;
    unsigned casterTriangles=0;
    for(size_t i=0;i<model.parts.size();++i) {
        const auto& part=model.parts[i];const auto& material=model.materials[part.material];
        const bool caster=part.count && !part.collisionOnly && !(exterior && part.interiorOnly) && !(material.flags&1u) && model.Corner(part,part.first).a>=.5f &&
            (!usePartOpacity || m_LivingOpacity[i]>=.5f);
        mask=(mask^std::uint64_t(caster))*1099511628211ull;
        if(caster)casterTriangles+=part.count/3;
    }
    ++m_BuildingShadowClock;
    for(auto& entry:m_BuildingShadowCache)if(entry.model==id && entry.facingX==facingX &&
        entry.facingY==facingY && entry.sun==sun && entry.casterMask==mask && entry.doorProgress==doorProgress) {
        entry.lastUsed=m_BuildingShadowClock;++m_BuildingLightingStats.shadowCacheHits;return &entry;
    }
    auto& entry=*std::min_element(m_BuildingShadowCache.begin(),m_BuildingShadowCache.end(),
        [](const BuildingSunShadow& a,const BuildingSunShadow& b){return a.lastUsed<b.lastUsed;});
    const auto direction=ModularBuildings::InverseRotate(CameraProjection::Unit(
        {float(sun[0]),float(sun[1]),float(sun[2])}),facingX,facingY);
    const auto light=CameraProjection::LightFrame(direction);
    const auto lo=bounds.minimum,hi=bounds.maximum;
    const CameraProjection::Point center={(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f};
    const CameraProjection::Point half={(hi.x-lo.x)*.5f,(hi.y-lo.y)*.5f,(hi.z-lo.z)*.5f};
    const auto extent=[&](CameraProjection::Point axis) {
        return std::abs(axis.x)*half.x+std::abs(axis.y)*half.y+std::abs(axis.z)*half.z+.4f;
    };
    const float depth=extent(light.eye);
    entry.lightFromLocal=CameraProjection::ClipMatrix(light,center,extent(light.right),extent(light.up),depth);
    entry.bias=.018f/(2.f*depth);
    GLint oldDraw=0,oldRead=0,viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&oldDraw);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&oldRead);
    glGetIntegerv(GL_VIEWPORT,viewport);
    glActiveTexture(GL_TEXTURE0+kBuildingSunTextureUnit);
    if(!entry.texture) {
        glGenTextures(1,&entry.texture);glBindTexture(GL_TEXTURE_2D,entry.texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,kBuildingSunSize,kBuildingSunSize,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
        const float border[]={1,1,1,1};glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
    }
    if(!m_BuildingSunFramebuffer)glGenFramebuffers(1,&m_BuildingSunFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER,m_BuildingSunFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,entry.texture,0);
    glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Building surface shadow framebuffer incomplete");
    glViewport(0,0,kBuildingSunSize,kBuildingSunSize);glDepthMask(GL_TRUE);glClearDepth(1);glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
    glUseProgram(m_BuildingSunProgram.id);
    glUniformMatrix4fv(m_BuildingSunProgram.lightFromLocal,1,GL_FALSE,entry.lightFromLocal.data());
    glUniform1i(m_BuildingSunProgram.skipPartOpacity,!usePartOpacity);
    glUniform1i(m_BuildingSunProgram.useDoorMotion,doorProgress>0.f);
    glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.f,2.f);
    DrawLivingMesh(m_LivingGpu[id],exterior);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,oldDraw);glBindFramebuffer(GL_READ_FRAMEBUFFER,oldRead);
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    entry.model=id;entry.facingX=facingX;entry.facingY=facingY;entry.sun=sun;entry.casterMask=mask;entry.lastUsed=m_BuildingShadowClock;
    entry.doorProgress=doorProgress;
    ++m_BuildingLightingStats.shadowMapsRendered;m_BuildingLightingStats.shadowCasterTriangles+=casterTriangles;
    return &entry;
}

bool Renderer::DrawLivingModel(int id,float sx,float sy,int facingX,int facingY,
    CameraProjection::Point player,ModularBuildings::Visibility visibility,unsigned pick)
{
    return id>=0 && id<ModularBuildings::ModelCount && DrawMeshAt(id,sx,sy,facingX,facingY,player,visibility,0,pick);
}

// The two channels hold local furniture contact and the spill from surviving
// desk lamps. Bake once per room, independent of the number of pixels on screen.
void Renderer::SetRoomMarks(unsigned seed,int key,int model,const std::vector<RoomMark>& marks)
{
    const auto roomBegin=SubmissionClock::now();
    m_RoomActive=!marks.empty();
    if(!m_RoomActive) return;
    m_RoomKey=key;m_RoomSeed=seed;m_RoomModel=model;
    constexpr int side=512;
    std::vector<unsigned char> data(side*side*4);
    // Compose shadows as minimum squared edge distance. Falloff decreases
    // monotonically, so only one reciprocal per pixel is needed after merging.
    std::vector<float> nearest(side*side,256.f);
    m_RoomExtent=8;
    for(const auto& m:marks)
        m_RoomExtent=(std::max)(m_RoomExtent,(std::max)(std::abs(m.x),std::abs(m.y))+4.f);
    const float scale=side/(2*m_RoomExtent);
    for(const auto& m:marks) {
        const float cx=side*.5f+m.x*scale,cy=side*.5f+m.y*scale;
        const int span=int((m.light>0?3.7f:2.2f)*scale)+1;
        const int left=(std::max)(0,int(cx)-span),right=(std::min)(side,int(cx)+span+1);
        float offsets[side],edges[side],weave[side];
        const bool rug=m.textile && m.floorZ>=0.f && m.floorZ<25.f;
        const bool entryMat=m.textile==3;
        for(int x=left;x<right;++x) {
            offsets[x]=(x+.5f-cx)/scale;
            const float edge=(std::max)(0.f,std::abs(offsets[x])-m.w*.87f);
            edges[x]=edge*edge;
            if(rug) weave[x]=std::abs(std::fmod(std::abs(offsets[x]),.52f)-.26f);
        }
        for(int y=(std::max)(0,int(cy)-span);y<(std::min)(side,int(cy)+span+1);++y) {
            const float dy=(y+.5f-cy)/scale;
            const float ay=(std::max)(0.f,std::abs(dy)-m.d*.87f);
            float* row=nearest.data()+y*side;
            for(int x=left;x<right;++x)
                row[x]=(std::min)(row[x],edges[x]+ay*ay);
            const float vOffset=std::abs(dy+(entryMat?.43f:.34f));
            const bool rugRow=rug && vOffset<(entryMat?.38f:.96f);
            if(!m.light && !rugRow) continue;
            const float weaveY=rugRow?std::abs(std::fmod(vOffset,.52f)-.26f):0.f;
            for(int x=left;x<right;++x) {
                const float dx=offsets[x];
                auto* v=&data[(y*side+x)*4];
                const float light=m.light*(std::max)(0.f,1.f-(dx*dx+dy*dy)/12.f);
                v[1]=(std::max)(v[1],static_cast<unsigned char>(255*light*light*light));
                // Woven mats are floor finishes, never pickable geometry.
                if(rugRow) {
                    const float u=std::abs(dx);
                    const float edge=(std::min)((entryMat?.78f:1.35f)-u,(entryMat?.38f:.96f)-vOffset);
                    if(edge>0.f) {
                        const float diamond=weave[x]+weaveY;
                        const bool stripe=edge<.045f || (edge>.11f && edge<.16f) ||
                            (!entryMat && edge>.24f && std::abs(diamond-.185f)<.03f);
                        const int dye=stripe?4:1+int((seed+unsigned(key)+m.textile)%3);
                        v[2]=static_cast<unsigned char>(dye*60);
                        v[3]=static_cast<unsigned char>(m.floorZ*10.f+.5f);
                    }
                }
            }
        }
    }
    for(int i=0;i<side*side;++i) if(nearest[i]<20.f)
        data[i*4]=static_cast<unsigned char>(255*(1.f/(1+13*nearest[i])));
    if(!m_RoomMap) glGenTextures(1,&m_RoomMap);
    glActiveTexture(GL_TEXTURE7);
    GLint old=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&old);
    glBindTexture(GL_TEXTURE_2D,m_RoomMap);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,side,side,0,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D,old);glActiveTexture(GL_TEXTURE0);
    m_LivingStats.marksMs=SubmissionMilliseconds(roomBegin,SubmissionClock::now());
}

void Renderer::DrawTransit(float x,float y,float dx,float dy,bool occupied,int signal,float wheelAngle,float steering,unsigned pick)
{
    const int model=!occupied?SupplyMesh::Car:signal>0?SupplyMesh::CarLeft:
        signal<0?SupplyMesh::CarRight:SupplyMesh::CarActive;
    DrawMeshAt(ModularBuildings::ModelCount+model,
        x,y,0,-1,{0,0,0},{},0.f,pick,nullptr,dx,dy,wheelAngle,steering);
}

void Renderer::DrawStreetFixture(int item,float x,float ground,CameraProjection::Point viewer)
{
    if(item>=SupplyMesh::StreetLamp && item<SupplyMesh::AssetCount)
        DrawMeshAt(ModularBuildings::ModelCount+item,x,ground,0,-1,viewer,{},0.f,0);
}

void Renderer::DrawSupply(int item,float x,float ground,float elevation,unsigned pick)
{
    if(item>=0 && item<SupplyMesh::AssetCount)
        DrawMeshAt(ModularBuildings::ModelCount+item,x,ground,0,-1,{0,0,0},{},elevation,pick);
}

void Renderer::DrawGuard(float x,float ground,float elevation,bool patrol,const GuardMesh::Pose& pose,unsigned pick,bool survey)
{
    static_assert(GuardMesh::Count==10,"Update LivingBuilding.vs joint count");
    const int model=ModularBuildings::ModelCount+SupplyMesh::AssetCount+(survey?2:int(patrol));
    DrawMeshAt(model,x,ground,0,-1,{0,0,0},{},elevation,pick,&pose);
}

bool Renderer::DrawMeshAt(int id,float sx,float sy,int facingX,int facingY,
    CameraProjection::Point player,ModularBuildings::Visibility visibility,float elevation,unsigned pick,const GuardMesh::Pose* pose,float vehicleX,float vehicleY,float wheelAngle,float steering)
{
    if(std::abs(facingX)+std::abs(facingY)!=1) return false;
    const bool supply=id>=ModularBuildings::ModelCount;
    const auto* model=pose?&GuardMesh::asset(id-ModularBuildings::ModelCount-SupplyMesh::AssetCount):
        supply?&SupplyMesh::asset(id-ModularBuildings::ModelCount):ModularBuildings::Get(id);
    if(!model) return false;

    const auto* door=visibility.doorProgress>0.f?BuildingDoors::Get(id):nullptr;
    const bool useDoorMotion=door && !door->leaves.empty();
    const float doorProgress=useDoorMotion?visibility.doorProgress:0.f;
    auto drawBounds=model->bounds;
    if(useDoorMotion) {
        for(const auto& leaf:door->leaves) {
            const auto motion=BuildingDoors::LeafTransform(*door,leaf,doorProgress);
            const auto bounds=DoorPosedBounds(leaf.bounds,motion);
            drawBounds.Add(bounds.minimum);
            drawBounds.Add(bounds.maximum);
        }
    }

    const float width=ViewWidth(),height=ViewHeight();
    const float px=m_ObjectPivotX*width*.5f,py=m_ObjectPivotY*height*.5f;
    const float originX=px+(sx-px)*m_ObjectScale,originY=py+(sy+WorldContent::ProjectedHeight(elevation)-py)*m_ObjectScale;
    const float pixelsPerMetre=WorldContent::kPixelsPerMetre*m_ObjectScale;
    static const auto frame=CameraProjection::Fixed35();
    const auto& lo=drawBounds.minimum;
    const auto& hi=drawBounds.maximum;
    const auto center=ModularBuildings::Rotate({(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f},facingX,facingY);
    const bool castsShadow=!visibility.cutaway && !supply && m_WorldShadows && m_WorldSunStrength>.01f && m_WorldSun.z>.05f;
    const float xyHalf=(hi.x-lo.x+hi.y-lo.y)*.5f,zHalf=(hi.z-lo.z)*.5f;
    const float bodyX=CameraProjection::Dot(center,frame.right);
    const float bodyY=CameraProjection::Dot(center,frame.up);
    const float halfX=frame.right.x*xyHalf,halfY=frame.up.x*xyHalf;
    const float scale=std::abs(pixelsPerMetre);
    const auto overlaps=[&](float x,float y,float rx,float ry) {
        return std::abs(originX+x*pixelsPerMetre)<=width*.5f+rx*scale+1.f &&
            std::abs(originY+y*pixelsPerMetre)<=height*.5f+ry*scale+1.f;
    };
    const bool bodyVisible=overlaps(bodyX,bodyY,halfX,halfY+frame.up.z*zHalf);
    bool shadowVisible=false;
    if(castsShadow) {
        // BuildingShadow.vs projects each posed corner onto z=0 along the sun.
        // The same signed slopes translate its centre and expand its half extents.
        const float slopeX=(frame.right.x*m_WorldSun.x+frame.right.y*m_WorldSun.y)/m_WorldSun.z;
        const float slopeY=(frame.up.x*m_WorldSun.x+frame.up.y*m_WorldSun.y)/m_WorldSun.z;
        shadowVisible=overlaps(bodyX-slopeX*center.z,bodyY-(frame.up.z+slopeY)*center.z,
            halfX+std::abs(slopeX)*zHalf,halfY+std::abs(slopeY)*zHalf);
    }
    if(!bodyVisible && !shadowVisible) {
        // The world already narrows this list to nearby parcels. Prepare their
        // buffers during the hidden first frame so the viewport edge does not
        // move the first upload into gameplay.
        if(m_WarmNearbyModels && !m_LivingGpu[id].vao) {
            GLint previousVao=0;
            if(m_VertexArrayState==VertexArrayState::Preserve) glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
            PrepareLivingModel(id,*model);
            glBindVertexArray(previousVao);
        }
        return true;
    }

    FlushBatch();
    GLint previousVao=0;
    if(m_VertexArrayState==VertexArrayState::Preserve) glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
    PrepareLivingModel(id,*model);
    const auto& gpu=m_LivingGpu[id];
    const auto eye=ModularBuildings::InverseRotate(frame.eye,facingX,facingY);
    m_BuildingSightlines.clear();
    auto addSightline=[&](CameraProjection::Point p) {
        p=ModularBuildings::InverseRotate(p,facingX,facingY);
        if(ModularBuildings::Occludes(drawBounds,p,eye) ||
           ModularBuildings::Occludes(drawBounds,{p.x,p.y,p.z-.65f},eye)) m_BuildingSightlines.push_back(p);
    };
    const int fixtureId=id-ModularBuildings::ModelCount;
    const bool tallFixture=fixtureId==SupplyMesh::Garden || fixtureId==SupplyMesh::StreetLamp;
    if(!supply || tallFixture) {
        addSightline(player);
        for(const auto& offset:m_ActorSightlines) addSightline({player.x+offset.x,player.y+offset.y,player.z+offset.z});
    }
    const bool exterior=gpu.interiorParts && visibility.activeFloor<0;
    const bool hasVisibilityFilter=visibility.activeFloor>=0 || visibility.hideRoof || visibility.hiddenRoles!=0;
    bool usePartOpacity=tallFixture && !m_BuildingSightlines.empty();
    if(usePartOpacity) {
        m_LivingOpacity.assign(model->parts.size(),.26f);
        m_LivingStats.fadedParts+=unsigned(model->parts.size());
    }
    m_LivingStats.parts+=unsigned(model->parts.size());
    if(useDoorMotion) m_DoorMotion.resize(model->parts.size());
    if(!supply && (!m_BuildingSightlines.empty() || hasVisibilityFilter || useDoorMotion)) {
        m_LivingOpacity.clear();
        m_LivingOpacity.reserve(model->parts.size());
        for(size_t i=0;i<model->parts.size();++i) {
            const auto& part=model->parts[i];
            // Collision-only ranges were never uploaded to the GPU. They must
            // not force the coverage shader or participate in player fading.
            if(part.collisionOnly) {
                m_LivingOpacity.push_back(0.f);
                if(useDoorMotion)m_DoorMotion[i]={{1.f,0.f,0.f,0.f,0.f,0.f,0.f,0.f}};
                continue;
            }
            ModularBuildings::Bounds posed;
            const bool moves=useDoorMotion && i<door->partLeaf.size() && door->partLeaf[i]>=0;
            if(moves) {
                const auto motion=BuildingDoors::PartTransform(id,i,doorProgress);
                m_DoorMotion[i]={{motion.cosine,motion.sine,motion.offset.x,motion.offset.y,
                    motion.offset.z,0.f,0.f,0.f}};
                posed=DoorPosedBounds(part.bounds,motion);
            }
            float alpha=ModularBuildings::PartVisible(part,visibility)?1.f:0.f;
            for(const auto& actor:m_BuildingSightlines) {
                if(alpha<1.f || (visibility.cutaway && part.role==ModularBuildings::Floor)) break;
                alpha=ModularBuildings::PartOpacity(part,visibility,actor,eye,moves?&posed:nullptr);
            }
            m_LivingOpacity.push_back(alpha);
            if(alpha==0.f) ++m_LivingStats.hiddenParts;
            else if(alpha<1.f) ++m_LivingStats.fadedParts;
            usePartOpacity=usePartOpacity || (alpha<1.f && !(exterior && part.interiorOnly));
        }
    } else if(exterior) m_LivingStats.hiddenParts+=gpu.interiorParts;
    if(useDoorMotion) {
        glBindBuffer(GL_TEXTURE_BUFFER,m_DoorMotionBuffer);
        glBufferData(GL_TEXTURE_BUFFER,m_DoorMotion.size()*sizeof(m_DoorMotion.front()),m_DoorMotion.data(),GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0+kDoorMotionTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_DoorMotionTexture);
    }
    const auto& program=(exterior?gpu.exteriorOpaque:gpu.opaque) && !usePartOpacity?m_LivingOpaqueProgram:m_LivingCoverageProgram;
    if(usePartOpacity) {
        const bool initialize=m_LivingPartTexture==0;
        if(initialize) {
            glGenBuffers(1,&m_LivingPartBuffer);
            glGenTextures(1,&m_LivingPartTexture);
        }
        glBindBuffer(GL_TEXTURE_BUFFER,m_LivingPartBuffer);
        glBufferData(GL_TEXTURE_BUFFER,m_LivingOpacity.size()*sizeof(float),m_LivingOpacity.data(),GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0+kLivingPartTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_LivingPartTexture);
        if(initialize) glTexBuffer(GL_TEXTURE_BUFFER,GL_R32F,m_LivingPartBuffer);
    }
    const auto* sunShadow=bodyVisible && !supply?PrepareBuildingSunShadow(id,*model,facingX,facingY,exterior,usePartOpacity,doorProgress,drawBounds):nullptr;
    if(m_VertexArrayState==VertexArrayState::Preserve) glBindFramebuffer(GL_FRAMEBUFFER,m_SceneFrameBuffer);
    if(shadowVisible) {
        const auto& shadow=m_BuildingShadowProgram;
        glUseProgram(shadow.id);glUniform2f(shadow.viewport,width,height);glUniform2f(shadow.origin,originX,originY);
        glUniform2f(shadow.facing,float(facingX),float(facingY));glUniform1f(shadow.pixelsPerMetre,pixelsPerMetre);
        glUniform3f(shadow.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
        const float groundDepth=-frame.eye.y/frame.up.y;
        // The ground depth expression depends only on the common camera/zoom,
        // never the caster root. Overlapping triangles therefore blend once.
        const float depthBase=groundDepth*(1.f-1.f/m_ObjectScale)*py/WorldContent::kPixelsPerMetre;
        glUniform2f(shadow.depth,depthBase/500.f+.500001f,groundDepth/(pixelsPerMetre*500.f));
        glUniform1f(shadow.opacity,.32f*m_WorldSunStrength);glUniform1i(shadow.skipPartOpacity,!usePartOpacity);
        glUniform1i(shadow.useDoorMotion,useDoorMotion);
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        DrawLivingMesh(gpu,exterior);
    }
    if(bodyVisible) {
        glUseProgram(program.id);
        if(program.skipPartOpacity>=0) glUniform1i(program.skipPartOpacity,!usePartOpacity);
        glUniform1i(program.useDoorMotion,useDoorMotion);
        if(vehicleX!=0.f || vehicleY!=0.f)
            glUniform4f(program.wheelRoll,cosf(wheelAngle),sinf(wheelAngle),cosf(steering),sinf(steering));
        else glUniform4f(program.wheelRoll,0.f,0.f,1.f,0.f);
        if(m_DrawingHand) glUniform3f(program.held,1.f,cosf(m_HandTilt),sinf(m_HandTilt));
        else glUniform3f(program.held,0.f,1.f,0.f);
        glUniform1i(program.pick,supply?int(pick):-int(pick));
        glUniform1i(program.guard,pose!=nullptr);
        if(pose) glUniformMatrix4fv(program.joints,GuardMesh::Count,GL_FALSE,pose->matrix.data());
        glUniform2f(program.viewport,width,height);
        glUniform2f(program.origin,originX,originY);
        if(m_DrawingHand) {
            const float angle=m_HandYaw;
            glUniform2f(program.facing,sinf(angle),-cosf(angle));
        } else if(vehicleX!=0.f || vehicleY!=0.f) glUniform2f(program.facing,vehicleX,vehicleY);
        else glUniform2f(program.facing,float(facingX),float(facingY));
        glUniform1f(program.pixelsPerMetre,pixelsPerMetre);
        // Every ground origin uses one camera and elevation. Convert its projected
        // Y back to ground depth, preserving the same basis across separate meshes.
        glUniform1f(program.rootDepth,-frame.eye.y/frame.up.y*sy/WorldContent::kPixelsPerMetre-frame.eye.z*elevation);
        glUniform3f(program.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
        // The PBR pass already receives linear sun and sky radiance. The sprite
        // tint also contains daylight attenuation and would apply it a second time.
        glUniform3f(program.tint,1.f,1.f,1.f);
        const bool room=m_RoomActive && !supply && visibility.activeFloor>=0 && id==m_RoomModel;
        GLint oldRoomTexture=0;
        if(room) {
            glActiveTexture(GL_TEXTURE7);glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldRoomTexture);
            glBindTexture(GL_TEXTURE_2D,m_RoomMap);
        }
        const int assetId=id-ModularBuildings::ModelCount;
        float finish=0.f;
        if(!pose && assetId>=SupplyMesh::Bed) {
            finish=1.f;
            if(assetId<SupplyMesh::Scatter && SupplyMesh::lamp(assetId)>0.f) {
                const int kind=SupplyMesh::Bed+(assetId-SupplyMesh::Bed)%SupplyMesh::StyleSize;
                finish=kind==SupplyMesh::SideTable?2.f:kind==SupplyMesh::ReadingTable?3.f:4.f;
            }
        }
        if(assetId==SupplyMesh::CarLeft || assetId==SupplyMesh::CarRight) finish=5.f;
        if(!pose && assetId>=SupplyMesh::StreetLamp && assetId<SupplyMesh::BayX)
            finish=assetId==SupplyMesh::StreetLamp?6.f:7.f;
        const float roomFactor=room?.5f/m_RoomExtent:(supply && m_RoomActive && !pose?-1.f:0.f);
        // Switching the indicator mesh must not animate the body's wear mask.
        const float surfaceId=finish==5.f?float(SupplyMesh::CarActive):finish*assetId;
        glUniform3f(program.room,roomFactor,finish,float(m_RoomSeed%113u)+surfaceId*.73f);
        glUniform1f(program.sunStrength,m_WorldSunStrength);
        glUniform3f(program.sunColor,m_WaterSunColor.x,m_WaterSunColor.y,m_WaterSunColor.z);
        glUniform3f(program.ambient,m_WaterAmbient.x,m_WaterAmbient.y,m_WaterAmbient.z);
        if(program.life>=0) glUniform3f(program.life,supply?0.f:m_SiteWear,supply?0.f:m_Occupied,supply?0.f:m_Powered);
        glUniform1i(program.hasGroundColor,m_BuildingGroundReady);
        glUniform1i(program.hasSunShadow,sunShadow!=nullptr);
        if(sunShadow) {
            glUniformMatrix4fv(program.lightFromLocal,1,GL_FALSE,sunShadow->lightFromLocal.data());
            glUniform1f(program.shadowBias,sunShadow->bias);
        }
        glUniform1f(program.time,m_CurrentFrameSeconds);glUniform1i(program.surfaceEffects,m_BuildingSurfaceEffects);
        glActiveTexture(GL_TEXTURE0+kBuildingSunTextureUnit);glBindTexture(GL_TEXTURE_2D,sunShadow?sunShadow->texture:0);
        glActiveTexture(GL_TEXTURE0+kBuildingAlbedoTextureUnit);glBindTexture(GL_TEXTURE_2D_ARRAY,m_BuildingAlbedoTexture);
        glActiveTexture(GL_TEXTURE0+kBuildingSurfaceTextureUnit);glBindTexture(GL_TEXTURE_2D_ARRAY,m_BuildingSurfaceTexture);
        glActiveTexture(GL_TEXTURE0+kBuildingGroundTextureUnit);glBindTexture(GL_TEXTURE_2D,m_BuildingGroundReady?m_WorldBackground->ColorTexture():0);
        glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);glBindTexture(GL_TEXTURE_2D,gpu.basecolor?gpu.basecolor:m_ModelFallbackTexture);
        if(m_VertexArrayState==VertexArrayState::Preserve) glBindFramebuffer(GL_FRAMEBUFFER,m_SceneFrameBuffer);
        // Living meshes share frame depth, including their distinct world origins.
        // Existing photo sprites still use their original diagonal painter order.
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
        glBindBufferBase(GL_UNIFORM_BUFFER,kBuildingMaterialBlockBinding,gpu.materialBuffer);
        DrawLivingMesh(gpu,exterior);
        if(room) {
            glActiveTexture(GL_TEXTURE7);glBindTexture(GL_TEXTURE_2D,oldRoomTexture);
        }
        ++m_LivingStats.models;
        m_LivingStats.triangles+=(exterior?gpu.exteriorIndices:gpu.indices)/3;
    }
    glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(previousVao);glBindBuffer(GL_ARRAY_BUFFER,0);glActiveTexture(GL_TEXTURE0);
    return true;
}

void Renderer::SubmitTriangle(float ax, float ay, float bx, float by, float cx, float cy,
    float r, float g, float b, float a,
    float ua,float va,float ub,float vb,float uc,float vc,float layer)
{
    if(m_ObjectScale!=1.f)
    {
        ax=m_ObjectPivotX+(ax-m_ObjectPivotX)*m_ObjectScale;
        ay=m_ObjectPivotY+(ay-m_ObjectPivotY)*m_ObjectScale;
        bx=m_ObjectPivotX+(bx-m_ObjectPivotX)*m_ObjectScale;
        by=m_ObjectPivotY+(by-m_ObjectPivotY)*m_ObjectScale;
        cx=m_ObjectPivotX+(cx-m_ObjectPivotX)*m_ObjectScale;
        cy=m_ObjectPivotY+(cy-m_ObjectPivotY)*m_ObjectScale;
    }
    if(layer!=4096) {r*=m_WorldTint.x;g*=m_WorldTint.y;b*=m_WorldTint.z;}
    // Solid shapes sample nothing. Only animated sprites and their shadows read the frame blend.
    if(layer>=0.f) {
        if((layer>=1024 && layer<1024+kPlayerLayerCount) || (layer>=3072 && layer<3072+kPlayerLayerCount))
            m_BatchUsesPlayerFrames=true;
        else m_BatchUsesSceneTextures=true;
    }
	m_Instances.push_back({ ax, ay, bx, by, cx, cy, ua,va,ub,vb,uc,vc,r,g,b,a,layer });
	++m_TriangleInstancesThisFrame;

	if (m_Instances.size() >= 32768)
	{
		FlushBatch();
	}
}

const std::vector<float>& Renderer::CircleMesh(int segments)
{
	const auto existing = m_CircleMeshCache.find(segments);

	if (existing != m_CircleMeshCache.end())
	{
		++m_MeshCacheMemoryHits;
		return existing->second;
	}

	std::vector<float> points;
	points.reserve(static_cast<std::size_t>(segments) * 2);

	for (int index = 0; index < segments; ++index)
	{
		const float angle = 6.28318530718f * index / segments;
		points.push_back(cosf(angle));
		points.push_back(sinf(angle));
	}

	return m_CircleMeshCache.emplace(segments, std::move(points)).first->second;
}

void Renderer::FlushBatch()
{
	if (m_Instances.empty()) return;

	auto* const profile = m_SubmissionProfile;
	const bool profiling = profile != nullptr;
	const auto batchStart = SubmissionStamp(profiling);
	++m_SceneBatchFlushesThisFrame;

	glUseProgram(m_SolidShader);
    glUniform1ui(m_BatchPickLocation,m_BatchPick);
    if(m_BatchUsesSceneTextures) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_ARRAY,m_SpriteTextureArray);
        glUniform2f(m_SceneUniforms.terrainCamera,m_TerrainCameraX,m_TerrainCameraY);
        glUniform1f(m_SceneUniforms.terrainHalfHeight,m_TerrainHalfHeight);
        glUniform2f(m_SceneUniforms.terrainProjection,m_TerrainHalfWidth,m_TerrainGroundOffset);
        glActiveTexture(GL_TEXTURE4);glBindTexture(GL_TEXTURE_2D,m_WorldBackground?m_WorldBackground->ColorTexture():0);
        glActiveTexture(GL_TEXTURE5);glBindTexture(GL_TEXTURE_2D_ARRAY,m_WorldBackground?m_WorldBackground->MaterialTexture():0);
        glUniform1i(m_SceneUniforms.useIsolatedGround,m_WorldBackground!=nullptr);
        glActiveTexture(GL_TEXTURE6);glBindTexture(GL_TEXTURE_2D_ARRAY,m_FuturePropTextureArray);
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D,m_GroundReflectionReady?m_WorldBackground->ReflectionTexture():0);
        glUniform3f(m_SceneUniforms.worldSun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
        glUniform1f(m_SceneUniforms.worldSunStrength,m_WorldSunStrength);
        glUniform1f(m_SceneUniforms.rain,m_Rain);
        glUniform3f(m_SceneUniforms.seasons,m_Seasons.x,m_Seasons.y,m_Seasons.z);
        glUniform3f(m_SceneUniforms.waterAmbient,m_WaterAmbient.x,m_WaterAmbient.y,m_WaterAmbient.z);
        glUniform3f(m_SceneUniforms.waterSunColor,m_WaterSunColor.x,m_WaterSunColor.y,m_WaterSunColor.z);
        glUniform2f(m_SceneUniforms.viewport,ViewWidth(),ViewHeight());
        glUniform1f(m_SceneUniforms.surfaceTime,m_CurrentFrameSeconds);
        glActiveTexture(GL_TEXTURE8);
        glBindTexture(GL_TEXTURE_2D,m_LandCoverTexture);
        const float landStep=1.f/(std::max)(1,m_LandCoverSide);
        glUniform4f(m_SceneUniforms.landCoverMapping,
            float(m_LandCoverX),float(m_LandCoverY),landStep,landStep);
        const GLuint groundLight=m_LandLighting && m_WorldBackground?m_WorldBackground->GroundLightTexture():0;
        glActiveTexture(GL_TEXTURE9);
        glBindTexture(GL_TEXTURE_2D,groundLight);
        glUniform1i(m_SceneUniforms.hasLandLight,groundLight!=0);
        glUniform4fv(m_SceneUniforms.landLightMapping,1,m_LandLightBounds);
        glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,m_AddressPages[m_AddressPage]);
    }
    if(m_BatchUsesPlayerFrames) {
        glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D_ARRAY,m_PlayerTextureArray);
        glUniform1i(m_SceneUniforms.playerNextFrame,m_PlayerNextFrame);
        glUniform1f(m_SceneUniforms.playerFrameBlend,m_PlayerBlend);
    }
    glActiveTexture(GL_TEXTURE0);

	const bool preserveVao = m_VertexArrayState == VertexArrayState::Preserve;
	const auto queryStart = SubmissionStamp(profiling);
	GLint previousVao = 0;
	if (preserveVao) glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
	const auto queryEnd = preserveVao ? SubmissionStamp(profiling) : queryStart;
	glBindVertexArray(m_SceneVao);
	glBindBuffer(GL_ARRAY_BUFFER, m_InstanceVbo);
	const auto uploadStart = SubmissionStamp(profiling);
	const auto uploadBytes = m_Instances.size() * sizeof(TriangleInstance);
	glBufferData(GL_ARRAY_BUFFER, uploadBytes, m_Instances.data(), GL_STREAM_DRAW);
	m_InstanceUploadBytesInProfileWindow += uploadBytes;
	const auto drawStart = SubmissionStamp(profiling);
	glDrawArraysInstanced(GL_TRIANGLES, 0, 3, static_cast<GLsizei>(m_Instances.size()));
	const auto drawEnd = SubmissionStamp(profiling);
	++m_DrawCallsThisFrame;
	glBindVertexArray(previousVao);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	m_Instances.clear();
    m_BatchUsesSceneTextures=m_BatchUsesPlayerFrames=false;
	if (profile)
	{
		const auto batchEnd = SubmissionClock::now();
		profile->batchSetupMs += SubmissionMilliseconds(batchStart, queryStart)
			+ SubmissionMilliseconds(queryEnd, uploadStart) + SubmissionMilliseconds(drawEnd, batchEnd);
		profile->vaoQueryMs += SubmissionMilliseconds(queryStart, queryEnd);
		profile->bufferUploadMs += SubmissionMilliseconds(uploadStart, drawStart);
		profile->batchDrawMs += SubmissionMilliseconds(drawStart, drawEnd);
	}
}

void Renderer::LogFrameProfile()
{
	++m_FramesInProfileWindow;
	m_DrawCallsInProfileWindow += m_DrawCallsThisFrame;
	m_TriangleInstancesInProfileWindow += m_TriangleInstancesThisFrame;
	m_SceneBatchFlushesInProfileWindow += m_SceneBatchFlushesThisFrame;

	const float profileDuration = m_CurrentFrameSeconds - m_ProfileWindowStartSeconds;

	if (profileDuration < 1.f) return;

	const float framesPerSecond = static_cast<float>(m_FramesInProfileWindow) / profileDuration;
	const float averageFrameMilliseconds = profileDuration * 1000.f /
		static_cast<float>(m_FramesInProfileWindow);
	const float minimumFrameMilliseconds = m_FrameTimeSamplesInProfileWindow > 0 ?
		m_MinFrameSeconds * 1000.f : 0.f;
	const float maximumFrameMilliseconds = m_FrameTimeSamplesInProfileWindow > 0 ?
		m_MaxFrameSeconds * 1000.f : 0.f;
	const float averageDrawCalls = static_cast<float>(m_DrawCallsInProfileWindow) /
		static_cast<float>(m_FramesInProfileWindow);
	const float averageInstances = static_cast<float>(m_TriangleInstancesInProfileWindow) /
		static_cast<float>(m_FramesInProfileWindow);
	const float averageSceneBatches = static_cast<float>(m_SceneBatchFlushesInProfileWindow) /
		static_cast<float>(m_FramesInProfileWindow);

	AppendProfileSample(framesPerSecond, averageFrameMilliseconds, minimumFrameMilliseconds,
		maximumFrameMilliseconds, averageDrawCalls, averageInstances, averageSceneBatches);

	m_ProfileWindowStartSeconds = m_CurrentFrameSeconds;
	m_DrawCallsInProfileWindow = 0;
	m_TriangleInstancesInProfileWindow = 0;
	m_InstanceUploadBytesInProfileWindow = 0;
	m_SceneBatchFlushesInProfileWindow = 0;
	m_FramesInProfileWindow = 0;
	m_FrameTimeSamplesInProfileWindow = 0;
	m_MinFrameSeconds = 0.f;
	m_MaxFrameSeconds = 0.f;
}

void Renderer::InitializeProfileLog()
{
	m_ProfileOutput.reset(new ProfileOutput());
}

void Renderer::AppendProfileSample(float framesPerSecond, float averageFrameMilliseconds,
	float minimumFrameMilliseconds, float maximumFrameMilliseconds, float averageDrawCalls,
	float averageInstances, float averageSceneBatches)
{
	if (!m_ProfileOutput) return;

	const float averageInstanceUploadKib = static_cast<float>(m_InstanceUploadBytesInProfileWindow) /
		(1024.f * static_cast<float>(m_FramesInProfileWindow));
	m_ProfileOutput->Submit({m_CurrentFrameSeconds, framesPerSecond, averageFrameMilliseconds,
		minimumFrameMilliseconds, maximumFrameMilliseconds, averageDrawCalls, averageSceneBatches,
		averageInstances, averageInstanceUploadKib, m_DrawCallsThisFrame, m_SceneBatchFlushesThisFrame,
		m_TriangleInstancesThisFrame, m_MeshCacheMemoryHits, 0, 0});
}

void Renderer::DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a)
{
	if (!m_Initialized || !points || pointCount < 3) return;

	const float scaleX = 2.f / ViewWidth();
	const float scaleY = 2.f / ViewHeight();

	for (int index = 1; index < pointCount - 1; ++index)
	{
		SubmitTriangle(
			points[0] * scaleX, points[1] * scaleY,
			points[index * 2] * scaleX, points[index * 2 + 1] * scaleY,
			points[(index + 1) * 2] * scaleX, points[(index + 1) * 2 + 1] * scaleY,
			r, g, b, a);
	}
}

void Renderer::DrawRoadPaintQuad(const float* points,float r,float g,float b,float a)
{
    if(!m_Initialized || !points) return;
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            r,g,b,a,0.f,0.f,1.f,0.f,1.f,1.f,2050.f);
}

bool Renderer::HasLandCover(int firstX,int firstY,int side,unsigned seed) const
{
    return m_LandCoverTexture!=0 && m_LandCoverSeed==seed && m_LandCoverSide==side &&
        m_LandCoverX==firstX && m_LandCoverY==firstY;
}

void Renderer::SetLandCover(const unsigned char* weights,int firstX,int firstY,int side,unsigned seed)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !weights || side<=0) return;
    FlushBatch();
    glActiveTexture(GL_TEXTURE8);
    if(m_LandCoverTexture==0) {
        glGenTextures(1,&m_LandCoverTexture);
        glBindTexture(GL_TEXTURE_2D,m_LandCoverTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    } else glBindTexture(GL_TEXTURE_2D,m_LandCoverTexture);
    if(m_LandCoverSide==side)
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,weights);
    else glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,side,side,0,GL_RGBA,GL_UNSIGNED_BYTE,weights);
    glActiveTexture(GL_TEXTURE0);
    m_LandCoverX=firstX;
    m_LandCoverY=firstY;
    m_LandCoverSide=side;
    m_LandCoverSeed=seed;
}

void Renderer::DrawLandCoverQuad(const float* points)
{
    if(m_LandCoverTexture==0) return;
    const float uv[]={0.f,0.f,1.f,0.f,1.f,1.f,0.f,1.f};
    DrawTexturedQuad(points,uv,kLandCoverLayer);
}

void Renderer::DrawWaterQuad(const float* points,WaterBody body)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points) return;
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            1.f,1.f,1.f,1.f,0.f,0.f,1.f,0.f,1.f,1.f,static_cast<float>(body));
}

void Renderer::DrawCoastalGroundQuad(const float* points)
{
    const float uv[]={0.f,0.f,1.f,0.f,1.f,1.f,0.f,1.f};
    DrawTexturedQuad(points,uv,kCoastalGroundLayer);
}

void Renderer::DrawTexturedQuad(const float* points,const float* uv,int layer,
    float r,float g,float b,float a)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points || !uv || layer<0 ||
        (layer!=kCoastalGroundLayer && layer!=kLandCoverLayer && layer!=4096 && (layer<8192 || layer>=8204) && (layer<3072 || layer>=3072+kPlayerLayerCount) && layer>=kSpriteLayerOffset+kSpriteCellCount && (layer<512 || layer>=768) &&
            (layer<1024 || layer>=1024+kPlayerLayerCount) &&
            (layer<kReflectionLayerOffset || layer>=kReflectionLayerOffset+kSpriteLayerOffset+kSpriteCellCount))) return;
    if(layer>=512 && layer<768) {
        const int slot=layer-512,page=slot/AddressPageLayers;
        if(page!=m_AddressPage) {FlushBatch();m_AddressPage=page;}
        layer=512+slot%AddressPageLayers;
    }
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            r,g,b,a,uv[0],uv[1],uv[index*2],uv[index*2+1],
            uv[(index+1)*2],uv[(index+1)*2+1],float(layer));
}

void Renderer::DrawTerrainQuad(const float* points,const float* uv,int layer,
    int edgeMask,float seed,float tint)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points || !uv ||
       layer<0 || (layer>1 && layer!=17 && layer!=50 && layer!=51) || edgeMask<0 || edgeMask>15) return;
    const float scaleX=2.f/ViewWidth(),scaleY=2.f/ViewHeight();
    const float encodedLayer=float(layer)+(float(edgeMask)+
        (std::max)(0.f,(std::min)(0.99f,seed)))/32.f;
    for(int index=1;index<3;++index)
        SubmitTriangle(points[0]*scaleX,points[1]*scaleY,
            points[index*2]*scaleX,points[index*2+1]*scaleY,
            points[(index+1)*2]*scaleX,points[(index+1)*2+1]*scaleY,
            tint,tint,tint,1.f,uv[0],uv[1],uv[index*2],uv[index*2+1],
            uv[(index+1)*2],uv[(index+1)*2+1],encodedLayer);
}

void Renderer::DrawSprite(int layer,int quadrant,float centerX,float groundY,
    float width,float height,float tint,float alpha,bool mirror,bool groundReflection)
{
    if(!m_PhotoAssetsReady || layer<2 || layer==16 ||
       layer==17 || layer>=kPhotoLayerCount || quadrant<0 || quadrant>=4 || width<=0.f || height<=0.f) return;
    if(groundReflection && !m_GroundReflectionReady) return;
    const SpriteBounds& region=m_SpriteBounds[layer][quadrant];
    if(!region.valid) return;
    if(layer!=16) {
        // New silhouettes retain their source proportions inside the existing
        // parcel envelope; a bungalow must not stretch into a tower.
        const float aspect=(region.u1-region.u0)/(region.v1-region.v0);
        if(width>height*aspect) width=height*aspect;
        else height=width/aspect;
    }
    const float left=mirror?region.u1:region.u0;
    const float right=mirror?region.u0:region.u1;
    if(groundReflection) {
        // The same facade and anchor are mirrored about the ground plane. The
        // short tail and lateral padding let the blurred silhouette dissolve.
        const float length=(std::min)(height,78.f);
        const float padding=(std::min)(width*.12f,8.f);
        const float padUv=padding*(right-left)/width;
        const float extent=width*.5f+padding;
        const float farV=region.v1+(region.v0-region.v1)*length/height;
        const float corners[]={centerX-extent,groundY,centerX-extent,groundY-length,
            centerX+extent,groundY-length,centerX+extent,groundY};
        const float uv[]={left-padUv,region.v1,left-padUv,farV,right+padUv,farV,right+padUv,region.v1};
        DrawTexturedQuad(corners,uv,kReflectionLayerOffset+region.textureLayer,tint,tint,tint,alpha);
        return;
    }
    const float corners[]={centerX-width*0.5f,groundY,
        centerX+width*0.5f,groundY,
        centerX+width*0.5f,groundY+height,
        centerX-width*0.5f,groundY+height};
    const float uv[]={left,region.v1,right,region.v1,
        right,region.v0,left,region.v0};
    // Every cutout receives the same cool ambient fill; its local tint
    // then expresses wear without changing the scene light direction.
    DrawTexturedQuad(corners,uv,region.textureLayer,tint*0.97f,tint*0.985f,
        tint,alpha);
}

void Renderer::DrawGroundShadow(float centerX,float centerY,
    float width,float height,float opacity)
{
    if(!m_PhotoAssetsReady) return;
    if(m_DetailedGroundShadows) {
        const float uv[]={0.f,1.f,1.f,1.f,1.f,0.f,0.f,0.f};
        auto shadow=[&](float x,float y,float alongX,float alongY,float acrossX,float acrossY,float alpha) {
            const float points[]={x-alongX-acrossX,y-alongY-acrossY,
                x+alongX-acrossX,y+alongY-acrossY,x+alongX+acrossX,y+alongY+acrossY,
                x-alongX+acrossX,y-alongY+acrossY};
            DrawTexturedQuad(points,uv,16,.022f,.028f,.037f,alpha);
        };
        if(m_WorldShadows && m_WorldSun.z>.03f && m_WorldSunStrength>.01f) {
            const auto camera=CameraProjection::Fixed35();
            const CameraProjection::Point sunOnGround={m_WorldSun.x,m_WorldSun.y,0};
            const float casterHeight=(std::max)(.5f,(std::min)(5.f,width*.045f));
            const float reach=(std::min)(8.f,casterHeight/m_WorldSun.z);
            const float dx=-CameraProjection::Dot(camera.right,sunOnGround)*reach*11.3137f;
            const float dy=-CameraProjection::Dot(camera.up,sunOnGround)*reach*11.3137f;
            const float length=std::sqrt(dx*dx+dy*dy);
            if(length>.1f) {
                const float dirX=dx/length,dirY=dy/length;
                const float halfLength=length*.64f+width*.18f;
                const float halfWidth=(std::max)(height*.55f,width*.16f);
                const float strength=m_WorldSunStrength*opacity;
                shadow(centerX+dx*.48f,centerY+dy*.48f,dirX*halfLength,dirY*halfLength,
                    -dirY*halfWidth,dirX*halfWidth,strength*.8f);
            }
        }
        // The shadow from the sun moves. The softer penumbra and dense contact
        // shadow remain at the object footprint, also when the scene is dark.
        shadow(centerX,centerY,width*.64f,0,0,height*.78f,opacity*.40f);
        shadow(centerX,centerY,width*.48f,0,0,height*.48f,opacity*.76f);
        return;
    }
    if(m_WorldShadows) {
        if(m_WorldSun.z<=.03f) return;
        const float objectHeight=(std::min)(5.f,(std::max)(.5f,width*.045f));
        const float reach=(std::min)(8.f,objectHeight/m_WorldSun.z);
        centerX-=(m_WorldSun.x-m_WorldSun.y)*reach*11.3137f*.70710678f;
        centerY-=(m_WorldSun.x+m_WorldSun.y)*reach*11.3137f*.70710678f*std::sin(35.f*3.14159265f/180.f);
        width*=1.f+(1.f-m_WorldSun.z)*.7f;
    }
    const float corners[]={centerX-width*0.5f,centerY-height*0.5f,
        centerX+width*0.5f,centerY-height*0.5f,
        centerX+width*0.5f,centerY+height*0.5f,
        centerX-width*0.5f,centerY+height*0.5f};
    const float uv[]={0.f,1.f,1.f,1.f,1.f,0.f,0.f,0.f};
    DrawTexturedQuad(corners,uv,16,0.03f,0.04f,0.045f,opacity);
}

void Renderer::DrawRect(float x, float y, float width, float height, float r, float g, float b, float a)
{
	const float halfWidth = width * 0.5f;
	const float halfHeight = height * 0.5f;
	const float points[] = { x-halfWidth, y-halfHeight, x+halfWidth, y-halfHeight,
		x+halfWidth, y+halfHeight, x-halfWidth, y+halfHeight };
	DrawPolygon(points, 4, r, g, b, a);
}

void Renderer::DrawDiamond(float x, float y, float width, float height, float r, float g, float b, float a)
{
	const float halfWidth = width * 0.5f;
	const float halfHeight = height * 0.5f;
	const float points[] = { x, y+halfHeight, x+halfWidth, y, x, y-halfHeight, x-halfWidth, y };
	DrawPolygon(points, 4, r, g, b, a);
}

void Renderer::DrawLine(float startX, float startY, float endX, float endY, float thickness, float r, float g, float b, float a)
{
	const float dx = endX - startX;
	const float dy = endY - startY;
	const float length = sqrtf(dx * dx + dy * dy);

	if (length <= std::numeric_limits<float>::epsilon()) return;

	const float offsetX = -dy / length * thickness * 0.5f;
	const float offsetY = dx / length * thickness * 0.5f;
	const float points[] =
	{
		startX + offsetX, startY + offsetY,
		endX + offsetX, endY + offsetY,
		endX - offsetX, endY - offsetY,
		startX - offsetX, startY - offsetY,
	};
	DrawPolygon(points, 4, r, g, b, a);
}

void Renderer::DrawCircle(float x, float y, float radius, int segments, float r, float g, float b, float a)
{
	if (!m_Initialized || segments < 3) return;

	const std::vector<float>& points = CircleMesh(segments);
	const float scaleX = 2.f / ViewWidth();
	const float scaleY = 2.f / ViewHeight();

	for (int index = 1; index < segments - 1; ++index)
	{
		SubmitTriangle(
			(x + points[0] * radius) * scaleX, (y + points[1] * radius) * scaleY,
			(x + points[index * 2] * radius) * scaleX, (y + points[index * 2 + 1] * radius) * scaleY,
			(x + points[(index + 1) * 2] * radius) * scaleX, (y + points[(index + 1) * 2 + 1] * radius) * scaleY,
			r, g, b, a);
	}
}
bool Renderer::ReadFile(const char* filename, std::string* target) const
{
    std::ifstream file(filename);
    if(!file)
    {
        std::wstring dir(32768,L'\0');
        const DWORD n=GetModuleFileNameW(nullptr,&dir[0],static_cast<DWORD>(dir.size()));
        if(n && n<dir.size()) {
            dir.resize(n);
            dir.resize(dir.find_last_of(L"/\\")+1);
            // Shader filenames are ASCII literals; the installation directory is native UTF-16.
            const std::wstring relative(filename,filename+std::strlen(filename));
            file.open(dir+relative);
            if(!file) file.open(dir+L"..\\SimpleGame\\"+relative);
        }
    }
    if(!file)
    {
        std::cout<<filename<<" 파일을 불러오지 못했습니다.\\n";
        return false;
    }
	std::string line;

	while (std::getline(file, line))
	{
		target->append(line);
		target->append("\n");
	}
	return true;
}

bool Renderer::AddShader(GLuint shaderProgram, const char* shaderText, GLenum shaderType) const
{
	const GLuint shaderObject = glCreateShader(shaderType);

	if (shaderObject == 0) return false;
	const GLchar* source = shaderText;
	glShaderSource(shaderObject, 1, &source, nullptr);
	glCompileShader(shaderObject);
	GLint success = GL_FALSE;
	glGetShaderiv(shaderObject, GL_COMPILE_STATUS, &success);

	if (success == GL_FALSE)
	{
		GLchar errorLog[1024] = {};
		glGetShaderInfoLog(shaderObject, sizeof(errorLog), nullptr, errorLog);
		std::cout << "셰이더 컴파일 오류: " << errorLog << "\n";
		glDeleteShader(shaderObject);
		return false;
	}
	glAttachShader(shaderProgram, shaderObject);
	glDeleteShader(shaderObject);
	return true;
}

GLuint Renderer::CompileShaders(const char* filenameVS, const char* filenameFS, const char* fragmentDefine) const
{
	std::string vertexSource;
	std::string fragmentSource;

	if (!ReadFile(filenameVS, &vertexSource) || !ReadFile(filenameFS, &fragmentSource)) return 0;
	if (fragmentDefine)
		fragmentSource.insert(fragmentSource.find('\n')+1,std::string("#define ")+fragmentDefine+"\n");
	const GLuint shaderProgram = glCreateProgram();

	if (shaderProgram == 0 || !AddShader(shaderProgram, vertexSource.c_str(), GL_VERTEX_SHADER) || !AddShader(shaderProgram, fragmentSource.c_str(), GL_FRAGMENT_SHADER))
	{
		if (shaderProgram != 0) glDeleteProgram(shaderProgram);
		return 0;
	}
	glLinkProgram(shaderProgram);
	GLint success = GL_FALSE;
	glGetProgramiv(shaderProgram, GL_LINK_STATUS, &success);

	if (success == GL_FALSE)
	{
		GLchar errorLog[1024] = {};
		glGetProgramInfoLog(shaderProgram, sizeof(errorLog), nullptr, errorLog);
		std::cout << "셰이더 링크 오류: " << errorLog << "\n";
		glDeleteProgram(shaderProgram);
		return 0;
	}
	return shaderProgram;
}

bool Renderer::SpriteCoversPlayer(int layer,int q,float cx,float ground,float w,float h,
    bool mirror,float px,float py) const
{
    const bool future=layer>=8192 && layer<8204;
    if((!future && (layer<0 || layer>=kPhotoLayerCount)) || q<0 || q>3) return false;
    const auto& b=future?m_FuturePropBounds[layer-8192]:m_SpriteBounds[layer][q];
    const auto& mask=future?m_FuturePropMasks[layer-8192]:m_AlphaMasks[layer][q];
    const auto& actor=m_PlayerAnimationReady?m_PlayerMasks[m_PlayerFrame]:m_AlphaMasks[7][0];
    const auto& nextActor=m_PlayerAnimationReady?m_PlayerMasks[m_PlayerNextFrame]:m_AlphaMasks[7][0];
    auto ab=m_SpriteBounds[7][0];
    if(m_PlayerAnimationReady) {ab.u0=m_PlayerU0;ab.u1=m_PlayerU1;ab.v0=m_PlayerV0;ab.v1=m_PlayerV1;}
    if(!b.valid || !ab.valid || mask.empty() || actor.empty()) return false;
    float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    float ah=WorldContent::kPlayerScreenHeight;
    float aw=ah*1.5f,ar=(ab.u1-ab.u0)/(ab.v1-ab.v0);
    if(m_PlayerAnimationReady) ah*=(m_PlayerV1-m_PlayerV0)/m_StandingSpriteHeight;
    if(aw>ah*ar) aw=ah*ar;else ah=aw/ar;
    if(m_PlayerAnimationReady) py-=ah*.06f/(m_PlayerV1-m_PlayerV0);
    for(int y=0;y<13;++y) for(int x=0;x<9;++x) {
        float u=(x+.5f)/9,v=(y+.5f)/13;
        const int actorCell=int(v*64)*64+int(u*64);
        if(float(actor[actorCell])*(1.f-m_PlayerBlend)+
            float(nextActor[actorCell])*m_PlayerBlend<48.f) continue;
        float bu=(px+(u-.5f)*aw-cx)/w+.5f,bv=1.f-(py+(1-v)*ah-ground)/h;
        if(bu<0 || bu>=1 || bv<0 || bv>=1) continue;
        if(mirror) bu=1-bu;
        if(mask[int(bv*64)*64+(std::min)(63,int(bu*64))]>48) return true;
    }
    return false;
}
void Renderer::DrawAddressSprite(int number,bool available,float cx,float ground,float w,float h)
{
    if(!m_PhotoAssetsReady || m_AddressBase.empty()) return;
    int key=number*2+int(available),slot;auto found=m_AddressSlots.find(key);
    if(found==m_AddressSlots.end()) {
        FlushBatch();
        if(m_AddressSlots.size()>=256) m_AddressSlots.clear();
        slot=int(m_AddressSlots.size());
        auto& texture=m_AddressPages[slot/AddressPageLayers];
        if(!texture) {
            glActiveTexture(GL_TEXTURE2);
            glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
            glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,256,256,AddressPageLayers,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glActiveTexture(GL_TEXTURE0);
        }
        m_AddressSlots[key]=slot;auto bytes=m_AddressBase;
        Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;Gdiplus::GdiplusStartup(&token,&input,nullptr);
        {
            Gdiplus::Bitmap bitmap(256,256,1024,PixelFormat32bppARGB,bytes.data());
            Gdiplus::Graphics g(&bitmap);g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            const auto& b=m_SpriteBounds[11][0];float bw=(b.u1-b.u0)*256,bh=(b.v1-b.v0)*256;
            std::wstring text=std::to_wstring(number);
            float fs=(std::min)(bh*.29f,bw*.72f/(float(text.size())*.66f));
            Gdiplus::Font font(L"Bahnschrift",fs,Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
            Gdiplus::StringFormat fmt;fmt.SetAlignment(Gdiplus::StringAlignmentCenter);fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::RectF face(b.u0*256+bw*.10f,b.v0*256+bh*.13f,bw*.80f,bh*.42f);
            Gdiplus::SolidBrush paint(Gdiplus::Color(255,235,231,204));g.DrawString(text.c_str(),-1,&font,face,&fmt,&paint);
        }
        Gdiplus::GdiplusShutdown(token);glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,slot%AddressPageLayers,256,256,1,GL_BGRA,GL_UNSIGNED_BYTE,bytes.data());glActiveTexture(GL_TEXTURE0);
    } else slot=found->second;
    const auto& b=m_SpriteBounds[11][0];float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    float points[]={cx-w*.5f,ground,cx+w*.5f,ground,cx+w*.5f,ground+h,cx-w*.5f,ground+h};
    float uv[]={b.u0,b.v1,b.u1,b.v1,b.u1,b.v0,b.u0,b.v0};DrawTexturedQuad(points,uv,512+slot,.97f,.985f,1.f,1.f);
}

bool Renderer::LoadFutureProps()
{
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return false;
    wchar_t module[MAX_PATH]={};GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);dir.resize(dir.find_last_of(L"\\/")+1);
    const wchar_t* kinds[]={L"smart_lamp",L"retractable_bollard",L"irrigated_planter",L"utility_node"};
    const wchar_t* states[]={L"ruined",L"stabilized",L"restored"};
    constexpr int side=512;
    std::vector<unsigned char> pixels(size_t(12)*side*side*4,0);bool ok=true;
    for(int kind=0;kind<4 && ok;++kind) for(int state=0;state<3 && ok;++state) {
        const int slot=kind*3+state;
        const std::wstring name=std::wstring(L"Background\\Props\\")+kinds[kind]+L"\\"+states[state]+L".png";
        std::wstring path;
        for(const auto& root:{dir+L"..\\SimpleGame\\Assets\\",dir+L"..\\..\\SimpleGame\\Assets\\",dir+L"Assets\\",std::wstring(L"Assets\\"),std::wstring(L"SimpleGame\\Assets\\")})
            if(GetFileAttributesW((root+name).c_str())!=INVALID_FILE_ATTRIBUTES) {path=root+name;break;}
        if(path.empty()) {ok=false;break;}
        Gdiplus::Bitmap source(path.c_str());
        if(source.GetLastStatus()!=Gdiplus::Ok) {ok=false;break;}
        auto* bytes=pixels.data()+size_t(slot)*side*side*4;
        {Gdiplus::Bitmap target(side,side,side*4,PixelFormat32bppARGB,bytes);
         Gdiplus::Graphics g(&target);g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
         g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
         const float scale=float(side)/(std::max)(source.GetWidth(),source.GetHeight());
         const int w=int(source.GetWidth()*scale),h=int(source.GetHeight()*scale);
         if(g.DrawImage(&source,(side-w)/2,side-h,w,h)!=Gdiplus::Ok) {ok=false;break;}}
        int left=side,right=-1,top=side,bottom=-1;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) if(bytes[(y*side+x)*4+3]>24) {
            left=(std::min)(left,x);right=(std::max)(right,x);top=(std::min)(top,y);bottom=(std::max)(bottom,y);
        }
        if(right<left || bottom<top || (left==0 && right==side-1 && top==0 && bottom==side-1)) {ok=false;break;}
        auto& b=m_FuturePropBounds[slot];
        b.u0=float((std::max)(0,left-2))/side;b.u1=float((std::min)(side,right+3))/side;
        b.v0=float((std::max)(0,top-2))/side;b.v1=float((std::min)(side,bottom+3))/side;
        b.valid=true;b.textureLayer=8192+slot;
        auto& mask=m_FuturePropMasks[slot];mask.resize(64*64);
        for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
            const int ix=(std::min)(side-1,int((b.u0+(b.u1-b.u0)*(x+.5f)/64)*side));
            const int iy=(std::min)(side-1,int((b.v0+(b.v1-b.v0)*(y+.5f)/64)*side));
            mask[y*64+x]=bytes[(iy*side+ix)*4+3];
        }
    }
    Gdiplus::GdiplusShutdown(token);
    if(!ok) {std::cout<<"Future prop set missing or invalid; using existing props"<<std::endl;return false;}
    glActiveTexture(GL_TEXTURE6);glGenTextures(1,&m_FuturePropTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_FuturePropTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,12,0,GL_BGRA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);glActiveTexture(GL_TEXTURE0);
    if(glGetError()==GL_NO_ERROR) return true;
    glDeleteTextures(1,&m_FuturePropTextureArray); m_FuturePropTextureArray=0;
    return false;
}

void Renderer::DrawFutureProp(int kind,int state,float cx,float ground,float w,float h,bool mirror,float alpha)
{
    if(!m_FuturePropsReady || kind<0 || kind>=4 || state<0 || state>=3) return;
    const auto& b=m_FuturePropBounds[kind*3+state];
    const float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    const float p[]={cx-w*.5f,ground,cx+w*.5f,ground,cx+w*.5f,ground+h,cx-w*.5f,ground+h};
    const float left=mirror?b.u1:b.u0,right=mirror?b.u0:b.u1;
    const float uv[]={left,b.v1,right,b.v1,right,b.v0,left,b.v0};
    DrawTexturedQuad(p,uv,8192+kind*3+state,1.f,1.f,1.f,alpha);
}

bool Renderer::LoadPlayerAnimation()
{
    std::cout<<"Loading player animation sheets"<<std::endl;
    Gdiplus::GdiplusStartupInput startup;ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok) return false;
    wchar_t module[MAX_PATH]={};GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);dir.resize(dir.find_last_of(L"\\/")+1);
    constexpr int side=kPlayerCellSize;
    std::vector<unsigned char> frames(size_t(kPlayerLayerCount)*side*side*4);
    int left=side-1,right=0,top=side-1;bool ok=true;
    auto sheetPath=[&](const std::wstring& name)->std::wstring {
        // In a source checkout, prefer the freshly baked atlas over a stale
        // copy left beside a Debug or x64/Debug executable. Packaged builds
        // still load their own Assets directory.
        for(const auto& root:{dir+L"..\\SimpleGame\\Assets\\",
            dir+L"..\\..\\SimpleGame\\Assets\\",dir+L"Assets\\",
            std::wstring(L"SimpleGame\\Assets\\"),std::wstring(L"Assets\\")}) {
            if(GetFileAttributesW((root+name).c_str())!=INVALID_FILE_ATTRIBUTES) return root+name;
        }
        return L"";
    };
    auto decodeCell=[&](const unsigned char* sheet,int col,int row,int index) {
        auto dst=frames.data()+size_t(index)*side*side*4;
        const size_t stride=size_t(16)*side*4;
        for(int y=0;y<side;++y)
            std::memcpy(dst+size_t(y)*side*4,sheet+size_t(row*side+y)*stride+col*side*4,side*4);
        int count=0;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) if(dst[(y*side+x)*4+3]>48) {
            ++count;left=(std::min)(left,x);right=(std::max)(right,x);top=(std::min)(top,y);
        }
        if(count<150) {std::cerr<<"Empty player animation cell "<<index<<"\n";ok=false;}
    };
    const wchar_t* names[]={L"player-rig-idle-8dir-16-v1.png",
        L"player-rig-walk-8dir-16-v1.png",L"player-rig-run-8dir-16-v1.png"};
    for(int state=0;state<3 && ok;++state) {
        const auto sourcePath=sheetPath(names[state]);
        const size_t stateBytes=size_t(8*kPlayerFramesPerDirection)*side*side*4;
        std::vector<unsigned char> cachedFrames(stateBytes+3*sizeof(int));
        int bounds[3]={};
        if(AssetCache::Load(sourcePath,cachedFrames)) {
            std::memcpy(bounds,cachedFrames.data(),sizeof(bounds));
            if(bounds[0]>=0 && bounds[0]<side && bounds[1]>=bounds[0] && bounds[1]<side && bounds[2]>=0 && bounds[2]<side) {
                left=(std::min)(left,bounds[0]);right=(std::max)(right,bounds[1]);top=(std::min)(top,bounds[2]);
                std::memcpy(frames.data()+state*stateBytes,cachedFrames.data()+sizeof(bounds),stateBytes);
                std::cout<<"Player rig state "<<state<<" cache hit"<<std::endl;
                continue;
            }
        }
        auto sheet=std::make_unique<Gdiplus::Bitmap>(sourcePath.c_str());
        if(sheet->GetLastStatus()!=Gdiplus::Ok || sheet->GetWidth()!=16*side || sheet->GetHeight()!=8*side) {
            std::cerr<<"Missing or invalid player rig sheet "<<state<<"\n";ok=false;break;
        }
        const int oldLeft=left,oldRight=right,oldTop=top;
        left=side-1;right=0;top=side-1;
        std::cout<<"Player rig state "<<state<<" decoding"<<std::endl;
        // Composite once at the source resolution. The existing per-state cache scratch fits the entire sheet.
        const int width=16*side,height=8*side;
        {
            Gdiplus::Bitmap target(width,height,width*4,PixelFormat32bppARGB,cachedFrames.data());
            Gdiplus::Graphics g(&target);
            g.Clear(Gdiplus::Color(0,0,0,0));g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            if(g.DrawImage(sheet.get(),Gdiplus::RectF(0,0,float(width),float(height)),0,0,float(width),float(height),
                           Gdiplus::UnitPixel)!=Gdiplus::Ok) {ok=false;break;}
        }
        for(int direction=0;direction<8;++direction) for(int frame=0;frame<16;++frame) {
            const int index=state*8*kPlayerFramesPerDirection+
                direction*kPlayerFramesPerDirection+frame+(state==0?0:1);
            decodeCell(cachedFrames.data(),frame,direction,index);
        }
        if(ok) {
            bounds[0]=left;bounds[1]=right;bounds[2]=top;
            std::memcpy(cachedFrames.data(),bounds,sizeof(bounds));
            std::memcpy(cachedFrames.data()+sizeof(bounds),frames.data()+state*stateBytes,stateBytes);
            AssetCache::Save(sourcePath,cachedFrames);
        }
        left=(std::min)(left,oldLeft);right=(std::max)(right,oldRight);top=(std::min)(top,oldTop);
    }
    for(int direction=0;direction<8;++direction) {
        const size_t idle= size_t(direction*kPlayerFramesPerDirection)*side*side*4;
        const size_t duplicate=size_t(direction*kPlayerFramesPerDirection+16)*side*side*4;
        std::memcpy(frames.data()+duplicate,frames.data()+idle,size_t(side)*side*4);
        for(int state=1;state<=2;++state) {
            const size_t moving=size_t(state*8*kPlayerFramesPerDirection+
                direction*kPlayerFramesPerDirection)*side*side*4;
            std::memcpy(frames.data()+moving,frames.data()+idle,size_t(side)*side*4);
        }
    }
    std::cout<<"Player animation CPU frames ready"<<std::endl;
    Gdiplus::GdiplusShutdown(token);
    if(!ok) {std::cerr<<"Player animation assets missing or invalid\n";return false;}
    m_PlayerU0=float((std::max)(0,left-2))/side;m_PlayerU1=float((std::min)(side,right+3))/side;
    m_PlayerV0=float((std::max)(0,top-2))/side;m_PlayerV1=1.f;
    // Frame zero is the standing pose. Other poses share its scale and foot root.
    int crown=0;
    for(int y=0;y<side;++y) {
        bool opaque=false;
        for(int x=0;x<side && !opaque;++x) opaque=frames[(y*side+x)*4+3]>=128;
        if(opaque) {crown=y;break;}
    }
    m_StandingSpriteHeight=.94f-float(crown)/side;
    constexpr int maskSide = 64;
    std::array<int, maskSide> sampleX, sampleY;
    for (int i = 0; i < maskSide; ++i) {
        sampleX[i] = (std::min)(side - 1, int((m_PlayerU0 + (m_PlayerU1 - m_PlayerU0) * (i + .5f) / maskSide) * side));
        sampleY[i] = (std::min)(side - 1, int((m_PlayerV0 + (m_PlayerV1 - m_PlayerV0) * (i + .5f) / maskSide) * side));
    }
    for (int frame = 0; frame < kPlayerLayerCount; ++frame) {
        auto& mask = m_PlayerMasks[frame];
        mask.resize(maskSide * maskSide);
        const auto* pixels = frames.data() + size_t(frame) * side * side * 4;
        for (int y = 0; y < maskSide; ++y) {
            const auto* row = pixels + sampleY[y] * side * 4;
            for (int x = 0; x < maskSide; ++x)
                mask[y * maskSide + x] = row[sampleX[x] * 4 + 3];
        }
    }
    std::cout<<"Uploading player animation textures"<<std::endl;
    glGenTextures(1,&m_PlayerTextureArray);glBindTexture(GL_TEXTURE_2D_ARRAY,m_PlayerTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,kPlayerLayerCount,0,GL_BGRA,GL_UNSIGNED_BYTE,frames.data());
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);glBindTexture(GL_TEXTURE_2D_ARRAY,0);
    std::cout<<"Player animation ready"<<std::endl;
    return true;
}
void Renderer::SetPlayerAnimation(int state,int direction,int frame)
{
    // Queued player quads still use the previous frame blend.
    if(m_BatchUsesPlayerFrames) FlushBatch();
    const int base=(state*8+direction)*kPlayerFramesPerDirection;
    m_PlayerFrame=base+frame;
    m_PlayerNextFrame=base+(state==PlayerMotion::Idle?(frame+1)%16:
        (frame>=16?1:frame+1));
    m_PlayerBlend=0.f;
}
void Renderer::SetPlayerAnimation(int state,int direction,float phase,float entryBlend)
{
    if(m_BatchUsesPlayerFrames) FlushBatch();
    const int base=(state*8+direction)*kPlayerFramesPerDirection;
    const auto motion=static_cast<PlayerMotion::State>(state);
    if(state!=PlayerMotion::Idle && entryBlend<1.f) {
        m_PlayerFrame=base;
        m_PlayerNextFrame=base+1;
        m_PlayerBlend=(std::max)(0.f,entryBlend);
        return;
    }
    const int frame=PlayerMotion::Frame(phase,motion);
    m_PlayerFrame=base+frame;
    m_PlayerNextFrame=base+PlayerMotion::NextFrame(phase,motion);
    m_PlayerBlend=PlayerMotion::Blend(phase,motion);
}
void Renderer::DrawPlayerShadow(float cx,float ground,float height,bool castSunShadow)
{
    if(!m_PlayerAnimationReady) return;
    // Contact remains at the feet even after sunset; it must not move with the sun.
    const float uvContact[]={0,1,1,1,1,0,0,0};
    const float halfContactWidth=.3f*WorldContent::kPixelsPerMetre;
    const float halfContactDepth=halfContactWidth*std::sin(35.f*3.14159265f/180.f);
    const float contact[]={cx-halfContactWidth,ground-halfContactDepth,cx+halfContactWidth,ground-halfContactDepth,
        cx+halfContactWidth,ground+halfContactDepth,cx-halfContactWidth,ground+halfContactDepth};
    DrawTexturedQuad(contact,uvContact,16,.025f,.03f,.035f,.85f);
    if(!castSunShadow || !m_WorldShadows || m_WorldSun.z<=.03f || m_WorldSunStrength<=.01f) return;
    const float casterHeight=WorldContent::kPlayerHeightMetres;
    const float reach=(std::min)(casterHeight*4.f,casterHeight/m_WorldSun.z);
    const float dx=-(m_WorldSun.x-m_WorldSun.y)*reach*WorldContent::kGroundAxisPixelsPerMetre;
    const float dy=-(m_WorldSun.x+m_WorldSun.y)*reach*WorldContent::kGroundDepthPixelsPerMetre;
    const float length=std::sqrt(dx*dx+dy*dy);
    if(length<.1f) return;
    const float halfWidth=height*(m_PlayerU1-m_PlayerU0)/m_StandingSpriteHeight*.5f;
    const float shadowSpan=(.94f-m_PlayerV0)/m_StandingSpriteHeight;
    const float acrossX=-dy/length*halfWidth,acrossY=dx/length*halfWidth;
    const float p[]={cx-acrossX,ground-acrossY,cx+acrossX,ground+acrossY,
        cx+dx*shadowSpan+acrossX,ground+dy*shadowSpan+acrossY,cx+dx*shadowSpan-acrossX,ground+dy*shadowSpan-acrossY};
    // Project the current animation alpha onto the ground, rooted at the common feet UV.
    const float uv[]={m_PlayerU0,.94f,m_PlayerU1,.94f,m_PlayerU1,m_PlayerV0,m_PlayerU0,m_PlayerV0};
    DrawTexturedQuad(p,uv,3072+m_PlayerFrame,.025f,.03f,.035f,.58f*m_WorldSunStrength);
}

void Renderer::BeginActorDepth(float ground,float groundHeightMetres,float displayHeight)
{
    FlushBatch();glUseProgram(m_SolidShader);
    const auto frame=CameraProjection::Fixed35();
    const float rootDepth=-frame.eye.y/frame.up.y*ground/WorldContent::kPixelsPerMetre-
        groundHeightMetres/frame.eye.z;
    const float py=m_ObjectPivotY*ViewHeight()*.5f;
    const float scaledFoot=py+(ground-py)*m_ObjectScale;
    glUniform1i(m_SceneUniforms.actorDepth,1);
    const float depthScale=displayHeight>0.f?WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres)/displayHeight:1.f;
    glUniform3f(m_SceneUniforms.actorProjection,rootDepth,
        scaledFoot*2.f/ViewHeight(),
        depthScale*frame.eye.z*ViewHeight()*.5f/(frame.up.z*WorldContent::kPixelsPerMetre*m_ObjectScale));
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);
}

void Renderer::EndActorDepth()
{
    FlushBatch();glDisable(GL_DEPTH_TEST);
    glUseProgram(m_SolidShader);
    glUniform1i(m_SceneUniforms.actorDepth,0);
}

void Renderer::DrawPlayerSprite(float cx,float ground,float height,float groundHeightMetres,float red,float green,float blue)
{
    if(!m_PlayerAnimationReady || m_PlayerFrame<0 || m_PlayerFrame>=kPlayerLayerCount) return;
    BeginActorDepth(ground,groundHeightMetres,height);
    const float cropHeight=m_PlayerV1-m_PlayerV0;
    const float sourceHeight=m_StandingSpriteHeight;
    const float canvasHeight=height*cropHeight/sourceHeight;
    const float width=height*(m_PlayerU1-m_PlayerU0)/sourceHeight;
    // A common root is preserved for every frame; airborne feet never reset the crop.
    ground-=height*(m_PlayerV1-.94f)/sourceHeight;
    float p[]={cx-width*.5f,ground,cx+width*.5f,ground,cx+width*.5f,ground+canvasHeight,cx-width*.5f,ground+canvasHeight};
    float uv[]={m_PlayerU0,m_PlayerV1,m_PlayerU1,m_PlayerV1,m_PlayerU1,m_PlayerV0,m_PlayerU0,m_PlayerV0};
    DrawTexturedQuad(p,uv,1024+m_PlayerFrame,red,green,blue,1.f);
    EndActorDepth();
}
