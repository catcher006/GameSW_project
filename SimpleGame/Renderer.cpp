#include "stdafx.h"
#include "RendererInternal.h"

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

void Renderer::BeginFrame(float elapsedSeconds)
{
    m_HasShotOrigin=false;
    m_PickOwner=nullptr;
    m_BatchPick=0;
    m_PickTargets.clear();
    m_LootRows.clear();
    m_HideLootLabels=false;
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
    if(layer!=-2 && layer!=4096) {r*=m_WorldTint.x;g*=m_WorldTint.y;b*=m_WorldTint.z;}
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
