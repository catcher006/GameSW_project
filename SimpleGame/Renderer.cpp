#include "stdafx.h"
#include "Renderer.h"
#include "ItemArt.h"
#include "ScreenScale.h"
#include "PlayerAnimation.h"
#include "AssetCache.h"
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
#include <numeric>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

namespace
{
	const std::uint32_t kMeshCacheMagic = 0x4D534831;
	const std::uint32_t kMeshCacheVersion = 1;
    constexpr int kCoastalGroundLayer=2052;
    constexpr int kLandCoverLayer=2053;
    constexpr GLuint kLivingPartTextureUnit=9;
    constexpr GLuint kBuildingAlbedoTextureUnit=10,kBuildingSurfaceTextureUnit=11,kBuildingGroundTextureUnit=12;
    constexpr GLuint kBuildingSunTextureUnit=13;
    constexpr GLuint kDoorMotionTextureUnit=14;
    constexpr GLuint kModelBaseColorTextureUnit=15;
    constexpr int kBuildingSunSize=2048;

    LivingBuildings::Bounds DoorPosedBounds(const LivingBuildings::Bounds& bounds,
        const BuildingDoors::Transform& motion) {
        LivingBuildings::Bounds posed;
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

	struct MeshCacheHeader
	{
		std::uint32_t magic;
		std::uint32_t version;
		std::uint32_t floatCount;
	};

	bool LoadMeshCache(const char* filename, std::size_t expectedFloatCount, std::vector<float>* vertices)
	{
		std::ifstream input(filename, std::ios::binary);

		if (!input) return false;

		MeshCacheHeader header = {};

		input.read(reinterpret_cast<char*>(&header), sizeof(header));

		if (!input || header.magic != kMeshCacheMagic || header.version != kMeshCacheVersion ||
			header.floatCount != expectedFloatCount)
		{
			return false;
		}

		vertices->resize(header.floatCount);
		input.read(reinterpret_cast<char*>(vertices->data()), sizeof(float) * header.floatCount);
		return static_cast<bool>(input);
	}

	bool SaveMeshCache(const char* filename, const std::vector<float>& vertices)
	{
		CreateDirectoryA("MeshCache", nullptr);

		std::ofstream output(filename, std::ios::binary | std::ios::trunc);

		if (!output) return false;

		const MeshCacheHeader header =
		{
			kMeshCacheMagic,
			kMeshCacheVersion,
			static_cast<std::uint32_t>(vertices.size()),
		};

		output.write(reinterpret_cast<const char*>(&header), sizeof(header));
		output.write(reinterpret_cast<const char*>(vertices.data()), sizeof(float) * vertices.size());
		return static_cast<bool>(output);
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

	std::vector<float> unitTriangle;
	const std::vector<float> defaultUnitTriangle =
	{
		0.f, 0.f,
		1.f, 0.f,
		0.f, 1.f,
	};

	if (!LoadMeshCache("MeshCache/unit_triangle.mesh", defaultUnitTriangle.size(), &unitTriangle))
	{
		unitTriangle = defaultUnitTriangle;

		if (SaveMeshCache("MeshCache/unit_triangle.mesh", unitTriangle))
		{
			++m_MeshCacheWrites;
		}
	}
	else
	{
		++m_MeshCacheDiskHits;
	}

	glBindBuffer(GL_ARRAY_BUFFER, m_UnitTriangleVbo);
	glBufferData(GL_ARRAY_BUFFER, unitTriangle.size() * sizeof(float), unitTriangle.data(), GL_STATIC_DRAW);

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
		location("u_WorldSun"), location("u_WorldSunStrength"), location("u_WaterAmbient"), location("u_WaterSunColor"),
		location("u_Viewport"), location("u_SurfaceTime"), location("u_LandCoverMapping"),
		location("u_HasLandLight"), location("u_LandLightMapping"),
		location("u_PlayerNextFrame"), location("u_PlayerFrameBlend"),
	};
	glUseProgram(m_PostProcessShader);
	glUniform1i(glGetUniformLocation(m_PostProcessShader, "u_Scene"), 0);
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
        {ItemArt::Layer,ItemArt::Filename,false},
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
    const int side=1024,artLayers=int(sizeof(assets)/sizeof(assets[0])),totalLayers=kPhotoLayerCount;
    glGenTextures(1,&m_PhotoTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,totalLayers,0,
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
    int spriteLayer=0;
    int cachedAssets=0;
    bool loaded=true;
    for(const auto& asset:assets)
    {
        const int layer=asset.layer;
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
            glGenTextures(1,&m_AddressTextureArray);glBindTexture(GL_TEXTURE_2D_ARRAY,m_AddressTextureArray);
            glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,256,256,256,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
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
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,side,side,1,
            GL_BGRA,GL_UNSIGNED_BYTE,bytes.data());
    }
    if(loaded)
    {
        // Radial alpha shadow is generated once, then uses the same batch.
        std::vector<unsigned char> shadow(size_t(side)*side*4,0);
        for(int y=0;y<side;++y) for(int x=0;x<side;++x)
        {
            const float dx=(float(x)-side*0.5f)/(side*0.5f);
            const float dy=(float(y)-side*0.5f)/(side*0.5f);
            const float falloff=(std::max)(0.f,1.f-dx*dx-dy*dy);
            const size_t offset=(size_t(y)*side+x)*4;
            shadow[offset]=shadow[offset+1]=shadow[offset+2]=255;
            shadow[offset+3]=static_cast<unsigned char>(170.f*falloff*falloff);
        }
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,16,side,side,1,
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
    const auto& rig=m_PlayerRig;
    glDeleteVertexArrays(1,&rig.vao);
    const GLuint rigBuffers[]={rig.vertices,rig.indices,rig.palette};
    glDeleteBuffers(3,rigBuffers);
    if(rig.albedo) glDeleteTextures(1,&rig.albedo);
    if(rig.program) glDeleteProgram(rig.program);
	m_ProfileOutput.reset();
    for(auto& model:m_LivingGpu) {
        if(model.vao)glDeleteVertexArrays(1,&model.vao);
        if(model.vbo)glDeleteBuffers(1,&model.vbo);
        if(model.ebo)glDeleteBuffers(1,&model.ebo);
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
    if(m_BuildingAlbedoTexture)glDeleteTextures(1,&m_BuildingAlbedoTexture);
    if(m_BuildingSurfaceTexture)glDeleteTextures(1,&m_BuildingSurfaceTexture);
    if(m_ModelFallbackTexture)glDeleteTextures(1,&m_ModelFallbackTexture);
	if (m_DepthBuffer != 0) glDeleteRenderbuffers(1, &m_DepthBuffer);

    if(m_PlayerTextureArray!=0) glDeleteTextures(1,&m_PlayerTextureArray);
    if(m_FuturePropTextureArray!=0) glDeleteTextures(1,&m_FuturePropTextureArray);
    if(m_AddressTextureArray!=0) glDeleteTextures(1,&m_AddressTextureArray);
    if(m_PhotoTextureArray!=0) glDeleteTextures(1,&m_PhotoTextureArray);
    if(m_LandCoverTexture!=0) glDeleteTextures(1,&m_LandCoverTexture);
    if(m_SpriteTextureArray!=0) glDeleteTextures(1,&m_SpriteTextureArray);
	if (m_SceneTexture != 0) glDeleteTextures(1, &m_SceneTexture);

	if (m_SceneFrameBuffer != 0) glDeleteFramebuffers(1, &m_SceneFrameBuffer);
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
    glBindTexture(GL_TEXTURE_2D,m_SceneTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,width,height,0,GL_RGBA,GL_FLOAT,nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER,m_DepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,width,height);
    glBindRenderbuffer(GL_RENDERBUFFER,0);
    glBindTexture(GL_TEXTURE_2D,0);
    glViewport(0,0,width,height);
}
void Renderer::UploadWorldBackground(Background::RenderMesh mesh,float originX,float originY) {
    FlushBatch();
    if(!m_WorldBackground) {
        Background::RendererConfig config;
        if(GetFileAttributesW(L"Shaders/Background.vs")==INVALID_FILE_ATTRIBUTES) {
            wchar_t module[MAX_PATH]={};
            GetModuleFileNameW(nullptr,module,MAX_PATH);
            const std::wstring path(module);
            config.assetRoot=path.substr(0,path.find_last_of(L"\\\\/"));
            const std::wstring shaderDir=config.assetRoot+L"/Shaders";
            // Windows file streams open narrow paths in the active ANSI code page.
            char narrow[MAX_PATH]={};
            if(WideCharToMultiByte(CP_ACP,0,shaderDir.c_str(),-1,narrow,MAX_PATH,nullptr,nullptr))
                config.shaderDirectory=narrow;
        }
        m_WorldBackground.reset(new Background::BackgroundRenderer());
        m_WorldBackground->Initialize(m_WindowSizeX,m_WindowSizeY,config);
    }
    m_WorldBackground->SetMesh(std::move(mesh));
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
    bool surfaceReflections) {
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
    m_WorldBackground->RenderToTexture(viewCamera,DayLighting::At(hour),options);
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

void Renderer::BeginFrame(float elapsedSeconds)
{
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
	glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFrameBuffer);
	glViewport(0, 0, m_WindowSizeX, m_WindowSizeY);
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glClearColor(0.012f, 0.023f, 0.032f, 1.f);
    glDepthMask(GL_TRUE);glClearDepth(1.0);
	glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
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
    struct ImageRuntime {
        ULONG_PTR token=0;
        ImageRuntime() {Gdiplus::GdiplusStartupInput input;
            if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)
                throw std::runtime_error("Building material image decoder unavailable");}
        ~ImageRuntime() {if(token)Gdiplus::GdiplusShutdown(token);}
    } imageRuntime;
    const wchar_t* families[]={L"",L"concrete",L"painted_metal",L"brick",L"wood",L"roof",L"stone",L"bare_metal",L"gravel"};
    wchar_t executable[MAX_PATH]={};GetModuleFileNameW(nullptr,executable,MAX_PATH);
    std::wstring executableDir=executable;const auto slash=executableDir.find_last_of(L"\\/");
    if(slash!=std::wstring::npos)executableDir.resize(slash+1);
    const std::wstring roots[]={executableDir+L"Assets/Models/Materials/",L"Assets/Models/Materials/",
        L"SimpleGame/Assets/Models/Materials/",executableDir+L"../SimpleGame/Assets/Models/Materials/"};
    constexpr int side=1024,layers=9;
    std::array<float,256> linear={};
    for(int value=0;value<256;++value) {
        const float x=value/255.f;linear[value]=x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);
    }
    // Decode all layers before allocating GPU resources, so a damaged asset
    // cannot leave a partially initialized texture array marked as ready.
    std::array<std::vector<unsigned char>,layers> albedo,surface;
    for(int layer=0;layer<layers;++layer) {
        for(int map=0;map<2;++map) {
            auto& pixels=map?surface[layer]:albedo[layer];pixels.resize(side*side*4);
            if(layer==0) {
                for(size_t i=0;i<pixels.size();i+=4) {
                    pixels[i]=map?128:255;pixels[i+1]=map?128:255;
                    pixels[i+2]=map?128:255;pixels[i+3]=255;
                }
                continue;
            }
            std::unique_ptr<Gdiplus::Bitmap> bitmap;
            for(const auto& root:roots) {
                auto candidate=std::make_unique<Gdiplus::Bitmap>((root+families[layer]+(map?L"/normal_roughness.png":L"/basecolor.png")).c_str());
                if(candidate->GetLastStatus()==Gdiplus::Ok) {bitmap=std::move(candidate);break;}
            }
            if(!bitmap || bitmap->GetWidth()!=side || bitmap->GetHeight()!=side)
                throw std::runtime_error("Building PBR material missing or not 1024 square: layer "+std::to_string(layer));
            Gdiplus::BitmapData data={};Gdiplus::Rect rect(0,0,side,side);
            if(bitmap->LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok)
                throw std::runtime_error("Building PBR material decode failed");
            for(int y=0;y<side;++y) {
                const auto* source=static_cast<unsigned char*>(data.Scan0)+y*data.Stride;
                // LFBM v2 UV0 uses the same top-left image convention as GLB.
                auto* destination=pixels.data()+y*side*4;
                for(int x=0;x<side;++x) {
                    destination[4*x]=source[4*x+2];destination[4*x+1]=source[4*x+1];
                    destination[4*x+2]=source[4*x];destination[4*x+3]=source[4*x+3];
                }
            }
            bitmap->UnlockBits(&data);
        }
        double means[4]={};
        for(size_t p=0;p<albedo[layer].size();p+=4) {
            for(int c=0;c<3;++c)means[c]+=linear[albedo[layer][p+c]];
            means[3]+=surface[layer][p+2]/255.0;
        }
        for(int c=0;c<4;++c)m_BuildingTextureMeans[layer*4+c]=float(means[c]/(side*side));
    }
    for(int map=0;map<2;++map) {
        GLuint& texture=map?m_BuildingSurfaceTexture:m_BuildingAlbedoTexture;
        glGenTextures(1,&texture);glActiveTexture(GL_TEXTURE0+(map?kBuildingSurfaceTextureUnit:kBuildingAlbedoTextureUnit));
        glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
        glTexImage3D(GL_TEXTURE_2D_ARRAY,0,map?GL_RGBA8:GL_SRGB8_ALPHA8,side,side,layers,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        for(int layer=0;layer<layers;++layer)
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,side,side,1,GL_RGBA,GL_UNSIGNED_BYTE,(map?surface[layer]:albedo[layer]).data());
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    }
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

void Renderer::PrepareLivingModel(int id, const LivingBuildings::Model& model)
{
    auto& gpu=m_LivingGpu[id];
    if(gpu.vao) return;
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
            program.viewport=uniform("u_Viewport");
            program.origin=uniform("u_Origin");
            program.facing=uniform("u_Facing");
            program.pixelsPerMetre=uniform("u_PixelsPerMetre");
            program.rootDepth=uniform("u_RootDepth");
            program.sun=uniform("u_Sun");
            program.tint=uniform("u_Tint");
            program.sunStrength=uniform("u_SunStrength");program.sunColor=uniform("u_SunColor");program.ambient=uniform("u_Ambient");
            program.hasGroundColor=uniform("u_HasGroundColor");
            program.hasSunShadow=uniform("u_HasSunShadow");program.lightFromLocal=uniform("u_LightFromLocal");
            program.shadowBias=uniform("u_ShadowBias");program.time=uniform("u_Time");
            program.surfaceEffects=uniform("u_SurfaceEffects");
            program.skipPartOpacity=uniform("u_SkipPartOpacity");
            program.useDoorMotion=uniform("u_UseDoorMotion");
            glUseProgram(program.id);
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
        [](const LivingBuildings::Material& material){return material.textureLayer==9;});
    if(hasModelTexture) {
        // The image is an explicit sibling of the LFBM, so the same asset
        // lookup root that selected the mesh also selects its own texture.
        if(model.source.size()<5 || model.source.substr(model.source.size()-5)!=".lfbm")
            throw std::runtime_error("Model-specific building texture has no LFBM source");
        const auto path=model.source.substr(0,model.source.size()-5)+".basecolor.png";
        const std::wstring wide(path.begin(),path.end());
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
        std::vector<unsigned char> pixels(size_t(width)*height*4);
        Gdiplus::BitmapData data={};Gdiplus::Rect rect(0,0,INT(width),INT(height));
        if(bitmap.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok)
            throw std::runtime_error("Model-specific building texture decode failed: "+path);
        for(UINT y=0;y<height;++y) {
            const auto* source=static_cast<const unsigned char*>(data.Scan0)+ptrdiff_t(y)*data.Stride;
            auto* destination=pixels.data()+size_t(y)*width*4;
            for(UINT x=0;x<width;++x) {
                destination[x*4]=source[x*4+2];destination[x*4+1]=source[x*4+1];
                destination[x*4+2]=source[x*4];destination[x*4+3]=source[x*4+3];
            }
        }
        bitmap.UnlockBits(&data);
        glActiveTexture(GL_TEXTURE0+kModelBaseColorTextureUnit);
        glGenTextures(1,&gpu.basecolor);glBindTexture(GL_TEXTURE_2D,gpu.basecolor);
        glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,GLsizei(width),GLsizei(height),0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glGenerateMipmap(GL_TEXTURE_2D);
        glActiveTexture(GL_TEXTURE0);
    }
    struct GpuVertex {LivingBuildings::Vertex vertex;float part;float properties[12];};
    std::vector<GpuVertex> vertices;
    vertices.reserve(model.vertices.size());
    std::vector<GLuint> indices;
    indices.reserve(model.vertices.size());
    std::vector<unsigned> sorted;
    const auto* door=BuildingDoors::Get(id);
    for(unsigned part=0;part<model.parts.size();part++) {
        const auto& range=model.parts[part];
        if(range.collisionOnly) continue;
        gpu.hasInteriorOnly=gpu.hasInteriorOnly || range.interiorOnly;
        const auto& material=model.materials[range.material];
        // A negative attribute marks a possible moving part while keeping its
        // original index available to each shader's coverage lookup.
        const bool movingPart=door && part<door->partLeaf.size() && door->partLeaf[part]>=0;
        const float partAttribute=movingPart?-float(part+1):float(part);
        const size_t indexOffset=indices.size();
        indices.resize(indexOffset+range.count);
        sorted.resize(range.count);
        std::iota(sorted.begin(),sorted.end(),range.first);
        const auto compare=[&](unsigned a,unsigned b) {
            return std::memcmp(&model.vertices[a],&model.vertices[b],sizeof(LivingBuildings::Vertex));
        };
        std::sort(sorted.begin(),sorted.end(),[&](unsigned a,unsigned b) {return compare(a,b)<0;});
        const LivingBuildings::Vertex* previous=nullptr;
        // Only share bit-identical vertices within a part. The index stream
        // retains the original triangle order, winding, normals and coverage.
        for(unsigned v:sorted) {
            const auto& vertex=model.vertices[v];
            if(!previous || std::memcmp(previous,&vertex,sizeof(vertex))!=0) {
                vertices.push_back({vertex,partAttribute,{material.roughness,material.metallic,material.normalStrength,material.textureScale,
                    material.detailStrength,material.weathering,material.aoStrength,material.specularLevel,
                    float(material.textureLayer),float(material.mappingMode),float(material.flags),
                    material.name=="INFRASTRUCTURE_water"?1.f:0.f}});
                gpu.opaque=gpu.opaque && vertex.a==1.f;
                previous=&vertex;
            }
            indices[indexOffset+v-range.first]=GLuint(vertices.size()-1);
        }
    }
    glGenVertexArrays(1,&gpu.vao);glGenBuffers(1,&gpu.vbo);
    glBindVertexArray(gpu.vao);glBindBuffer(GL_ARRAY_BUFFER,gpu.vbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(GpuVertex),vertices.data(),GL_STATIC_DRAW);
    glGenBuffers(1,&gpu.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gpu.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(GLuint),indices.data(),GL_STATIC_DRAW);
    const int components[]={3,3,4,1,2,1,4,4,4};const size_t offsets[]={0,12,24,52,40,48,56,72,88};
    for(int a=0;a<9;a++) {
        glEnableVertexAttribArray(a);
        glVertexAttribPointer(a,components[a],GL_FLOAT,GL_FALSE,sizeof(GpuVertex),reinterpret_cast<void*>(offsets[a]));
    }
    gpu.indices=GLsizei(indices.size());
}

const Renderer::BuildingSunShadow* Renderer::PrepareBuildingSunShadow(int id,const LivingBuildings::Model& model,
    int facingX,int facingY,bool usePartOpacity,float doorProgress,const LivingBuildings::Bounds& bounds)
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
        const bool caster=!part.collisionOnly && !(material.flags&1u) && model.vertices[part.first].a>=.5f &&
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
    const auto direction=LivingBuildings::InverseRotate(CameraProjection::Unit(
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
    glBindVertexArray(m_LivingGpu[id].vao);
    glDrawElements(GL_TRIANGLES,m_LivingGpu[id].indices,GL_UNSIGNED_INT,nullptr);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,oldDraw);glBindFramebuffer(GL_READ_FRAMEBUFFER,oldRead);
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    entry.model=id;entry.facingX=facingX;entry.facingY=facingY;entry.sun=sun;entry.casterMask=mask;entry.lastUsed=m_BuildingShadowClock;
    entry.doorProgress=doorProgress;
    ++m_BuildingLightingStats.shadowMapsRendered;m_BuildingLightingStats.shadowCasterTriangles+=casterTriangles;
    ++m_DrawCallsThisFrame;m_TriangleInstancesThisFrame+=m_LivingGpu[id].indices/3;
    return &entry;
}

bool Renderer::DrawLivingModel(int id,float sx,float sy,int facingX,int facingY,
    CameraProjection::Point player,LivingBuildings::Visibility visibility)
{
    if(std::abs(facingX)+std::abs(facingY)!=1) return false;
    const auto* model=LivingBuildings::Get(id);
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
    const float originX=px+(sx-px)*m_ObjectScale,originY=py+(sy-py)*m_ObjectScale;
    const float pixelsPerMetre=WorldContent::kPixelsPerMetre*m_ObjectScale;
    static const auto frame=CameraProjection::Fixed35();
    const auto& lo=drawBounds.minimum;
    const auto& hi=drawBounds.maximum;
    const auto center=LivingBuildings::Rotate({(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f},facingX,facingY);
    const bool castsShadow=m_WorldShadows && m_WorldSunStrength>.01f && m_WorldSun.z>.05f;
    const float shadowReach=castsShadow?hi.z*(std::abs(m_WorldSun.x)+std::abs(m_WorldSun.y))/m_WorldSun.z:0.f;
    const float horizontalRadius=(hi.x-lo.x+hi.y-lo.y)*.5f+shadowReach;
    const float verticalRadius=frame.up.x*horizontalRadius+frame.up.z*(hi.z-lo.z)*.5f;
    // Both ground axes have the same projection magnitude for the four facings.
    // Include a pixel of slack for floating-point differences from the shader.
    if(std::abs(originX+CameraProjection::Dot(center,frame.right)*pixelsPerMetre)>
        width*.5f+horizontalRadius*frame.right.x*std::abs(pixelsPerMetre)+1.f ||
        std::abs(originY+CameraProjection::Dot(center,frame.up)*pixelsPerMetre)>
        height*.5f+verticalRadius*std::abs(pixelsPerMetre)+1.f) {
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
    const auto eye=LivingBuildings::InverseRotate(frame.eye,facingX,facingY);
    m_BuildingSightlines.clear();
    auto addSightline=[&](CameraProjection::Point p) {
        p=LivingBuildings::InverseRotate(p,facingX,facingY);
        if(LivingBuildings::Occludes(drawBounds,p,eye) ||
           LivingBuildings::Occludes(drawBounds,{p.x,p.y,p.z-.65f},eye)) m_BuildingSightlines.push_back(p);
    };
    addSightline(player);
    for(const auto& offset:m_ActorSightlines) addSightline({player.x+offset.x,player.y+offset.y,player.z+offset.z});
    const bool hasVisibilityFilter=gpu.hasInteriorOnly || visibility.activeFloor>=0 || visibility.hideRoof || visibility.hiddenRoles!=0;
    bool usePartOpacity=false;
    m_LivingStats.parts+=unsigned(model->parts.size());
    if(useDoorMotion) m_DoorMotion.resize(model->parts.size());
    if(!m_BuildingSightlines.empty() || hasVisibilityFilter || useDoorMotion) {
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
            LivingBuildings::Bounds posed;
            const bool moves=useDoorMotion && i<door->partLeaf.size() && door->partLeaf[i]>=0;
            if(moves) {
                const auto motion=BuildingDoors::PartTransform(id,i,doorProgress);
                m_DoorMotion[i]={{motion.cosine,motion.sine,motion.offset.x,motion.offset.y,
                    motion.offset.z,0.f,0.f,0.f}};
                posed=DoorPosedBounds(part.bounds,motion);
            }
            float alpha=LivingBuildings::PartVisible(part,visibility)?1.f:0.f;
            for(const auto& actor:m_BuildingSightlines) {
                if(alpha<1.f) break;
                alpha=LivingBuildings::PartOpacity(part,visibility,actor,eye,moves?&posed:nullptr);
            }
            m_LivingOpacity.push_back(alpha);
            if(alpha==0.f) ++m_LivingStats.hiddenParts;
            else if(alpha<1.f) ++m_LivingStats.fadedParts;
            usePartOpacity=usePartOpacity || alpha<1.f;
        }
    }
    if(useDoorMotion) {
        glBindBuffer(GL_TEXTURE_BUFFER,m_DoorMotionBuffer);
        glBufferData(GL_TEXTURE_BUFFER,m_DoorMotion.size()*sizeof(m_DoorMotion.front()),m_DoorMotion.data(),GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0+kDoorMotionTextureUnit);
        glBindTexture(GL_TEXTURE_BUFFER,m_DoorMotionTexture);
    }
    const auto& program=gpu.opaque && !usePartOpacity?m_LivingOpaqueProgram:m_LivingCoverageProgram;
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
    const auto* sunShadow=PrepareBuildingSunShadow(id,*model,facingX,facingY,usePartOpacity,doorProgress,drawBounds);
    if(m_VertexArrayState==VertexArrayState::Preserve) glBindFramebuffer(GL_FRAMEBUFFER,m_SceneFrameBuffer);
    if(castsShadow) {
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
        glBindVertexArray(gpu.vao);glDrawElements(GL_TRIANGLES,gpu.indices,GL_UNSIGNED_INT,nullptr);
        ++m_DrawCallsThisFrame;m_TriangleInstancesThisFrame+=gpu.indices/3;
    }
    glUseProgram(program.id);
    if(program.skipPartOpacity>=0) glUniform1i(program.skipPartOpacity,!usePartOpacity);
    glUniform1i(program.useDoorMotion,useDoorMotion);
    glUniform2f(program.viewport,width,height);
    glUniform2f(program.origin,originX,originY);
    glUniform2f(program.facing,float(facingX),float(facingY));
    glUniform1f(program.pixelsPerMetre,pixelsPerMetre);
    // Every ground origin uses one camera and elevation. Convert its projected
    // Y back to ground depth, preserving the same basis across separate meshes.
    glUniform1f(program.rootDepth,-frame.eye.y/frame.up.y*sy/WorldContent::kPixelsPerMetre);
    glUniform3f(program.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
    // The PBR pass already receives linear sun and sky radiance. The sprite
    // tint also contains daylight attenuation and would apply it a second time.
    glUniform3f(program.tint,1.f,1.f,1.f);
    glUniform1f(program.sunStrength,m_WorldSunStrength);
    glUniform3f(program.sunColor,m_WaterSunColor.x,m_WaterSunColor.y,m_WaterSunColor.z);
    glUniform3f(program.ambient,m_WaterAmbient.x,m_WaterAmbient.y,m_WaterAmbient.z);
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
    glBindVertexArray(gpu.vao);
    glDrawElements(GL_TRIANGLES,gpu.indices,GL_UNSIGNED_INT,nullptr);
    ++m_DrawCallsThisFrame;++m_LivingStats.models;
    m_LivingStats.triangles+=gpu.indices/3;
    m_TriangleInstancesThisFrame+=gpu.indices/3;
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
	m_Instances.push_back({ ax, ay, bx, by, cx, cy, ua,va,ub,vb,uc,vc,r,g,b,a,layer });
	++m_TriangleInstancesThisFrame;

	if (m_Instances.size() >= 32768)
	{
		FlushBatch();
	}
}

const std::vector<float>& Renderer::GetOrLoadCircleMesh(int segments)
{
	const auto existing = m_CircleMeshCache.find(segments);

	if (existing != m_CircleMeshCache.end())
	{
		++m_MeshCacheMemoryHits;
		return existing->second;
	}

	std::vector<float> points;
	const std::string filename = "MeshCache/circle_" + std::to_string(segments) + ".mesh";

	if (!LoadMeshCache(filename.c_str(), static_cast<std::size_t>(segments) * 2, &points))
	{
		points.reserve(static_cast<std::size_t>(segments) * 2);

		for (int index = 0; index < segments; ++index)
		{
			const float angle = 6.28318530718f * index / segments;
			points.push_back(cosf(angle));
			points.push_back(sinf(angle));
		}

		if (SaveMeshCache(filename.c_str(), points))
		{
			++m_MeshCacheWrites;
		}
	}
	else
	{
		++m_MeshCacheDiskHits;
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
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D_ARRAY,m_PlayerTextureArray);
    glUniform1i(m_SceneUniforms.playerNextFrame,m_PlayerNextFrame);
    glUniform1f(m_SceneUniforms.playerFrameBlend,m_PlayerBlend);
    glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,m_AddressTextureArray);
    glActiveTexture(GL_TEXTURE0);

	const bool preserveVao = m_VertexArrayState == VertexArrayState::Preserve;
	const auto queryStart = SubmissionStamp(profiling);
	GLint previousVao = 0;
	if (preserveVao) glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
	const auto queryEnd = preserveVao ? SubmissionStamp(profiling) : queryStart;
	glBindVertexArray(m_SceneVao);
	glBindBuffer(GL_ARRAY_BUFFER, m_InstanceVbo);
	const auto uploadStart = SubmissionStamp(profiling);
	glBufferData(GL_ARRAY_BUFFER, m_Instances.size() * sizeof(TriangleInstance), m_Instances.data(), GL_STREAM_DRAW);
	const auto drawStart = SubmissionStamp(profiling);
	glDrawArraysInstanced(GL_TRIANGLES, 0, 3, static_cast<GLsizei>(m_Instances.size()));
	const auto drawEnd = SubmissionStamp(profiling);
	++m_DrawCallsThisFrame;
	glBindVertexArray(previousVao);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	m_Instances.clear();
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

	const float averageInstanceUploadKib = averageInstances *
		static_cast<float>(sizeof(TriangleInstance)) / 1024.f;
	m_ProfileOutput->Submit({m_CurrentFrameSeconds, framesPerSecond, averageFrameMilliseconds,
		minimumFrameMilliseconds, maximumFrameMilliseconds, averageDrawCalls, averageSceneBatches,
		averageInstances, averageInstanceUploadKib, m_DrawCallsThisFrame, m_SceneBatchFlushesThisFrame,
		m_TriangleInstancesThisFrame, m_MeshCacheMemoryHits, m_MeshCacheDiskHits, m_MeshCacheWrites});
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

void Renderer::DrawGroundItem(int item,float x,float groundY)
{
    const auto art=WorldContent::GroundItem(item);
    if(art.cellSize>0.f) DrawItemIcon(item,x,groundY-art.bottomMargin*art.cellSize,art.cellSize);
}

void Renderer::DrawItemIcon(int item,float x,float y,float size)
{
    if(!m_PhotoAssetsReady || item<0 || item>=ItemArt::Count) return;
    const float left=float(item%ItemArt::Columns)/ItemArt::Columns,top=float(item/ItemArt::Columns)/ItemArt::Rows;
    const float right=left+1.f/ItemArt::Columns,bottom=top+1.f/ItemArt::Rows;
    const float corners[]={x-size*.5f,y,x+size*.5f,y,x+size*.5f,y+size,x-size*.5f,y+size};
    const float uv[]={left+.001f,bottom-.001f,right-.001f,bottom-.001f,right-.001f,top+.001f,left+.001f,top+.001f};
    DrawTexturedQuad(corners,uv,ItemArt::Layer,.97f,.985f,1.f,1.f);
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

	const std::vector<float>& points = GetOrLoadCircleMesh(segments);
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
    char modulePath[MAX_PATH]={};
    GetModuleFileNameA(nullptr,modulePath,MAX_PATH);
    std::string executableDir(modulePath);
    const size_t slash=executableDir.find_last_of("\\\\/");
    if(slash!=std::string::npos) executableDir.resize(slash+1);
    const std::string candidates[]={filename,executableDir+filename,
        executableDir+"..\\SimpleGame\\"+filename};
    std::ifstream file;
    for(const std::string& candidate:candidates)
    {
        file.open(candidate);
        if(file) break;
        file.clear();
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
    if(!m_PhotoAssetsReady || !m_AddressTextureArray) return;
    int key=number*2+int(available),slot;auto found=m_AddressSlots.find(key);
    if(found==m_AddressSlots.end()) {
        FlushBatch();if(m_AddressSlots.size()>=256) m_AddressSlots.clear();
        slot=int(m_AddressSlots.size());m_AddressSlots[key]=slot;auto bytes=m_AddressBase;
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
        Gdiplus::GdiplusShutdown(token);glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,m_AddressTextureArray);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,slot,256,256,1,GL_BGRA,GL_UNSIGNED_BYTE,bytes.data());glActiveTexture(GL_TEXTURE0);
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
    return glGetError()==GL_NO_ERROR;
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

bool Renderer::LoadPlayerModel()
{
    auto& rig=m_PlayerRig;
    rig.attempted=true;
    wchar_t module[MAX_PATH]={};
    GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring dir(module);
    dir.resize(dir.find_last_of(L"\\/")+1);
    std::ifstream input;
    const std::wstring filename=L"Assets/Models/Player/player_male.rig";
    for(const auto& path:{filename,dir+filename,L"SimpleGame/"+filename}) {
        input.open(path,std::ios::binary|std::ios::ate);
        if(input) break;
        input.clear();
    }
    struct Header {char magic[4];uint32_t vertices,indices,bones,samples,textureSide;};
    struct Vertex {float position[3],normal[3],uv[2];uint8_t joints[4];float weights[4];};
    static_assert(sizeof(Vertex)==52 && sizeof(Header)==24,"Player rig file layout");
    const auto bytes=input.tellg();
    Header h={};
    input.seekg(0);
    input.read(reinterpret_cast<char*>(&h),sizeof(h));
    if(!input || std::memcmp(h.magic,"PRG1",4) || !h.bones || h.bones>128 ||
        h.samples<2 || h.samples>120 || !h.vertices || h.vertices>500000 ||
        !h.indices || h.indices%3 || h.indices>1500000 || h.textureSide<4 || h.textureSide>2048)
        return false;
    const size_t matrixFloats=size_t(3)*h.samples*h.bones*16;
    const size_t colorBytes=size_t(h.textureSide)*h.textureSide*3;
    const size_t expected=sizeof(h)+h.vertices*sizeof(Vertex)+h.indices*sizeof(uint32_t)+
        matrixFloats*sizeof(float)+colorBytes;
    if(bytes!=std::streamoff(expected)) return false;
    std::vector<Vertex> vertices(h.vertices);
    std::vector<uint32_t> indices(h.indices);
    std::vector<unsigned char> colors(colorBytes);
    rig.clips.resize(matrixFloats);
    auto read=[&](auto& values) {
        input.read(reinterpret_cast<char*>(values.data()),values.size()*sizeof(values[0]));
    };
    read(vertices);read(indices);read(rig.clips);read(colors);
    if(!input || *std::max_element(indices.begin(),indices.end())>=h.vertices) return false;
    for(const auto& v:vertices) for(auto index:v.joints) if(index>=h.bones) return false;
    rig.program=CompileShaders("./Shaders/PlayerRig.vs","./Shaders/PlayerRig.fs");
    if(!rig.program) return false;
    glUseProgram(rig.program);
    auto uniform=[&](const char* name){return glGetUniformLocation(rig.program,name);};
    rig.viewport=uniform("viewport");rig.origin=uniform("origin");rig.yaw=uniform("yaw");
    rig.scale=uniform("pixelsPerMetre");rig.depth=uniform("rootDepth");rig.sun=uniform("sun");
    rig.tint=uniform("tint");rig.shadow=uniform("shadowPass");rig.sunStrength=uniform("sunStrength");
    glUniform1i(uniform("albedo"),0);
    glUniformBlockBinding(rig.program,glGetUniformBlockIndex(rig.program,"Pose"),0);
    rig.boneCount=h.bones;rig.samples=h.samples;rig.indexCount=h.indices;
    rig.pose.resize(h.bones*16);
    glGenBuffers(1,&rig.palette);
    glBindBuffer(GL_UNIFORM_BUFFER,rig.palette);
    glBufferData(GL_UNIFORM_BUFFER,128*16*sizeof(float),nullptr,GL_STREAM_DRAW);
    glGenVertexArrays(1,&rig.vao);glBindVertexArray(rig.vao);
    glGenBuffers(1,&rig.vertices);glBindBuffer(GL_ARRAY_BUFFER,rig.vertices);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STATIC_DRAW);
    glGenBuffers(1,&rig.indices);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,rig.indices);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(uint32_t),indices.data(),GL_STATIC_DRAW);
    for(GLuint i=0;i<5;i++) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,normal));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,uv));
    glVertexAttribIPointer(3,4,GL_UNSIGNED_BYTE,sizeof(Vertex),(void*)offsetof(Vertex,joints));
    glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,weights));
    glGenTextures(1,&rig.albedo);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,rig.albedo);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB8,h.textureSide,h.textureSide,0,GL_RGB,GL_UNSIGNED_BYTE,colors.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
    return true;
}

bool Renderer::DrawPlayerModel(float x,float ground,float elevation,int motion,int facing,
    float phase,bool outdoors,int previousMotion,float previousPhase,float transition)
{
    auto& rig=m_PlayerRig;
    if(rig.attempted && !rig.vao) return false;
    FlushBatch();
    GLint previousVao=0;
    if(m_VertexArrayState==VertexArrayState::Preserve) glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previousVao);
    if(!rig.attempted && !LoadPlayerModel()) {
        std::cerr<<"Player rig unavailable, using sprite fallback\n";
        return false;
    }
    DrawPlayerShadow(x,ground,WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres),false);
    FlushBatch();
    const auto stride=rig.pose.size();
    auto sampleClip=[&](int clip,float cycle,float mix) {
        const float sample=PlayerMotion::WrappedPhase(cycle)*rig.samples;
        const unsigned frame=unsigned(sample)%rig.samples;
        const float fraction=sample-std::floor(sample);
        const auto clipData=rig.clips.data()+clip*rig.samples*stride;
        const float* first=clipData+frame*stride;
        const float* next=clipData+(frame+1)%rig.samples*stride;
        for(size_t i=0;i<stride;i++) {
            const float posed=first[i]+(next[i]-first[i])*fraction;
            rig.pose[i]=mix==1.f?posed:rig.pose[i]+(posed-rig.pose[i])*mix;
        }
    };
    if(transition<1.f) sampleClip(previousMotion,previousPhase,1.f);
    sampleClip(motion,phase,transition);
    glBindBufferBase(GL_UNIFORM_BUFFER,0,rig.palette);
    glBufferSubData(GL_UNIFORM_BUFFER,0,stride*sizeof(float),rig.pose.data());
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,rig.albedo);
    glUseProgram(rig.program);glBindVertexArray(rig.vao);
    const auto camera=CameraProjection::Fixed35();
    const float width=ViewWidth(),height=ViewHeight();
    const float px=m_ObjectPivotX*width*.5f,py=m_ObjectPivotY*height*.5f;
    const float angle=-(1+facing)*.78539816339f; // local forward is -Y, facing zero is down-screen
    glUniform2f(rig.viewport,width,height);
    glUniform2f(rig.origin,px+(x-px)*m_ObjectScale,py+(ground-py)*m_ObjectScale);
    glUniform2f(rig.yaw,std::cos(angle),std::sin(angle));
    glUniform1f(rig.scale,WorldContent::kPixelsPerMetre*m_ObjectScale);
    glUniform1f(rig.depth,-camera.eye.y/camera.up.y*ground/WorldContent::kPixelsPerMetre-elevation/camera.eye.z);
    glUniform3f(rig.sun,m_WorldSun.x,m_WorldSun.y,m_WorldSun.z);
    glUniform3f(rig.tint,m_WorldTint.x,m_WorldTint.y,m_WorldTint.z);
    glUniform1f(rig.sunStrength,m_WorldSunStrength);
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);
    auto draw=[&](bool shadow) {
        glUniform1i(rig.shadow,shadow);
        glDrawElements(GL_TRIANGLES,rig.indexCount,GL_UNSIGNED_INT,nullptr);
        ++m_DrawCallsThisFrame;m_TriangleInstancesThisFrame+=rig.indexCount/3;
    };
    if(outdoors && m_WorldShadows && m_WorldSun.z>.03f && m_WorldSunStrength>.01f) {
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        draw(true);
    }
    glDisable(GL_BLEND);
    draw(false);
    glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);
    glBindVertexArray(previousVao);glBindBuffer(GL_ARRAY_BUFFER,0);
    return true;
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
    auto decodeCell=[&](Gdiplus::Bitmap& sheet,int col,int row,int index) {
        constexpr int columns=16,rows=8;
        const float cw=sheet.GetWidth()/float(columns),ch=sheet.GetHeight()/float(rows);
        Gdiplus::Bitmap cell(side,side,PixelFormat32bppARGB);
        { Gdiplus::Graphics g(&cell);g.Clear(Gdiplus::Color(0,0,0,0));
          g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
          g.DrawImage(&sheet,Gdiplus::RectF(0,0,float(side),float(side)),col*cw,row*ch,cw,ch,Gdiplus::UnitPixel); }
        Gdiplus::BitmapData data={};Gdiplus::Rect rect(0,0,side,side);
        if(cell.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&data)!=Gdiplus::Ok) {ok=false;return;}
        auto dst=frames.data()+size_t(index)*side*side*4;
        for(int y=0;y<side;++y) std::memcpy(dst+size_t(y)*side*4,static_cast<unsigned char*>(data.Scan0)+y*data.Stride,size_t(side)*4);
        cell.UnlockBits(&data);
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
        for(int direction=0;direction<8;++direction) for(int frame=0;frame<16;++frame) {
            const int index=state*8*kPlayerFramesPerDirection+
                direction*kPlayerFramesPerDirection+frame+(state==0?0:1);
            decodeCell(*sheet,frame,direction,index);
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
    for(int frame=0;frame<kPlayerLayerCount;++frame) {
        auto& mask=m_PlayerMasks[frame];mask.resize(4096);
        for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
            int ix=(std::min)(side-1,int((m_PlayerU0+(m_PlayerU1-m_PlayerU0)*(x+.5f)/64)*side));
            int iy=(std::min)(side-1,int((m_PlayerV0+(m_PlayerV1-m_PlayerV0)*(y+.5f)/64)*side));
            mask[y*64+x]=frames[(size_t(frame)*side*side+iy*side+ix)*4+3];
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
    FlushBatch();
    const int base=(state*8+direction)*kPlayerFramesPerDirection;
    m_PlayerFrame=base+frame;
    m_PlayerNextFrame=base+(state==PlayerMotion::Idle?(frame+1)%16:
        (frame>=16?1:frame+1));
    m_PlayerBlend=0.f;
}
void Renderer::SetPlayerAnimation(int state,int direction,float phase,float entryBlend)
{
    FlushBatch();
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
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_ActorDepth"),1);
    const float depthScale=displayHeight>0.f?WorldContent::ProjectedHeight(WorldContent::kPlayerHeightMetres)/displayHeight:1.f;
    glUniform3f(glGetUniformLocation(m_SolidShader,"u_ActorProjection"),rootDepth,
        scaledFoot*2.f/ViewHeight(),
        depthScale*frame.eye.z*ViewHeight()*.5f/(frame.up.z*WorldContent::kPixelsPerMetre*m_ObjectScale));
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);
}

void Renderer::EndActorDepth()
{
    FlushBatch();glDisable(GL_DEPTH_TEST);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_ActorDepth"),0);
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
