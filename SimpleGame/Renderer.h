#pragma once

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "Dependencies\glew.h"

class Renderer
{
public:
	Renderer(int windowSizeX, int windowSizeY);
	~Renderer();

	bool IsInitialized() const;
	void BeginFrame(float elapsedSeconds);
	void EndFrame();
    void SetTerrainCamera(float x,float y) { m_TerrainCameraX=x; m_TerrainCameraY=y; }
	void SetObjectScale(float pivotX, float pivotY, float scale);
	void ResetObjectScale();
	void DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a = 1.f);
	void DrawRect(float centerX, float centerY, float width, float height, float r, float g, float b, float a = 1.f);
	void DrawDiamond(float centerX, float centerY, float width, float height, float r, float g, float b, float a = 1.f);
	void DrawLine(float startX, float startY, float endX, float endY, float thickness, float r, float g, float b, float a = 1.f);
	void DrawCircle(float centerX, float centerY, float radius, int segments, float r, float g, float b, float a = 1.f);
    bool HasPhotoAssets() const { return m_PhotoAssetsReady; }
    void DrawTexturedQuad(const float* points, const float* uv, int layer,
        float r = 1.f, float g = 1.f, float b = 1.f, float a = 1.f);
    // Edge bits follow the projected tile: +X, -Y, -X, +Y.
    void DrawTerrainQuad(const float* points, const float* uv, int layer,
        int edgeMask, float seed, float tint);
    // The visible alpha bounds, rather than the PNG canvas, touch groundY.
    void DrawSprite(int layer, int quadrant, float centerX, float groundY,
        float width, float height, float tint = 1.f, float alpha = 1.f,
        bool mirror = false);
    bool SpriteCoversPlayer(int layer,int quadrant,float cx,float ground,float width,float height,
        bool mirror,float px,float py) const;
    bool HasPlayerAnimation() const { return m_PlayerAnimationReady; }
    void SetPlayerAnimation(int state,int direction,int frame);
    void SetPlayerAnimation(int state,int direction,float phase,float entryBlend=1.f);
    void DrawPlayerSprite(float cx,float ground,float height);
    void DrawAddressSprite(int number,bool available,float cx,float ground,float width,float height);
    void DrawGroundShadow(float centerX, float centerY,
        float width, float height, float opacity);

private:
    friend struct RendererAssetTests;
    static const int kPhotoLayerCount=50, kSpriteCellCount=164, kSpriteLayerOffset=128;
    static const int kPlayerCellSize=192, kPlayerFramesPerDirection=17;
    static const int kPlayerLayerCount=3*8*kPlayerFramesPerDirection;
	struct TriangleInstance
	{
		float ax, ay;
		float bx, by;
		float cx, cy;
        float ua, va, ub, vb, uc, vc;
		float r, g, b, a, layer;
	};

	void Initialize(int windowSizeX, int windowSizeY);
	bool ReadFile(const char* filename, std::string* target) const;
	bool AddShader(GLuint shaderProgram, const char* shaderText, GLenum shaderType) const;
	GLuint CompileShaders(const char* filenameVS, const char* filenameFS) const;
	bool CreateFrameBuffer();
	void SubmitTriangle(float ax, float ay, float bx, float by, float cx, float cy,
        float r, float g, float b, float a,
        float ua = 0.f, float va = 0.f, float ub = 0.f, float vb = 0.f,
        float uc = 0.f, float vc = 0.f, float layer = -1.f);
	const std::vector<float>& GetOrLoadCircleMesh(int segments);
	void FlushBatch();
	void LogFrameProfile();
	void InitializeProfileLog();
	void AppendProfileSample(float framesPerSecond, float averageFrameMilliseconds,
		float minimumFrameMilliseconds, float maximumFrameMilliseconds,
		float averageDrawCalls, float averageInstances, float averageSceneBatches);
	void DeleteGraphicsResources();
    bool LoadPhotoAssets();
    bool LoadPlayerAnimation();

	float m_TerrainCameraX=0.f,m_TerrainCameraY=0.f;
	float m_ObjectPivotX = 0.f;
	float m_ObjectPivotY = 0.f;
	float m_ObjectScale = 1.f;
	bool m_Initialized = false;
	unsigned int m_WindowSizeX = 0;
	unsigned int m_WindowSizeY = 0;
	GLuint m_InstanceVbo = 0;
	GLuint m_UnitTriangleVbo = 0;
	std::vector<TriangleInstance> m_Instances;
	GLint m_LocalPositionLocation = -1;
	GLint m_TriangleALocation = -1;
	GLint m_TriangleBLocation = -1;
	GLint m_TriangleCLocation = -1;
	GLint m_InstanceColorLocation = -1;
    GLint m_UvALocation = -1;
    GLint m_UvBLocation = -1;
    GLint m_UvCLocation = -1;
    GLint m_TextureLayerLocation = -1;
    GLuint m_PhotoTextureArray = 0;
    GLuint m_SpriteTextureArray = 0;
    GLuint m_AddressTextureArray = 0;
    GLuint m_PlayerTextureArray=0;
    bool m_PlayerAnimationReady=false;
    int m_PlayerFrame=0;
    int m_PlayerNextFrame=1;
    float m_PlayerBlend=0.f;
    float m_PlayerU0=.1f,m_PlayerU1=.9f,m_PlayerV0=.1f,m_PlayerV1=.94f;
    std::vector<unsigned char> m_PlayerMasks[kPlayerLayerCount];
    std::vector<unsigned char> m_AddressBase;
    std::unordered_map<int,int> m_AddressSlots;
    std::vector<unsigned char> m_AlphaMasks[kPhotoLayerCount][4];
    bool m_PhotoAssetsReady = false;
    struct SpriteBounds { float u0=0.f,v0=0.f,u1=1.f,v1=1.f; bool valid=false; int textureLayer=-1; };
    SpriteBounds m_SpriteBounds[kPhotoLayerCount][4];
	std::unordered_map<int, std::vector<float>> m_CircleMeshCache;
	GLuint m_FullscreenVbo = 0;
	GLuint m_SolidShader = 0;
	GLuint m_PostProcessShader = 0;
	GLuint m_SceneFrameBuffer = 0;
	GLuint m_SceneTexture = 0;
	GLuint m_DepthBuffer = 0;
	std::uint32_t m_DrawCallsThisFrame = 0;
	std::uint32_t m_TriangleInstancesThisFrame = 0;
	std::uint32_t m_SceneBatchFlushesThisFrame = 0;
	std::uint64_t m_DrawCallsInProfileWindow = 0;
	std::uint64_t m_TriangleInstancesInProfileWindow = 0;
	std::uint64_t m_SceneBatchFlushesInProfileWindow = 0;
	std::uint32_t m_FramesInProfileWindow = 0;
	std::uint64_t m_MeshCacheMemoryHits = 0;
	std::uint64_t m_MeshCacheDiskHits = 0;
	std::uint64_t m_MeshCacheWrites = 0;
	std::uint32_t m_FrameTimeSamplesInProfileWindow = 0;
	float m_ProfileWindowStartSeconds = -1.f;
	float m_LastFrameStartSeconds = -1.f;
	float m_CurrentFrameSeconds = 0.f;
	float m_MinFrameSeconds = 0.f;
	float m_MaxFrameSeconds = 0.f;
	std::ofstream m_ProfileLog;
	std::string m_ProfileSessionId;
};
