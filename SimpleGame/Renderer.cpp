#include "stdafx.h"
#include "Renderer.h"
#include "ScreenScale.h"
#include "PlayerAnimation.h"

#include <Windows.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

namespace
{
	const std::uint32_t kMeshCacheMagic = 0x4D534831;
	const std::uint32_t kMeshCacheVersion = 1;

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

Renderer::Renderer(int windowSizeX, int windowSizeY)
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

	m_LocalPositionLocation = glGetAttribLocation(m_SolidShader, "a_LocalPosition");
	m_TriangleALocation = glGetAttribLocation(m_SolidShader, "a_TriangleA");
	m_TriangleBLocation = glGetAttribLocation(m_SolidShader, "a_TriangleB");
	m_TriangleCLocation = glGetAttribLocation(m_SolidShader, "a_TriangleC");
	m_InstanceColorLocation = glGetAttribLocation(m_SolidShader, "a_InstanceColor");
    m_UvALocation=glGetAttribLocation(m_SolidShader,"a_UvA");
    m_UvBLocation=glGetAttribLocation(m_SolidShader,"a_UvB");
    m_UvCLocation=glGetAttribLocation(m_SolidShader,"a_UvC");
    m_TextureLayerLocation=glGetAttribLocation(m_SolidShader,"a_TextureLayer");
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
		m_LocalPositionLocation >= 0 && m_TriangleALocation >= 0 &&
		m_TriangleBLocation >= 0 && m_TriangleCLocation >= 0 &&
        m_InstanceColorLocation >= 0 && m_UvALocation >= 0 &&
        m_UvBLocation >= 0 && m_UvCLocation >= 0 &&
        m_TextureLayerLocation >= 0 && CreateFrameBuffer();
    if(m_Initialized) m_PhotoAssetsReady=LoadPhotoAssets();

	if (m_Initialized)
	{
		InitializeProfileLog();
	}

	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

bool Renderer::LoadPhotoAssets()
{
    const wchar_t* names[]={
        L"terrain-city-natural-v2.png",L"terrain-wilderness-natural-v2.png",
        L"building-residential-future-ruin.png",L"building-industrial-future-ruin.png",
        L"building-civic-future-ruin.png",L"street-props-future-ruin.png",
        L"building-variants-future-ruin.png",L"characters-future-ruin.png",
        L"world-items-cutout-future-ruin.png",L"infrastructure-future-ruin.png",L"special-sites-future-ruin.png",
        L"address-sign-street-v2.png",L"bridge-pier-future-ruin.png",
        L"street-variants-future-ruin.png",L"building-directional-home-future-ruin.png",
        L"building-directional-shop-future-ruin.png",L"terrain-variants-natural-v2.png",
        L"building-industrial-variants-future-ruin.png",
        L"building-notion-core-future-ruin.png",L"building-notion-civic-future-ruin.png",
        L"building-notion-public-future-ruin.png",L"building-notion-shops-future-ruin.png",L"nature-props-future-ruin.png",
        L"residential-houses-street-v3.png",L"residential-apartments-civilization-v2.png",L"retail-variants-future-ruin.png",L"civic-variants-future-ruin.png",L"industrial-light-civilization-v2.png",L"industrial-heavy-civilization-v2.png",L"utilities-variants-future-ruin.png",L"research-variants-future-ruin.png",L"public-variants-future-ruin.png",L"transport-variants-future-ruin.png",L"industrial-resources-future-ruin.png",L"street-furniture-future-ruin.png",L"nature-trees-future-ruin.png",L"transport-terminals-v2.png",L"transport-rail-v2.png",L"transport-harbors-v2.png",L"future-energy-v2.png",L"future-agriculture-v2.png",L"future-military-v2.png",L"future-mining-v2.png",L"future-campuses-v2.png",L"future-digital-v2.png",L"future-bridges-renewables-v2.png",L"resource-extraction-v2.png",L"resource-survival-v2.png",L"future-food-ecology-v2.png"};
    wchar_t modulePath[MAX_PATH]={};
    GetModuleFileNameW(nullptr,modulePath,MAX_PATH);
    std::wstring executableDir(modulePath);
    const size_t slash=executableDir.find_last_of(L"\\/");
    if(slash!=std::wstring::npos) executableDir.resize(slash+1);
    const std::wstring paths[]={executableDir+L"Assets\\",
        executableDir+L"..\\SimpleGame\\Assets\\",
        L"Assets\\",L"SimpleGame\\Assets\\"};
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok) return false;
    const int side=1024,artLayers=int(sizeof(names)/sizeof(names[0])),totalLayers=kPhotoLayerCount;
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
    bool loaded=true;
    for(int asset=0;asset<artLayers;++asset)
    {
        const int layer=asset<16?asset:asset+1;
        std::unique_ptr<Gdiplus::Bitmap> source;
        for(const std::wstring& root:paths)
        {
            auto candidate=std::make_unique<Gdiplus::Bitmap>((root+names[asset]).c_str());
            if(candidate->GetLastStatus()==Gdiplus::Ok)
            {
                source=std::move(candidate);
                break;
            }
        }
        if(!source) {std::wcerr<<L"Missing asset: "<<names[asset]<<L"\n";loaded=false;break;}
        Gdiplus::Bitmap canvas(side,side,PixelFormat32bppARGB);
        Gdiplus::Graphics graphics(&canvas);
        graphics.Clear(Gdiplus::Color(0,0,0,0));
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if((layer>=5 && layer<=10 || layer==13 || layer==14 || layer==15 || layer==18 || (layer>=19 && layer<kPhotoLayerCount)))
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
        std::vector<unsigned char> bytes(size_t(side)*side*4);
        for(int y=0;y<side;++y)
            std::memcpy(bytes.data()+size_t(y)*side*4,
                static_cast<const unsigned char*>(pixels.Scan0)+y*pixels.Stride,
                size_t(side)*4);
        canvas.UnlockBits(&pixels);
        const bool fourCellAtlas=(layer>=5 && layer<=10 || layer==13 ||
            layer==14 || layer==15 || layer==18 || (layer>=19 && layer<kPhotoLayerCount));
        if(layer>=2 && layer!=17)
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
        // All screen sprites use their visible pixels as the geometry.
        // This removes the transparent margin that made feet and walls float.
        if(layer>=2 && layer!=17)
        {
            const int regions=(layer>=5 && layer<=10 || layer==13 || layer==14 || layer==15 || layer==18 || (layer>=19 && layer<kPhotoLayerCount))?4:1;
            for(int quadrant=0;quadrant<regions;++quadrant)
            {
                const int rx=(layer>=5 && layer<=10 || layer==13 || layer==14 || layer==15 || layer==18 || (layer>=19 && layer<kPhotoLayerCount))?(quadrant%2)*512:0;
                const int ry=(layer>=5 && layer<=10 || layer==13 || layer==14 || layer==15 || layer==18 || (layer>=19 && layer<kPhotoLayerCount))?(quadrant/2)*512:0;
                const int span=(layer>=5 && layer<=10 || layer==13 || layer==14 || layer==15 || layer==18 || (layer>=19 && layer<kPhotoLayerCount))?512:side;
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
    if(loaded) m_PlayerAnimationReady=LoadPlayerAnimation();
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
	if (m_ProfileLog.is_open()) m_ProfileLog.close();
	if (m_DepthBuffer != 0) glDeleteRenderbuffers(1, &m_DepthBuffer);

    if(m_PlayerTextureArray!=0) glDeleteTextures(1,&m_PlayerTextureArray);
    if(m_AddressTextureArray!=0) glDeleteTextures(1,&m_AddressTextureArray);
    if(m_PhotoTextureArray!=0) glDeleteTextures(1,&m_PhotoTextureArray);
    if(m_SpriteTextureArray!=0) glDeleteTextures(1,&m_SpriteTextureArray);
	if (m_SceneTexture != 0) glDeleteTextures(1, &m_SceneTexture);

	if (m_SceneFrameBuffer != 0) glDeleteFramebuffers(1, &m_SceneFrameBuffer);

	if (m_FullscreenVbo != 0) glDeleteBuffers(1, &m_FullscreenVbo);

	if (m_UnitTriangleVbo != 0) glDeleteBuffers(1, &m_UnitTriangleVbo);

	if (m_InstanceVbo != 0) glDeleteBuffers(1, &m_InstanceVbo);

	if (m_PostProcessShader != 0) glDeleteProgram(m_PostProcessShader);

	if (m_SolidShader != 0) glDeleteProgram(m_SolidShader);
}

void Renderer::SetObjectScale(float pivotX, float pivotY, float scale)
{
    m_ObjectPivotX=pivotX*2.f/float(m_WindowSizeX);
    m_ObjectPivotY=pivotY*2.f/float(m_WindowSizeY);
    m_ObjectScale=scale;
}

void Renderer::ResetObjectScale()
{
    m_ObjectScale=1.f;
}

void Renderer::BeginFrame(float elapsedSeconds)
{
    ResetObjectScale();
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
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::EndFrame()
{
	FlushBatch();
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, m_WindowSizeX, m_WindowSizeY);
	glDisable(GL_BLEND);
	glClear(GL_COLOR_BUFFER_BIT);
	glUseProgram(m_PostProcessShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, m_SceneTexture);
	glUniform1i(glGetUniformLocation(m_PostProcessShader, "u_Scene"), 0);
	const GLint position = glGetAttribLocation(m_PostProcessShader, "a_Position");
	glEnableVertexAttribArray(position);
	glBindBuffer(GL_ARRAY_BUFFER, m_FullscreenVbo);
	glVertexAttribPointer(position, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
	glDrawArrays(GL_TRIANGLES, 0, 6);
	++m_DrawCallsThisFrame;
	glDisableVertexAttribArray(position);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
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

	++m_SceneBatchFlushesThisFrame;

	glUseProgram(m_SolidShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_PhotoTextureArray);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_PhotoAssets"),0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D_ARRAY,m_SpriteTextureArray);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_SpriteAssets"),1);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_SpriteLayerOffset"),kSpriteLayerOffset);
    glUniform2f(glGetUniformLocation(m_SolidShader,"u_TerrainCamera"),m_TerrainCameraX,m_TerrainCameraY);
    glUniform2f(glGetUniformLocation(m_SolidShader,"u_Viewport"),float(m_WindowSizeX),float(m_WindowSizeY));
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D_ARRAY,m_PlayerTextureArray);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_PlayerAssets"),3);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_PlayerNextFrame"),m_PlayerNextFrame);
    glUniform1f(glGetUniformLocation(m_SolidShader,"u_PlayerFrameBlend"),m_PlayerBlend);
    glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,m_AddressTextureArray);
    glUniform1i(glGetUniformLocation(m_SolidShader,"u_AddressAssets"),2);
    glActiveTexture(GL_TEXTURE0);

	glBindBuffer(GL_ARRAY_BUFFER, m_UnitTriangleVbo);
	glEnableVertexAttribArray(m_LocalPositionLocation);
	glVertexAttribPointer(m_LocalPositionLocation, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glVertexAttribDivisor(m_LocalPositionLocation, 0);

	glBindBuffer(GL_ARRAY_BUFFER, m_InstanceVbo);
	glBufferData(GL_ARRAY_BUFFER, m_Instances.size() * sizeof(TriangleInstance), m_Instances.data(), GL_STREAM_DRAW);

	glEnableVertexAttribArray(m_TriangleALocation);
	glEnableVertexAttribArray(m_TriangleBLocation);
	glEnableVertexAttribArray(m_TriangleCLocation);
	glEnableVertexAttribArray(m_InstanceColorLocation);
    glEnableVertexAttribArray(m_UvALocation);
    glEnableVertexAttribArray(m_UvBLocation);
    glEnableVertexAttribArray(m_UvCLocation);
    glEnableVertexAttribArray(m_TextureLayerLocation);
	glVertexAttribPointer(m_TriangleALocation, 2, GL_FLOAT, GL_FALSE, sizeof(TriangleInstance),
		reinterpret_cast<const void*>(offsetof(TriangleInstance, ax)));
	glVertexAttribPointer(m_TriangleBLocation, 2, GL_FLOAT, GL_FALSE, sizeof(TriangleInstance),
		reinterpret_cast<const void*>(offsetof(TriangleInstance, bx)));
	glVertexAttribPointer(m_TriangleCLocation, 2, GL_FLOAT, GL_FALSE, sizeof(TriangleInstance),
		reinterpret_cast<const void*>(offsetof(TriangleInstance, cx)));
	glVertexAttribPointer(m_InstanceColorLocation, 4, GL_FLOAT, GL_FALSE, sizeof(TriangleInstance),
		reinterpret_cast<const void*>(offsetof(TriangleInstance, r)));
    glVertexAttribPointer(m_UvALocation,2,GL_FLOAT,GL_FALSE,sizeof(TriangleInstance),
        reinterpret_cast<const void*>(offsetof(TriangleInstance,ua)));
    glVertexAttribPointer(m_UvBLocation,2,GL_FLOAT,GL_FALSE,sizeof(TriangleInstance),
        reinterpret_cast<const void*>(offsetof(TriangleInstance,ub)));
    glVertexAttribPointer(m_UvCLocation,2,GL_FLOAT,GL_FALSE,sizeof(TriangleInstance),
        reinterpret_cast<const void*>(offsetof(TriangleInstance,uc)));
    glVertexAttribPointer(m_TextureLayerLocation,1,GL_FLOAT,GL_FALSE,sizeof(TriangleInstance),
        reinterpret_cast<const void*>(offsetof(TriangleInstance,layer)));
	glVertexAttribDivisor(m_TriangleALocation, 1);
	glVertexAttribDivisor(m_TriangleBLocation, 1);
	glVertexAttribDivisor(m_TriangleCLocation, 1);
	glVertexAttribDivisor(m_InstanceColorLocation, 1);
    glVertexAttribDivisor(m_UvALocation,1);
    glVertexAttribDivisor(m_UvBLocation,1);
    glVertexAttribDivisor(m_UvCLocation,1);
    glVertexAttribDivisor(m_TextureLayerLocation,1);

	glDrawArraysInstanced(GL_TRIANGLES, 0, 3, static_cast<GLsizei>(m_Instances.size()));
	++m_DrawCallsThisFrame;

	glVertexAttribDivisor(m_TriangleALocation, 0);
	glVertexAttribDivisor(m_TriangleBLocation, 0);
	glVertexAttribDivisor(m_TriangleCLocation, 0);
	glVertexAttribDivisor(m_InstanceColorLocation, 0);
    glVertexAttribDivisor(m_UvALocation,0);
    glVertexAttribDivisor(m_UvBLocation,0);
    glVertexAttribDivisor(m_UvCLocation,0);
    glVertexAttribDivisor(m_TextureLayerLocation,0);
	glDisableVertexAttribArray(m_LocalPositionLocation);
	glDisableVertexAttribArray(m_TriangleALocation);
	glDisableVertexAttribArray(m_TriangleBLocation);
	glDisableVertexAttribArray(m_TriangleCLocation);
	glDisableVertexAttribArray(m_InstanceColorLocation);
    glDisableVertexAttribArray(m_UvALocation);
    glDisableVertexAttribArray(m_UvBLocation);
    glDisableVertexAttribArray(m_UvCLocation);
    glDisableVertexAttribArray(m_TextureLayerLocation);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	m_Instances.clear();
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

	std::cout << std::fixed << std::setprecision(1)
		<< "[프로파일] FPS: " << framesPerSecond
		<< " | Frame ms avg/min/max: " << averageFrameMilliseconds << "/"
		<< minimumFrameMilliseconds << "/" << maximumFrameMilliseconds
		<< " | Draw calls/frame: " << averageDrawCalls
		<< " | Last draw calls: " << m_DrawCallsThisFrame
		<< " | Scene batches/frame: " << averageSceneBatches
		<< " | Triangle instances/frame: " << averageInstances
		<< " | Cache M/D/W: " << m_MeshCacheMemoryHits << "/"
		<< m_MeshCacheDiskHits << "/" << m_MeshCacheWrites << "\n"
		<< std::defaultfloat;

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
	CreateDirectoryA("PerformanceLogs", nullptr);
	m_ProfileSessionId = std::to_string(GetTickCount64());

	std::ifstream existingLog("PerformanceLogs/render_profile_v1.csv", std::ios::binary | std::ios::ate);
	const bool needsHeader = !existingLog || existingLog.tellg() == std::streampos(0);
	m_ProfileLog.open("PerformanceLogs/render_profile_v1.csv", std::ios::out | std::ios::app);

	if (!m_ProfileLog)
	{
		std::cout << "[프로파일] CSV 로그 파일을 열 수 없습니다.\n";
		return;
	}

	if (needsHeader)
	{
		m_ProfileLog << "session_id,elapsed_seconds,fps,average_frame_ms,minimum_frame_ms,"
			<< "maximum_frame_ms,average_draw_calls,last_draw_calls,average_scene_batches,"
			<< "last_scene_batches,average_triangle_instances,last_triangle_instances,"
			<< "average_instance_upload_kib,mesh_cache_memory_hits,mesh_cache_disk_hits,"
			<< "mesh_cache_writes\n";
	}

	m_ProfileLog.flush();
}

void Renderer::AppendProfileSample(float framesPerSecond, float averageFrameMilliseconds,
	float minimumFrameMilliseconds, float maximumFrameMilliseconds, float averageDrawCalls,
	float averageInstances, float averageSceneBatches)
{
	if (!m_ProfileLog.is_open()) return;

	const float averageInstanceUploadKib = averageInstances *
		static_cast<float>(sizeof(TriangleInstance)) / 1024.f;
	m_ProfileLog << std::fixed << std::setprecision(3)
		<< m_ProfileSessionId << "," << m_CurrentFrameSeconds << ","
		<< framesPerSecond << "," << averageFrameMilliseconds << ","
		<< minimumFrameMilliseconds << "," << maximumFrameMilliseconds << ","
		<< averageDrawCalls << "," << m_DrawCallsThisFrame << ","
		<< averageSceneBatches << "," << m_SceneBatchFlushesThisFrame << ","
		<< averageInstances << "," << m_TriangleInstancesThisFrame << ","
		<< averageInstanceUploadKib << "," << m_MeshCacheMemoryHits << ","
		<< m_MeshCacheDiskHits << "," << m_MeshCacheWrites << "\n";
	m_ProfileLog.flush();
}

void Renderer::DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a)
{
	if (!m_Initialized || !points || pointCount < 3) return;

	const float scaleX = 2.f / m_WindowSizeX;
	const float scaleY = 2.f / m_WindowSizeY;

	for (int index = 1; index < pointCount - 1; ++index)
	{
		SubmitTriangle(
			points[0] * scaleX, points[1] * scaleY,
			points[index * 2] * scaleX, points[index * 2 + 1] * scaleY,
			points[(index + 1) * 2] * scaleX, points[(index + 1) * 2 + 1] * scaleY,
			r, g, b, a);
	}
}

void Renderer::DrawTexturedQuad(const float* points,const float* uv,int layer,
    float r,float g,float b,float a)
{
    if(!m_Initialized || !m_PhotoAssetsReady || !points || !uv || layer<0 ||
        (layer>=kSpriteLayerOffset+kSpriteCellCount && (layer<512 || layer>=768) &&
            (layer<1024 || layer>=1024+kPlayerLayerCount))) return;
    const float scaleX=2.f/m_WindowSizeX,scaleY=2.f/m_WindowSizeY;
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
       layer<0 || (layer>1 && layer!=17) || edgeMask<0 || edgeMask>15) return;
    const float scaleX=2.f/m_WindowSizeX,scaleY=2.f/m_WindowSizeY;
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
    float width,float height,float tint,float alpha,bool mirror)
{
    if(!m_PhotoAssetsReady || layer<2 || layer==16 ||
       layer==17 || layer>=kPhotoLayerCount || quadrant<0 || quadrant>=4 || width<=0.f || height<=0.f) return;
    const SpriteBounds& region=m_SpriteBounds[layer][quadrant];
    if(!region.valid) return;
    if(layer!=16) {
        // New silhouettes retain their source proportions inside the existing
        // parcel envelope; a bungalow must not stretch into a tower.
        const float aspect=(region.u1-region.u0)/(region.v1-region.v0);
        if(width>height*aspect) width=height*aspect;
        else height=width/aspect;
    }
    const float corners[]={centerX-width*0.5f,groundY,
        centerX+width*0.5f,groundY,
        centerX+width*0.5f,groundY+height,
        centerX-width*0.5f,groundY+height};
    const float left=mirror?region.u1:region.u0;
    const float right=mirror?region.u0:region.u1;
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
	const float scaleX = 2.f / m_WindowSizeX;
	const float scaleY = 2.f / m_WindowSizeY;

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

GLuint Renderer::CompileShaders(const char* filenameVS, const char* filenameFS) const
{
	std::string vertexSource;
	std::string fragmentSource;

	if (!ReadFile(filenameVS, &vertexSource) || !ReadFile(filenameFS, &fragmentSource)) return 0;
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
    if(layer<0 || layer>=kPhotoLayerCount || q<0 || q>3) return false;
    const auto& b=m_SpriteBounds[layer][q];const auto& mask=m_AlphaMasks[layer][q];
    const auto& actor=m_PlayerAnimationReady?m_PlayerMasks[m_PlayerFrame]:m_AlphaMasks[7][0];
    const auto& nextActor=m_PlayerAnimationReady?m_PlayerMasks[m_PlayerNextFrame]:m_AlphaMasks[7][0];
    auto ab=m_SpriteBounds[7][0];
    if(m_PlayerAnimationReady) {ab.u0=m_PlayerU0;ab.u1=m_PlayerU1;ab.v0=m_PlayerV0;ab.v1=m_PlayerV1;}
    if(!b.valid || !ab.valid || mask.empty() || actor.empty()) return false;
    float ratio=(b.u1-b.u0)/(b.v1-b.v0);
    if(w>h*ratio) w=h*ratio;else h=w/ratio;
    float aw=WorldContent::kHumanSpriteWidth,ah=WorldContent::kPlayerScreenHeight,ar=(ab.u1-ab.u0)/(ab.v1-ab.v0);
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
    auto loadSheet=[&](const std::wstring& name)->std::unique_ptr<Gdiplus::Bitmap> {
        std::unique_ptr<Gdiplus::Bitmap> sheet;
        // In a source checkout, prefer the freshly baked atlas over a stale
        // copy left beside a Debug or x64/Debug executable. Packaged builds
        // still load their own Assets directory.
        for(const auto& root:{dir+L"..\\SimpleGame\\Assets\\",
            dir+L"..\\..\\SimpleGame\\Assets\\",dir+L"Assets\\",
            std::wstring(L"SimpleGame\\Assets\\"),std::wstring(L"Assets\\")}) {
            auto candidate=std::make_unique<Gdiplus::Bitmap>((root+name).c_str());
            if(candidate->GetLastStatus()==Gdiplus::Ok) {
                std::wcout<<L"Player atlas: "<<(root+name)<<std::endl;
                sheet=std::move(candidate);break;
            }
        }
        return sheet;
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
        auto sheet=loadSheet(names[state]);
        if(!sheet || sheet->GetWidth()!=16*side || sheet->GetHeight()!=8*side) {
            std::cerr<<"Missing or invalid player rig sheet "<<state<<"\n";ok=false;break;
        }
        std::cout<<"Player rig state "<<state<<" decoding"<<std::endl;
        for(int direction=0;direction<8;++direction) for(int frame=0;frame<16;++frame) {
            const int index=state*8*kPlayerFramesPerDirection+
                direction*kPlayerFramesPerDirection+frame+(state==0?0:1);
            decodeCell(*sheet,frame,direction,index);
        }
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
    const int base=(state*8+direction)*kPlayerFramesPerDirection;
    m_PlayerFrame=base+frame;
    m_PlayerNextFrame=base+(state==PlayerMotion::Idle?(frame+1)%16:
        (frame>=16?1:frame+1));
    m_PlayerBlend=0.f;
}
void Renderer::SetPlayerAnimation(int state,int direction,float phase,float entryBlend)
{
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
void Renderer::DrawPlayerSprite(float cx,float ground,float height)
{
    if(!m_PlayerAnimationReady || m_PlayerFrame<0 || m_PlayerFrame>=kPlayerLayerCount) return;
    const float ratio=(m_PlayerU1-m_PlayerU0)/(m_PlayerV1-m_PlayerV0);
    float width=height*ratio;
    // A common root is preserved for every frame; airborne feet never reset the crop.
    ground-=height*(1.f-.94f)/(m_PlayerV1-m_PlayerV0);
    float p[]={cx-width*.5f,ground,cx+width*.5f,ground,cx+width*.5f,ground+height,cx-width*.5f,ground+height};
    float uv[]={m_PlayerU0,m_PlayerV1,m_PlayerU1,m_PlayerV1,m_PlayerU1,m_PlayerV0,m_PlayerU0,m_PlayerV0};
    // Flush the current depth layer, then apply this actor's frame blend to one quad.
    // Other sprites retain their own texture coordinates and draw order.
    FlushBatch();
    DrawTexturedQuad(p,uv,1024+m_PlayerFrame,.97f,.985f,1.f,1.f);
    FlushBatch();
}
