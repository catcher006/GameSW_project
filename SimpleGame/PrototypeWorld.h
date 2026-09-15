#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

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
	void Interact();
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
	enum class Terrain { Road, Ruin, Rubble, Chasm };
	Terrain GetTerrain(int x, int y) const;
	Terrain GetBaseTerrain(int x, int y) const;
	struct Facility
	{
		int x, y, district, number, type;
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
	std::array<int, 9> m_Resources = {{}};
	std::array<int, 9> m_StoredResources = {{}};
	bool m_HasGatheringTool = false;
	float m_WorldSeconds = 0.f;
	float m_GatherReadyAt = 0.f;
	void InitializeExploration();
	int FindNearbyFacility() const;
	int FacilityAt(int x, int y) const;
	std::string FacilityAddress(const Facility& site) const;
	std::string FacilityName(const Facility& site) const;
	std::string DistrictName(int district) const;
	std::string DirectionTo(float x, float y) const;
	std::string InspectionText(const Facility& site) const;
	void DrawFacility(const Facility& site, float x, float y);
	void RefreshLocation();
	std::vector<Facility> m_Facilities;
	std::vector<Terrain> m_Terrain;
	std::vector<int> m_FacilityCenters;
	std::vector<bool> m_FacilityFootprints;
	std::array<int, 5> m_Knowledge = {{1, 0, 0, 0, 0}};
	bool m_KnowsMorse = false;
	bool m_KnowsEnglish = false;
	int m_RadioCount = 0;
	int m_MorseCount = 0;
	int m_JournalIndex = 0;
	float m_LocationTimer = 0.f;
	std::wstring m_LocationText;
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
	void WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const;
	void DrawGround();
	void DrawLandscapeLandmark(int kind, float screenX, float screenY);
	void DrawUrbanDebris(int x, int y, float screenX, float screenY, bool tree);
	void DrawBuilding(int tileX, int tileY, float screenX, float screenY);
	void DrawStreetProp(int tileX, int tileY, float screenX, float screenY, float elapsedSeconds);
	void DrawCharacter(float screenX, float screenY, bool legacy, bool moving);
	void DrawLevelObjects(float elapsedSeconds);
	void DrawHud(float elapsedSeconds);
	void PrintGeneratedNpcDialogue();
	void SetDialogue(const std::string& utf8Text);

	uint32_t m_WorldSeed = 0;
	int m_StartX = 0, m_StartY = 0;
	Renderer* m_Renderer = nullptr;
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
	float m_InteractionPulse = 0.f;
	int m_NpcConversationCount = 0;
	std::wstring m_DialogueText;
	std::vector<std::wstring> m_DialoguePages;
	size_t m_DialoguePage = 0;
	float m_DialogueRemaining = 0.f;
	std::vector<ResidentNpc> m_Residents =
	{
		{ -1.25f, 1.25f, true },
		{ 11.0f, -8.0f, false },
		{ 20.0f, 9.0f, false },
		{ -17.0f, -13.0f, false },
	};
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
