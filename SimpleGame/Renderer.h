#pragma once
#include "Backpack.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Dependencies\glew.h"
#include "DayLighting.h"
#include "BackgroundRenderer.h"
#include "WorldScale.h"
#include "WorldLayout.h"
#include "ModularBuildingModel.h"
#include "GuardMesh.h"

struct SubmissionProfile;

enum class WaterBody { River=2048, Coast=2049, World=2051 };

class Renderer
{
public:
	enum class VertexArrayState { Preserve, Owned };
	Renderer(int windowSizeX, int windowSizeY, VertexArrayState vertexArrayState = VertexArrayState::Preserve);
	~Renderer();

	bool IsInitialized() const;
	void Resize(int width,int height);
    void SetViewZoom(float zoom) {
        if(zoom>0.f) {m_StreetZoom=zoom;if(!m_InsideView) m_ViewZoom=zoom;}
    }
    bool ZoomInside(int direction) {
        if(!m_InsideView) return false;
        m_InteriorZoom=(std::max)(0,(std::min)(5,m_InteriorZoom+direction));
        return true;
    }
    bool SetInteriorView(float width,float height,bool reset) {
        if(reset) m_InteriorZoom=0;
        m_InsideView=true;
        const float fit=(std::min)(m_WindowSizeX*.93f/width,m_WindowSizeY*.74f/height);
        m_ViewZoom=(std::min)((std::max)(fit,6.f),fit*std::pow(1.42f,float(m_InteriorZoom)));
        return m_InteriorZoom>0;
    }
    bool EndInteriorView() {
        const bool wasInside=m_InsideView;
        m_InsideView=false;m_InteriorZoom=0;m_ViewZoom=m_StreetZoom;
        return wasInside;
    }
    void BlendViewZoom(float from,float t) { m_ViewZoom=from+(m_ViewZoom-from)*t; }
    void SetSiteLife(float wear,float occupied,float powered) {
        m_SiteWear=wear;m_Occupied=occupied;m_Powered=powered;
    }
    float ViewZoom() const { return m_ViewZoom; }
    float ViewWidth() const { return m_WindowSizeX/m_ViewZoom; }
    float ViewHeight() const { return m_WindowSizeY/m_ViewZoom; }
	void BeginFrame(float elapsedSeconds);
    void BeginInteriorLayer();
    // IDs identify one rendered frame, never inventory types or proximity ranks.
    enum class PickKind { Empty, Ground, Cache, Resident, Water, Door, Supply, Dropped, Furniture, Wreck, Backpack, Outlet, BenchOutput, EstateBag, Memorial, Transit };
    struct Pick { PickKind kind=PickKind::Empty; int index=-1; };
    void BeginPicking(const void* owner,int site,int floor,bool canPickBackpack);
    unsigned RegisterPick(PickKind kind,int index,bool inReach);
    void SetBatchPick(unsigned id);
    void TagLoot(unsigned pick,int item,float distance,float x,float y);
    Pick FocusedLoot(const void* owner,int site,int floor) const;
    void PreferDoorPrompt() { m_HideLootLabels=true; }
    int NearLootItem() const {return m_CloseItem;}
    Pick PickAt(const void* owner,int site,int floor,float screenX,float screenY) const;
    void SetPointer(double x,double y) {m_PointerX=x;m_PointerY=y;} // window fraction, top left origin
    void SetWorldLayout(WorldContent::LayoutVersion version);
	void EndFrame();
	void SetSubmissionProfile(SubmissionProfile* profile) { m_SubmissionProfile = profile; }
	void SetBackgroundGpuQueries(const GLuint* queries) { m_BackgroundGpuQueries = queries; }
	void SetWarmNearbyModels(bool enabled) { m_WarmNearbyModels = enabled; }
    void SetTerrainCamera(float x,float y,float halfHeight=WorldContent::kTileHalfHeightPixels) {
        m_TerrainCameraX=x;m_TerrainCameraY=y;m_TerrainHalfHeight=halfHeight;
        const float ratio=halfHeight/WorldContent::kTileHalfHeightPixels;
        m_TerrainHalfWidth=WorldContent::kTileHalfWidthPixels*ratio;
        m_TerrainGroundOffset=WorldContent::kCameraGroundOffsetPixels;
    }
    void WarmSceneAssets(bool home=false);
    void UploadWorldBackground(Background::RenderMesh mesh,float originX,float originY,Background::RenderMesh* previous=nullptr);
    void StageWorldBackground(Background::RenderMesh mesh);
    void AdvanceWorldBackgroundUpload();
    bool IsWorldBackgroundUploadReady() const;
    void CommitWorldBackground(float originX,float originY);
    void SetLandLighting(bool enabled) { m_LandLighting=enabled; }
    void DrawWorldBackground(const Background::RenderMesh* changedMesh,const CameraProjection::Camera& camera,float hour,
        bool surfaceReflections=false,DayLighting::Weather weather={});
    void DrawRain(DayLighting::Weather weather,float seconds);
    Background::RendererStats WorldBackgroundStats() const { return m_WorldBackground?m_WorldBackground->Stats():Background::RendererStats{}; }
    void SetWorldLight(const DayLighting::State& state);
    void ResetWorldLight() {m_WorldTint={1,1,1};m_Seasons={};m_WorldShadows=false;m_DetailedGroundShadows=false;}
    void SetDetailedGroundShadows(bool enabled) {m_DetailedGroundShadows=enabled;}
	void SetObjectScale(float pivotX, float pivotY, float scale);
	void ResetObjectScale();
	void DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a = 1.f);
	void DrawRect(float centerX, float centerY, float width, float height, float r, float g, float b, float a = 1.f);
	void DrawDiamond(float centerX, float centerY, float width, float height, float r, float g, float b, float a = 1.f);
	void DrawLine(float startX, float startY, float endX, float endY, float thickness, float r, float g, float b, float a = 1.f);
    void DrawGlow(float x,float y,float rx,float ry,float r,float g,float b,float alpha);
	void DrawCircle(float centerX, float centerY, float radius, int segments, float r, float g, float b, float a = 1.f);
    bool HasPhotoAssets() const { return m_PhotoAssetsReady; }
    bool HasLandCover(int firstX,int firstY,int side,unsigned seed) const;
    void SetLandCover(const unsigned char* weights,int firstX,int firstY,int side,unsigned seed);
    void DrawLandCoverQuad(const float* points);
    void DrawWaterQuad(const float* points,WaterBody body);
    void DrawCoastalGroundQuad(const float* points);
    void DrawRoadPaintQuad(const float* points,float r,float g,float b,float a);
    void DrawTexturedQuad(const float* points, const float* uv, int layer,
        float r = 1.f, float g = 1.f, float b = 1.f, float a = 1.f);
    // Edge bits follow the projected tile: +X, -Y, -X, +Y.
    void DrawTerrainQuad(const float* points, const float* uv, int layer,
        int edgeMask, float seed, float tint);
    void DrawSprite(int layer, int quadrant, float centerX, float groundY,
        float width, float height, float tint = 1.f, float alpha = 1.f,
        bool mirror = false, bool groundReflection = false);
    bool SpriteCoversPlayer(int layer,int quadrant,float cx,float ground,float width,float height,
        bool mirror,float px,float py) const;
    bool HasPlayerAnimation() const { return m_PlayerAnimationReady; }
    void SetPlayerAnimation(int state,int direction,int frame);
    void SetPlayerAnimation(int state,int direction,float phase,float entryBlend=1.f);
    void DrawPlayerSprite(float cx,float ground,float height,float groundHeightMetres=0,
        float red=.97f,float green=.985f,float blue=1.f);
    void BeginActorDepth(float ground,float elevation,float displayHeight=0.f);
    void EndActorDepth();
    void ClearActorSightlines() { m_ActorSightlines.clear(); }
    void AddActorSightline(CameraProjection::Point relativeToPlayer) { m_ActorSightlines.push_back(relativeToPlayer); }
    void DrawPlayerShadow(float cx,float ground,float height,bool castSunShadow=true);
    // Distances in metres along the lamp centreline for 17 slopes in [-.5,.5].
    float* BeamLimits() {return m_BeamLimits;}
    bool ShotOrigin(float& x,float& y) const {
        if(!m_HasShotOrigin) return false;
        x=m_ShotX;y=m_ShotY;return true;
    }
    CameraProjection::Point BeamHand() const {return m_BeamHand;}
    void SetHandTool(int item) {m_RightTool=item;}
    void SetGesture(int kind,float progress,unsigned take=0) {m_ArmAction=kind;m_ArmProgress=progress;m_ActionTake=take%3;}
    void SetClothing(int outfit,int wrap,bool lamp,unsigned pick=0,bool reduced=false) {
        m_ReducedActor=reduced;
        m_Garment=outfit;m_Bandage=wrap;m_Torch=lamp;m_RigPick=pick;m_RightTool=-1;
    }
    bool DrawPlayerModel(float x,float ground,float elevation,int motion,int facing,
        float phase,bool outdoors,int previousMotion=0,float previousPhase=0.f,float transition=1.f,
        BackpackMotion::Visual backpack={});
    bool DrawGroundBackpack(float x,float ground,float elevation,int facing,bool outdoors,float action=1.f);
    bool HasFutureProps() const {return m_FuturePropsReady;}
    void DrawFutureProp(int kind,int state,float cx,float ground,float width,float height,bool mirror=false,float alpha=1.f);
    void DrawAddressSprite(int number,bool available,float cx,float ground,float width,float height);
    struct RoomMark { float x,y,w,d,light; int textile=0; float floorZ=0.f; };
    bool UseCachedRoomMarks(unsigned seed,int key,int model) {
        m_RoomActive=m_RoomMap && key==m_RoomKey && seed==m_RoomSeed && model==m_RoomModel;
        return m_RoomActive;
    }
    void SetRoomMarks(unsigned seed,int key,int model,const std::vector<RoomMark>& marks);
    void ForgetRoomMarks() { m_RoomKey=-1; }
    void EndRoom() { m_RoomActive=false; }
    void DrawGuard(float x,float ground,float elevation,bool patrol,const GuardMesh::Pose& pose,unsigned pick,bool survey=false);
    void DrawSupply(int item,float x,float ground,float elevation=0.f,unsigned pick=0);
    void DrawStreetFixture(int item,float x,float ground,CameraProjection::Point viewer);
    void DrawTransit(float x,float y,float dx,float dy,bool occupied,int signal,float wheelAngle,float steering,unsigned pick);
    bool HasLivingModel(int id) const {return ModularBuildings::Get(id)!=nullptr;}
    bool DrawLivingModel(int id,float centerX,float groundY,int facingX,int facingY,
        CameraProjection::Point playerRelative,ModularBuildings::Visibility visibility={},unsigned pick=0);
    bool HasBuildingModel(int id) const {return ModularBuildings::Get(id)!=nullptr;}
    bool DrawBuildingModel(int id,float centerX,float groundY,int facingX,int facingY,
        CameraProjection::Point playerRelative,ModularBuildings::Visibility visibility={},unsigned pick=0) {
        return DrawLivingModel(id,centerX,groundY,facingX,facingY,playerRelative,visibility,pick);
    }
    struct LivingModelStats {unsigned models=0,parts=0,fadedParts=0,hiddenParts=0,triangles=0; double marksMs=0,meshMs=0;};
    LivingModelStats ModelStats() const {return m_LivingStats;}
    void DrawGroundShadow(float centerX, float centerY,
        float width, float height, float opacity);

private:
    friend struct RendererAssetTests;
    static const int kPhotoLayerCount=53, kSpriteCellCount=28, kSpriteLayerOffset=128;
    static const int kReflectionLayerOffset=12288;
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
	void InitializeUniforms();
	bool CreateVertexArrays();
	bool ReadFile(const char* filename, std::string* target) const;
	bool AddShader(GLuint shaderProgram, const char* shaderText, GLenum shaderType) const;
	GLuint CompileShaders(const char* filenameVS, const char* filenameFS, const char* fragmentDefine = nullptr) const;
	bool CreateFrameBuffer();
	void SubmitTriangle(float ax, float ay, float bx, float by, float cx, float cy,
        float r, float g, float b, float a,
        float ua = 0.f, float va = 0.f, float ub = 0.f, float vb = 0.f,
        float uc = 0.f, float vc = 0.f, float layer = -1.f);
	const std::vector<float>& CircleMesh(int segments);
	void FlushBatch();
	void LogFrameProfile();
	void InitializeProfileLog();
	void AppendProfileSample(float framesPerSecond, float averageFrameMilliseconds,
		float minimumFrameMilliseconds, float maximumFrameMilliseconds,
		float averageDrawCalls, float averageInstances, float averageSceneBatches);
	void DeleteGraphicsResources();
    bool LoadPhotoAssets();
    bool LoadPlayerAnimation();
    bool LoadPlayerModel();
    void LoadBackpackAction(const std::wstring& executableDirectory,unsigned strapBase,unsigned strapCount);
    void DeletePlayerModel();
    struct PlayerRig {
        GLuint vao=0, vertices=0, indices=0, palette=0, albedo=0, program=0;
        GLuint strapBuffer=0,strapPoses=0;
        GLint viewport=-1,origin=-1,yaw=-1,scale=-1,depth=-1,sun=-1,tint=-1,shadow=-1,sunStrength=-1;
        GLint clothes=-1,bodyLimit=0;
        GLint packMatrix=-1,poseMode=-1,strapFrame=-1,strapMix=-1,strapTranslation=-1;
        unsigned boneCount=0,samples=0,indexCount=0;
        unsigned bodyIndices=0,backpackShellIndices=0,actionSamples=0;
        unsigned strapBase=0,strapCount=0;
        unsigned jacketEnd=0,workEnd=0,bootsEnd=0,distantCount=0;
        std::array<float,3> backpackGroundOrigin{};
        GLenum indexType=GL_UNSIGNED_INT;
        bool attempted=false;
        std::vector<float> clips,pose,backpackAction;
    } m_PlayerRig;
    bool LoadFutureProps();
    void PrepareLivingModel(int id, const ModularBuildings::Model& model);
    void PrepareBuildingMaterials();
    struct LivingGpuModel {
        GLuint vao=0,vbo=0,ebo=0,materialBuffer=0,basecolor=0;
        GLsizei indices=0,exteriorIndices=0;
        unsigned interiorParts=0;
        bool opaque=true,exteriorOpaque=true;
        std::vector<GLsizei> exteriorCounts;
        std::vector<GLint> exteriorFirsts;
        std::vector<const void*> exteriorOffsets;
    };
    void DrawLivingMesh(const LivingGpuModel& mesh,bool exterior);
    GLuint m_RoomMap=0;
    unsigned m_RoomSeed=0;
    int m_RoomKey=-1,m_RoomModel=-1;
    bool m_RoomActive=false;
    float m_SiteWear=0,m_Occupied=0,m_Powered=0;
    float m_RoomExtent=1;
    struct LivingProgram {
        GLint room=-1,pick=-1,guard=-1,joints=-1,held=-1,wheelRoll=-1;
        GLuint id=0;
        GLint viewport=-1,origin=-1,facing=-1,pixelsPerMetre=-1,rootDepth=-1,sun=-1,tint=-1,skipPartOpacity=-1;
        GLint useDoorMotion=-1;
        GLint sunStrength=-1,sunColor=-1,ambient=-1,life=-1;
        GLint hasGroundColor=-1;
        GLint hasSunShadow=-1,lightFromLocal=-1,shadowBias=-1,time=-1,surfaceEffects=-1;
    };
    bool DrawMeshAt(int id,float sx,float sy,int facingX,int facingY,CameraProjection::Point player,
        ModularBuildings::Visibility visibility,float elevation,unsigned pick,const GuardMesh::Pose* pose=nullptr,
        float vehicleX=0.f,float vehicleY=0.f,float wheelAngle=0.f,float steering=0.f);
    std::array<LivingGpuModel,ModularBuildings::ModelCount+SupplyMesh::AssetCount+3> m_LivingGpu;
    LivingProgram m_LivingOpaqueProgram,m_LivingCoverageProgram;
    struct BuildingShadowProgram {GLuint id=0;GLint viewport=-1,origin=-1,facing=-1,pixelsPerMetre=-1,sun=-1,depth=-1,opacity=-1,skipPartOpacity=-1,useDoorMotion=-1;};
    BuildingShadowProgram m_BuildingShadowProgram;
    struct BuildingSunProgram {GLuint id=0;GLint lightFromLocal=-1,skipPartOpacity=-1,useDoorMotion=-1;};
    BuildingSunProgram m_BuildingSunProgram;
    struct BuildingSunShadow {
        GLuint texture=0;
        int model=-1,facingX=0,facingY=0;
        std::array<int,3> sun={};
        std::uint64_t casterMask=0,lastUsed=0;
        std::array<float,16> lightFromLocal={};
        float bias=0,doorProgress=0;
    };
    std::array<BuildingSunShadow,16> m_BuildingShadowCache;
    GLuint m_BuildingSunFramebuffer=0;
    std::uint64_t m_BuildingShadowClock=0;
    bool m_BuildingSunShadowsEnabled=true,m_BuildingSurfaceEffects=true;
    struct BuildingLightingStats {unsigned shadowMapsRendered=0,shadowCacheHits=0,shadowCasterTriangles=0;};
    BuildingLightingStats m_BuildingLightingStats;
    const BuildingSunShadow* PrepareBuildingSunShadow(int id,const ModularBuildings::Model& model,
        int facingX,int facingY,bool exterior,bool usePartOpacity,float doorProgress,const ModularBuildings::Bounds& bounds);
    void ClearBuildingShadowCache() {
        for(auto& entry:m_BuildingShadowCache) {entry.model=-1;entry.lastUsed=0;}
    }
    GLuint m_LivingPartBuffer=0,m_LivingPartTexture=0;
    GLuint m_DoorMotionBuffer=0,m_DoorMotionTexture=0;
    GLuint m_BuildingAlbedoTexture=0,m_BuildingSurfaceTexture=0,m_ModelFallbackTexture=0;
    std::array<float,36> m_BuildingTextureMeans={};
    bool m_BuildingGroundReady=false;
    std::vector<float> m_LivingOpacity;
    std::vector<CameraProjection::Point> m_ActorSightlines,m_BuildingSightlines;
    std::vector<std::array<float,8>> m_DoorMotion;
    LivingModelStats m_LivingStats;

	float m_TerrainCameraX=0.f,m_TerrainCameraY=0.f;
    float m_TerrainHalfHeight=WorldContent::kTileHalfHeightPixels;
    float m_TerrainHalfWidth=WorldContent::kTileHalfWidthPixels;
    float m_TerrainGroundOffset=WorldContent::kCameraGroundOffsetPixels;
    CameraProjection::Point m_WorldTint={1,1,1},m_WorldSun={.1f,.2f,1};
    float m_Rain=0.f;
    CameraProjection::Point m_Seasons{};
    CameraProjection::Point m_WaterAmbient={.30f,.34f,.39f},m_WaterSunColor={1.f,.96f,.87f};
    float m_WorldSunStrength=1;
    bool m_WorldShadows=false;
    bool m_DetailedGroundShadows=false;
    bool m_GroundReflectionReady=false;
    bool m_LandLighting=false;
    float m_LandLightBounds[4]={0,0,1,1};
    void PrepareTerrainRenderer();
    std::unique_ptr<Background::BackgroundRenderer> m_WorldBackground;
    void UpdateLandLightBounds(float originX,float originY);
	float m_ObjectPivotX = 0.f;
	float m_ObjectPivotY = 0.f;
	float m_ObjectScale = 1.f;
	bool m_Initialized = false;
	float m_ViewZoom=1.f,m_StreetZoom=1.f;
    bool m_InsideView=false;
    int m_InteriorZoom=0;
    unsigned int m_WindowSizeX = 0;
	unsigned int m_WindowSizeY = 0;
	GLuint m_InstanceVbo = 0;
	GLuint m_UnitTriangleVbo = 0;
	std::vector<TriangleInstance> m_Instances;
    bool m_BatchUsesSceneTextures=false;
    bool m_BatchUsesPlayerFrames=false;
    GLuint m_PhotoTextureArray = 0;
    GLuint m_LandCoverTexture = 0;
    int m_LandCoverX=0,m_LandCoverY=0,m_LandCoverSide=0;
    unsigned m_LandCoverSeed=0;
    WorldContent::LayoutVersion m_WorldLayout=WorldContent::LayoutVersion::Rebuild;
    GLuint m_SpriteTextureArray = 0;
    static constexpr int AddressPageLayers=16;
    std::array<GLuint,256/AddressPageLayers> m_AddressPages={};
    int m_AddressPage=0;
    GLuint m_PlayerTextureArray=0;
    GLuint m_FuturePropTextureArray=0;
    bool m_FuturePropsReady=false;
    bool m_PlayerAnimationReady=false;
    int m_PlayerFrame=0;
    int m_PlayerNextFrame=1;
    float m_PlayerBlend=0.f;
    float m_StandingSpriteHeight=.84f;
    float m_PlayerU0=.1f,m_PlayerU1=.9f,m_PlayerV0=.1f,m_PlayerV1=.94f;
    std::vector<unsigned char> m_PlayerMasks[kPlayerLayerCount];
    std::vector<unsigned char> m_AddressBase;
    std::unordered_map<int,int> m_AddressSlots;
    std::vector<unsigned char> m_AlphaMasks[kPhotoLayerCount][4];
    bool m_PhotoAssetsReady = false;
    struct SpriteBounds { float u0=0.f,v0=0.f,u1=1.f,v1=1.f; bool valid=false; int textureLayer=-1; };
    SpriteBounds m_SpriteBounds[kPhotoLayerCount][4];
    SpriteBounds m_FuturePropBounds[12];
    std::vector<unsigned char> m_FuturePropMasks[12];
	std::unordered_map<int, std::vector<float>> m_CircleMeshCache;
	GLuint m_FullscreenVbo = 0;
	const VertexArrayState m_VertexArrayState;
	SubmissionProfile* m_SubmissionProfile = nullptr;
	const GLuint* m_BackgroundGpuQueries = nullptr;
	bool m_WarmNearbyModels = false;
	GLuint m_SceneVao = 0;
	GLuint m_FullscreenVao = 0;
	GLuint m_SolidShader = 0;
	GLuint m_PostProcessShader = 0;
	struct SceneUniforms {
		GLint terrainCamera=-1, terrainHalfHeight=-1, terrainProjection=-1, useIsolatedGround=-1;
		GLint worldSun=-1, worldSunStrength=-1, waterAmbient=-1, waterSunColor=-1, rain=-1, seasons=-1;
		GLint viewport=-1, surfaceTime=-1, landCoverMapping=-1, hasLandLight=-1, landLightMapping=-1;
		GLint playerNextFrame=-1, playerFrameBlend=-1;
		GLint actorDepth=-1, actorProjection=-1;
	} m_SceneUniforms;
	GLuint m_SceneFrameBuffer = 0;
	GLuint m_SceneTexture = 0;
    GLuint m_PickTexture=0,m_LootAtlas=0;
    GLint m_LootHintLocation=-1;
    void BindLootLabels(bool hover);
    std::vector<unsigned char> m_LootRows;
    bool m_HideLootLabels=false;
    int m_CloseItem=-1;
    unsigned m_ClosePick=0;
    float m_CloseDistance=0,m_CloseX=0,m_CloseY=0;
    int m_Garment=0,m_Bandage=0;
    bool m_ReducedActor=false;
    unsigned m_RigPick=0;
    unsigned m_ActionTake=0;
    int m_ArmAction=0;
    float m_ArmProgress=0.f;
    bool m_Torch=false;
    float m_Beam[4]={};
    int m_RightTool=-1;
    bool m_DrawingHand=false;
    float m_HandYaw=0.f,m_HandTilt=0.f;
    bool m_HasShotOrigin=false;
    float m_ShotX=0.f,m_ShotY=0.f;
    CameraProjection::Point m_BeamHand{};
    float m_BeamLimits[17]={};
    GLint m_BeamLocation=-1,m_BeamLimitsLocation=-1;
    GLint m_BatchPickLocation=-1,m_PointerLocation=-1;
    unsigned m_BatchPick=0;
    const void* m_PickOwner=nullptr;
    int m_PickSite=-1,m_PickFloor=-1;
    double m_PointerX=-1,m_PointerY=-1;
    bool m_CanPickBackpack=false;
    std::vector<Pick> m_PickTargets;
    void ResizePickTexture();
	GLuint m_DepthBuffer = 0;
	std::uint32_t m_DrawCallsThisFrame = 0;
	std::uint32_t m_TriangleInstancesThisFrame = 0;
	std::uint32_t m_SceneBatchFlushesThisFrame = 0;
	std::uint64_t m_DrawCallsInProfileWindow = 0;
	std::uint64_t m_TriangleInstancesInProfileWindow = 0;
	std::uint64_t m_InstanceUploadBytesInProfileWindow = 0;
	std::uint64_t m_SceneBatchFlushesInProfileWindow = 0;
	std::uint32_t m_FramesInProfileWindow = 0;
	std::uint64_t m_MeshCacheMemoryHits = 0;
	std::uint32_t m_FrameTimeSamplesInProfileWindow = 0;
	float m_ProfileWindowStartSeconds = -1.f;
	float m_LastFrameStartSeconds = -1.f;
	float m_CurrentFrameSeconds = 0.f;
	float m_MinFrameSeconds = 0.f;
	float m_MaxFrameSeconds = 0.f;
	struct ProfileOutput;
	std::unique_ptr<ProfileOutput> m_ProfileOutput;
};
