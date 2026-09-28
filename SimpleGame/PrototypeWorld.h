#pragma once
#include "PlayerAnimation.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "SceneGraph.h"
#include "AssetDevelopment.h"
#include "FacilityArtRules.h"

class Renderer;

class PrototypeWorld
{
public:
	PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight);
	PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight, uint32_t seed);
	uint32_t GetWorldSeed() const { return m_WorldSeed; }

	void Update(float deltaTime);
	void Render(float elapsedSeconds);
	void SetMoveKey(int direction, bool pressed);
    void SetRunKey(bool pressed) { m_RunHeld=pressed; }
	void Interact();
	void HelpResident();
	void ShareKnowledge();
	void PioneerKnowledge();
	void ShowVillage();
	void BroadcastSignal();
	void InspectFacility();
	void GatherResource();
	void ShowResources();
	void StoreResources();
	void CraftGatheringTool();
	void StudyFacility();
	void ReceiveMorse();
	void ShowJournal();
	void ShowLocation();
	void NextDialoguePage();
	void DismissDialogue();
	std::array<int,4> GetHudValues() const;
	std::wstring GetEquipmentText() const;
	void Pickup();
	void MeleeAttack();
	void RangedAttack();
	void Reload();
	const std::wstring& GetDialogueText() const;
	bool IsInspectionPanel() const { return m_InspectionPanel; }

private:
	friend struct WorldTerrainTests;
	friend struct WorldExplorationTests;
	enum class ItemType
	{
		Water,
		Food,
		MedKit,
		WeaponUpgrade,
		ExperienceChip,
	};

	struct ResidentNpc
	{
		float worldX;
		float worldY;
		bool isLegacy;
		int village=0;
		int role=0;
		int relationship=0;
		int personalKnowledge=0;
		int workDone=0;
		float goalX=0.f,goalY=0.f;
		float rethinkAt=0.f;
	};
	struct Village {
		int city=0,hubX=0,hubY=0,food=3,materials=0,improvements=0;
		int square=-1,storage=-1,kitchen=-1;
	};

	struct LootItem
	{
		ItemType type;
		float worldX;
		float worldY;
		bool collected;
	};

	static const int kWorldExtent = 1024;
	static const int kWorldSide = kWorldExtent * 2 + 1;
	enum class Terrain { Road, Bridge, Ruin, Rubble, Chasm, Water, Forest, Field, Mountain };
	struct City { int x, y, radius, firstDistrict, districtCount; };
    struct BuildingParcel {
        int x,y,facingX,facingY,roadDistance,appearance,zone,damage;
        WorldContent::DevelopmentStage developmentStage = WorldContent::DevelopmentStage::Ruined;
        int district=0,number=0;
    };
    struct BridgeSpan {
        float corners[8];
        bool approach;
    };
    struct StreetPropSpec {
        int layer,quadrant;
        float width,height,size;
        bool mirror;
        float lengthRadius,widthRadius;
    };
	Terrain GetTerrain(int x, int y) const;
	Terrain GetBaseTerrain(int x, int y) const;
	float RiverCenterAt(int x) const;
	float RiverHalfWidthAt(int x) const;
    float RiverCenterSmooth(float x) const;
    float RiverHalfWidthSmooth(float x) const;
    bool IsRiverWater(float x,float y) const;
	enum class SignCondition { Readable, Damaged, Missing };
	struct Facility
	{
		int x, y, district, number, type;
        WorldContent::DevelopmentStage developmentStage = WorldContent::DevelopmentStage::Ruined;
		SignCondition signCondition = SignCondition::Readable;
		bool exteriorClues = true;
		bool exteriorObserved = false;
		bool signRead = false;
		bool inspected = false;
		bool reported = false;
		bool studied = false;
		int inspections = 0;
		int resourceTaken = 0;
		float resourceReadyAt = 0.f;
	};
	struct ResourceRule { int item, stock, amount; float renewal; bool tool; };
	ResourceRule ResourceFor(int type) const;
	std::string ResourceStatus(const Facility& site) const;
	int ResourceLoad() const;
	std::array<int, 17> m_Resources = {{}};
	std::array<int, 17> m_StoredResources = {{}};
	bool m_HasGatheringTool = false;
	float m_WorldSeconds = 0.f;
	float m_GatherReadyAt = 0.f;
	void InitializeExploration();
	void RebuildSceneGraph();
	void SyncSceneActors();
	bool IsActorActive(ActorId id) const;
	int FindNearbyFacility() const;
	int FacilityAt(int x, int y) const;
	std::string FacilityAddress(const Facility& site) const;
	std::string FacilityName(const Facility& site) const;
	std::string FacilitySignText(const Facility& site) const;
	std::string FacilityTypeName(const Facility& site) const;
	std::string DistrictName(int district) const;
	std::string DirectionTo(float x, float y) const;
	std::string InspectionText(const Facility& site) const;
	void DrawFacility(const Facility& site, float x, float y);
	void DrawFacilitySign(const Facility& site);
    void DrawAddressSign(float x,float y,int number,bool available);
    std::string BuildingAddress(const BuildingParcel& parcel) const;
    int FindNearbyBuilding() const;
    void OpenInspectionText(const std::string& text);
	void RefreshLocation();
	std::vector<Facility> m_Facilities;
	std::vector<Village> m_Villages;
	int m_PublicKnowledge=0;
	int m_PlayerDiscovery=0;
	std::vector<ActorId> m_FacilityActors;
	std::vector<Terrain> m_Terrain;
	std::vector<unsigned char> m_RailTiles;
	std::vector<unsigned char> m_ProtectedRoads;
    struct RoadCorridor {int x,y,halfWidth,lanes;};
    std::vector<RoadCorridor> m_RoadCorridors;
    struct RoadPaintSegment {
        float x,y,halfWidth;
        bool alongX,nearJunction;
        int crossingDirection;
        bool junctionGuide=false;
    };
    std::vector<RoadPaintSegment> m_RoadPaintSegments;
    std::vector<unsigned char> m_RoadClasses; // 0 pedestrian, 1 street, 2 road, 3 avenue
	std::array<City, 10> m_Cities = {{}};
	int m_StartCity = 0;
	std::vector<int> m_FacilityCenters;
	std::vector<bool> m_FacilityFootprints;
    std::vector<BuildingParcel> m_Buildings;
    std::vector<int> m_BuildingCenters;
    std::vector<unsigned char> m_BuildingFootprints;
    std::vector<unsigned char> m_BuildingAccess;
    std::vector<unsigned char> m_FacilityAccess;
    std::vector<unsigned char> m_SidewalkTiles;
    std::vector<unsigned char> m_CrosswalkTiles;
    std::vector<unsigned char> m_UrbanZones;
    std::vector<unsigned char> m_BridgeRunTiles;
    std::vector<BridgeSpan> m_BridgeSpans;
    std::vector<unsigned char> m_StreetPropTiles;
	std::array<int, 5> m_Knowledge = {{1, 0, 0, 0, 0}};
	bool m_KnowsMorse = false;
	bool m_KnowsEnglish = false;
	int m_RadioCount = 0;
	int m_MorseCount = 0;
	int m_JournalIndex = 0;
	float m_LocationTimer = 0.f;
	std::string m_LocationText;
	bool CanWalk(float x, float y) const;
	float Noise(int x, int y, int salt) const;
	bool IsChunkActive(int tileX, int tileY) const;
	int FindNearbyResident() const;
	int FindNearbyItem() const;
	bool IsNearWeaponShop() const;
	bool IsBossInRange(float range) const;
	void AddCombatExperience(float amount);
	void AddSurvivalExperience(float amount);
	void DamageBoss(float damage, const char* action);
	float PerspectiveScale(float worldX, float worldY) const;
	void WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const;
	void DrawGround();
	void DrawTerrainDecoration(int x, int y, float screenX, float screenY);
	void DrawLandscapeLandmark(int kind, float screenX, float screenY);
	void DrawUrbanDebris(int x, int y, float screenX, float screenY, bool tree);
	bool FindBuildingFrontage(int tileX, int tileY, int* facingX, int* facingY, int* distance) const;
    int BuildingAt(int tileX,int tileY) const;
	void DrawBuildingFootpath(int tileX, int tileY, int facingX, int facingY, int distance);
	void DrawBuilding(int tileX, int tileY, float screenX, float screenY);
    bool StreetPropAt(int tileX,int tileY,StreetPropSpec* result) const;
	void DrawStreetProp(int tileX, int tileY, float screenX, float screenY, float elapsedSeconds);
	void DrawCharacter(float screenX, float screenY, bool legacy, bool moving, bool player = false);
	void DrawLevelObject(int kind, int index, float elapsedSeconds);
	void DrawHud(float elapsedSeconds);
	void PrintGeneratedNpcDialogue();
	void SetDialogue(const std::string& utf8Text);

	uint32_t m_WorldSeed = 0;
	int m_StartX = 0, m_StartY = 0;
	Renderer* m_Renderer = nullptr;
	SceneGraph m_SceneGraph;
	ActorId m_PlayerActor = 0;
	ActorId m_WeaponShopActor = 0;
	ActorId m_BossActor = 0;
	std::vector<ActorId> m_ResidentActors;
	std::array<ActorId, 8> m_LootActors = {{}};
	int m_WindowWidth = 0;
	int m_WindowHeight = 0;
	float m_PlayerX = 0.f;
	float m_PlayerY = 0.f;
	float m_CameraX = 0.f;
	float m_CameraY = 0.f;
	float m_Health = 100.f;
	float m_Stamina = 100.f;
	float m_Thirst = 74.f;
	float m_Contamination = 8.f;
	float m_ExerciseDistance = 0.f;
	float m_CombatExperience = 0.f;
	float m_SurvivalExperience = 0.f;
	int m_CombatLevel = 1;
	int m_SurvivalLevel = 1;
	int m_Ammo = 0;
	int m_AmmoReserve = 0;
	int m_WeaponUpgradeLevel = 0;
	bool m_HasKnife = false;
	bool m_HasGun = false;
	bool m_Reloading = false;
	float m_ReloadRemaining = 0.f;
	float m_BossHealth = 260.f;
	float m_BossAttackCooldown = 0.f;
	bool m_BossDefeated = false;
	bool m_MoveLeft = false;
	bool m_MoveRight = false;
	bool m_MoveUp = false;
	bool m_MoveDown = false;
	bool m_PlayerMoving = false;
    bool m_RunHeld=false;
    int m_PlayerFacing=0;
    PlayerMotion::State m_PlayerMotion=PlayerMotion::Idle;
    float m_PlayerGaitPhase=0.f;
    float m_PlayerEntryDistance=0.f;
	float m_InteractionPulse = 0.f;
	int m_NpcConversationCount = 0;
	std::wstring m_DialogueText;
	std::vector<std::wstring> m_DialoguePages;
	size_t m_DialoguePage = 0;
	float m_DialogueRemaining = 0.f;
	bool m_InspectionPanel = false;
	std::vector<ResidentNpc> m_Residents;
	std::array<LootItem, 8> m_Loot =
	{{
		{ ItemType::Water, 2.0f, -1.0f, false },
		{ ItemType::Food, 3.5f, 1.0f, false },
		{ ItemType::MedKit, 5.5f, -1.5f, false },
		{ ItemType::ExperienceChip, 7.0f, 0.5f, false },
		{ ItemType::WeaponUpgrade, 9.0f, -1.0f, false },
		{ ItemType::Water, 10.5f, 1.5f, false },
		{ ItemType::Food, 12.0f, -0.5f, false },
		{ ItemType::MedKit, 14.0f, 1.0f, false },
	}};
};
