#include "stdafx.h"
#include "PrototypeWorld.h"
#include "Renderer.h"

#include <Windows.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <random>
#include <atomic>
#include <chrono>

namespace
{
	uint32_t NewWorldSeed()
    {
        static std::atomic<uint32_t> sequence{0};
        static const uint32_t origin=[]() {
            std::random_device random;
            return uint32_t(random()) ^ uint32_t(std::chrono::high_resolution_clock::now().time_since_epoch().count());
        }();
        // Unique within this process until the 32-bit counter wraps.
        return origin + sequence.fetch_add(1) * 2654435761u;
    }
    const float kTileWidth = 64.f;
	const float kTileHeight = 32.f;
	const float kPlayerSpeed = 3.6f;
	const int kChunkTileSize = 16;
	const int kActiveChunkRadius = 1;

	// Soft-edged, irregular silhouettes, all submitted through the existing batch renderer.
	void LandscapePatch(Renderer* renderer, float x, float y, float rx, float ry,
		float seed, float r, float g, float b, float alpha = 1.f)
	{
		float points[18];
		for (int i = 0; i < 9; ++i)
		{
			static const float unitX[]={1.f,0.766044f,0.173648f,-0.5f,-0.939693f,-0.939693f,-0.5f,0.173648f,0.766044f};
			static const float unitY[]={0.f,0.642788f,0.984808f,0.866025f,0.342020f,-0.342020f,-0.866025f,-0.984808f,-0.642788f};
			const float radius = 0.90f + 0.025f * ((i * 7 + static_cast<int>(seed * 3)) % 5);
			points[i * 2] = x + unitX[i] * rx * radius;
			points[i * 2 + 1] = y + unitY[i] * ry * radius;
		}
		renderer->DrawPolygon(points, 9, r, g, b, alpha);
	}
}

PrototypeWorld::PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight)
    : PrototypeWorld(renderer,windowWidth,windowHeight,NewWorldSeed()) {}

PrototypeWorld::PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight, uint32_t seed)
	: m_WorldSeed(seed), m_Renderer(renderer), m_WindowWidth(windowWidth), m_WindowHeight(windowHeight)
{
	InitializeExploration();
	std::cout << "\n[기록 보관소] 신호가 감지되었습니다. WASD 또는 방향키로 폐허를 탐험하세요.\n";
	std::cout << "[레벨 1] F: 습득·무기상 구매, Z: 근접 공격, X: 사격, C: 장전.\n";
	SetDialogue("[탐험] Q 시설 조사 / K 자료 학습 / J 조사 기록 / H 현재 주소. E 대화 / R 라디오 / M 모스 수신. 시설 입구의 황색 표식을 찾아가세요.");

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		m_Loot[index].worldX += m_StartX + (Noise(index, 1, 2001) - 0.5f) * 1.2f;
		m_Loot[index].worldY += m_StartY + (Noise(index, 2, 2002) - 0.5f) * 1.6f;
	}
}

void PrototypeWorld::SetMoveKey(int direction, bool pressed)
{
	switch (direction)
	{
	case 0: m_MoveLeft = pressed; break;
	case 1: m_MoveRight = pressed; break;
	case 2: m_MoveUp = pressed; break;
	case 3: m_MoveDown = pressed; break;
	default: break;
	}
}

void PrototypeWorld::Update(float deltaTime)
{
	m_WorldSeconds += (std::max)(0.f, (std::min)(deltaTime, 0.25f));
	float screenMoveX = 0.f;
	float screenMoveY = 0.f;

	if (m_MoveLeft) screenMoveX -= 1.f;

	if (m_MoveRight) screenMoveX += 1.f;

	if (m_MoveUp) screenMoveY += 1.f;

	if (m_MoveDown) screenMoveY -= 1.f;
	m_PlayerMoving = screenMoveX != 0.f || screenMoveY != 0.f;

	if (m_PlayerMoving)
	{
		const float length = sqrtf(screenMoveX * screenMoveX + screenMoveY * screenMoveY);
		screenMoveX /= length;
		screenMoveY /= length;

		// 화면 기준 8방향 입력을 등각 월드 축으로 변환한다.
		const float worldMoveX = (screenMoveX + screenMoveY) * 0.70710678f;
		const float worldMoveY = (screenMoveY - screenMoveX) * 0.70710678f;
		const float oldX = m_PlayerX;
		const float oldY = m_PlayerY;
		// Substeps prevent tunneling; separate axes allow sliding along curbs.
		const float distance = kPlayerSpeed * fminf(deltaTime, 0.25f);
		const int steps = static_cast<int>(ceilf(distance / 0.1f));
		for (int step = 0; step < steps; ++step)
		{
			const float dx = worldMoveX * distance / steps;
			const float dy = worldMoveY * distance / steps;
			if (CanWalk(m_PlayerX + dx, m_PlayerY)) m_PlayerX += dx;
			if (CanWalk(m_PlayerX, m_PlayerY + dy)) m_PlayerY += dy;
		}
		const float traveled = hypotf(m_PlayerX - oldX, m_PlayerY - oldY);
		m_PlayerMoving = traveled > 0.0001f;
		m_Stamina = fmaxf(18.f, m_Stamina - traveled * 0.22f);
		m_ExerciseDistance += traveled;

		if (m_ExerciseDistance >= 24.f)
		{
			m_ExerciseDistance = 0.f;
			AddSurvivalExperience(6.f);
		}
	}
	else
	{
		m_Stamina = fminf(100.f, m_Stamina + deltaTime * 7.f);
	}
	m_Thirst = fmaxf(0.f, m_Thirst - deltaTime * 0.12f);
	m_CameraX += (m_PlayerX - m_CameraX) * fminf(1.f, deltaTime * 5.f);
	m_CameraY += (m_PlayerY - m_CameraY) * fminf(1.f, deltaTime * 5.f);
	m_InteractionPulse = fmaxf(0.f, m_InteractionPulse - deltaTime);
	m_DialogueRemaining = fmaxf(0.f, m_DialogueRemaining - deltaTime);
	m_LocationTimer -= deltaTime;
	if(m_LocationTimer <= 0.f) { RefreshLocation(); m_LocationTimer = 0.3f; }

	if (m_Reloading)
	{
		m_ReloadRemaining -= deltaTime;

		if (m_ReloadRemaining <= 0.f)
		{
			const int neededAmmo = 6 - m_Ammo;
			const int loadedAmmo = m_AmmoReserve < neededAmmo ? m_AmmoReserve : neededAmmo;
			m_Ammo += loadedAmmo;
			m_AmmoReserve -= loadedAmmo;
			m_Reloading = false;
			SetDialogue("[장전 완료] 전투 경험치가 높을수록 장전 시간이 짧아집니다.");
		}
	}

	if (!m_BossDefeated)
	{
		m_BossAttackCooldown = fmaxf(0.f, m_BossAttackCooldown - deltaTime);

		if (IsBossInRange(3.2f) && m_BossAttackCooldown <= 0.f)
		{
			m_Health = fmaxf(0.f, m_Health - 22.f);
			m_BossAttackCooldown = 1.8f;
			SetDialogue("[경고] 폐기형 수호자가 강한 충격 공격을 가했습니다. 거리를 확보하세요.");
		}
	}
}

void PrototypeWorld::Interact()
{
	if (FindNearbyResident() < 0)
	{
		SetDialogue("[시스템] 이 근처에는 대화할 생존자가 없습니다. 불빛이나 무전 신호를 따라가 보세요.");
		std::cout << "[시스템] 이 근처에는 대화할 생존자가 없습니다. 불빛이나 무전 신호를 따라가 보세요.\n";
		return;
	}
	m_InteractionPulse = 2.5f;
	PrintGeneratedNpcDialogue();
}

void PrototypeWorld::SetDialogue(const std::string& utf8Text)
{
	const int length = MultiByteToWideChar(CP_UTF8, 0, utf8Text.c_str(), -1, nullptr, 0);

	if (length <= 1)
	{
		m_DialogueText.clear();
		return;
	}
	m_DialogueText.resize(static_cast<size_t>(length));
	MultiByteToWideChar(CP_UTF8, 0, utf8Text.c_str(), -1, &m_DialogueText[0], length);
	m_DialogueText.resize(static_cast<size_t>(length - 1));
	// Cap each page to four readable lines; preserve explicit paragraph breaks.
	m_DialoguePages.clear();
	std::wstring page, remaining=m_DialogueText;
	int lines=0;
	while(!remaining.empty())
	{
		size_t count=remaining.find(L'\n');
		if(count==std::wstring::npos) count=remaining.size();
		if(count>46)
		{
			count=46;
			const size_t space=remaining.rfind(L' ',count);
			if(space!=std::wstring::npos && space>20) count=space;
		}
		page+=remaining.substr(0,count)+L"\n";
		remaining.erase(0,count);
		if(!remaining.empty() && (remaining.front()==L'\n' || remaining.front()==L' ')) remaining.erase(0,1);
		if(++lines==4 || remaining.empty()) { m_DialoguePages.push_back(page); page.clear(); lines=0; }
	}
	m_DialoguePage=m_DialoguePages.size()-1;
	m_DialogueRemaining = 1.f;
	NextDialoguePage();
}

const std::wstring& PrototypeWorld::GetDialogueText() const
{

	static const std::wstring empty;
	return m_DialogueRemaining > 0.f ? m_DialogueText : empty;
}
void PrototypeWorld::Pickup()
{
	if (IsNearWeaponShop())
	{
		if (!m_HasKnife)
		{
			m_HasKnife = true;
			SetDialogue("[무기상] 전투 칼을 받았습니다. Z로 근접 공격을 사용하세요.");
			return;
		}

		if (!m_HasGun)
		{
			m_HasGun = true;
			m_Ammo = 6;
			m_AmmoReserve = 18;
			SetDialogue("[무기상] 권총과 탄약을 받았습니다. X로 사격하고 C로 장전하세요.");
			return;
		}

		SetDialogue("[무기상] 장비는 충분합니다. 보급품을 모아 보스 구역으로 가세요.");
		return;
	}

	const int itemIndex = FindNearbyItem();

	if (itemIndex < 0)
	{
		SetDialogue("[시스템] 가까운 보급품이 없습니다. 빛나는 상자를 찾아 F를 누르세요.");
		return;
	}

	LootItem& item = m_Loot[itemIndex];
	item.collected = true;

	switch (item.type)
	{
	case ItemType::Water:
		m_Thirst = fminf(100.f, m_Thirst + 32.f);
		AddSurvivalExperience(18.f);
		SetDialogue("[파밍] 정수된 물을 얻었습니다. 갈증이 회복되고 생존 경험치를 얻었습니다.");
		break;
	case ItemType::Food:
		m_Stamina = fminf(100.f, m_Stamina + 38.f);
		AddSurvivalExperience(15.f);
		SetDialogue("[파밍] 보존 식량을 얻었습니다. 기력이 회복되고 생존 경험치를 얻었습니다.");
		break;
	case ItemType::MedKit:
		m_Health = fminf(100.f, m_Health + 42.f);
		AddSurvivalExperience(12.f);
		SetDialogue("[파밍] 의료 키트를 사용했습니다. 체력이 회복되었습니다.");
		break;
	case ItemType::WeaponUpgrade:
		++m_WeaponUpgradeLevel;
		AddCombatExperience(25.f);
		SetDialogue("[파밍] 무기 강화 부품을 장착했습니다. 공격력이 증가했습니다.");
		break;
	case ItemType::ExperienceChip:
		AddSurvivalExperience(36.f);
		SetDialogue("[파밍] 생존 훈련 칩을 분석했습니다. 생존 경험치를 얻었습니다.");
		break;
	}
}

void PrototypeWorld::MeleeAttack()
{
	if (!m_HasKnife || m_Stamina < 14.f || !IsBossInRange(2.8f))
	{
		SetDialogue("[전투] 칼을 준비하고 보스 가까이 접근해야 합니다.");
		return;
	}

	m_Stamina -= 14.f;
	DamageBoss(24.f + m_WeaponUpgradeLevel * 7.f, "칼날이 수호자의 장갑을 갈랐습니다.");
}

void PrototypeWorld::RangedAttack()
{
	if (!m_HasGun || m_Reloading || m_Ammo <= 0)
	{
		SetDialogue("[전투] 권총과 장전된 탄약이 필요합니다.");
		return;
	}

	if (!IsBossInRange(15.f))
	{
		SetDialogue("[전투] 사격 범위 안에 보스가 없습니다.");
		return;
	}

	--m_Ammo;
	const float accuracy = fminf(0.92f, 0.58f + m_CombatLevel * 0.07f);
	const bool hit = Noise(static_cast<int>(m_PlayerX * 10.f), static_cast<int>(m_PlayerY * 10.f), m_Ammo + m_CombatLevel * 31) < accuracy;

	if (hit)
	{
		DamageBoss(18.f + m_CombatLevel * 4.f + m_WeaponUpgradeLevel * 6.f, "사격이 약점을 관통했습니다.");
	}
	else
	{
		SetDialogue("[전투] 사격이 빗나갔습니다. 전투 레벨을 올리면 정확도가 증가합니다.");
	}
}

void PrototypeWorld::Reload()
{
	if (!m_HasGun || m_Reloading || m_AmmoReserve <= 0 || m_Ammo >= 6)
	{
		SetDialogue("[장전] 장전할 수 없습니다.");
		return;
	}

	m_Reloading = true;
	m_ReloadRemaining = fmaxf(0.45f, 1.65f - (m_CombatLevel - 1) * 0.16f);
	SetDialogue("[장전] 탄창을 교체합니다.");
}

int PrototypeWorld::FindNearbyItem() const
{
	int nearestIndex = -1;
	float nearestDistance = 1.65f;

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		const LootItem& item = m_Loot[index];

		if (item.collected) continue;
		const float dx = item.worldX - m_PlayerX;
		const float dy = item.worldY - m_PlayerY;
		const float distance = sqrtf(dx * dx + dy * dy);

		if (distance < nearestDistance)
		{
			nearestDistance = distance;
			nearestIndex = index;
		}
	}

	return nearestIndex;
}

bool PrototypeWorld::IsNearWeaponShop() const
{
	const float dx = m_PlayerX - m_StartX + 2.f;
	const float dy = m_PlayerY - m_StartY;
	return dx * dx + dy * dy < 5.8f;
}

bool PrototypeWorld::IsBossInRange(float range) const
{
	if (m_BossDefeated) return false;
	const float dx = m_StartX + 16.f - m_PlayerX;
	const float dy = m_StartY - m_PlayerY;
	return dx * dx + dy * dy <= range * range;
}

void PrototypeWorld::AddCombatExperience(float amount)
{
	m_CombatExperience += amount;

	while (m_CombatExperience >= m_CombatLevel * 60.f)
	{
		m_CombatExperience -= m_CombatLevel * 60.f;
		++m_CombatLevel;
		SetDialogue("[레벨업] 전투 레벨이 올랐습니다. 정확도와 장전 속도가 증가합니다.");
	}
}

void PrototypeWorld::AddSurvivalExperience(float amount)
{
	m_SurvivalExperience += amount;

	while (m_SurvivalExperience >= m_SurvivalLevel * 55.f)
	{
		m_SurvivalExperience -= m_SurvivalLevel * 55.f;
		++m_SurvivalLevel;
		m_Stamina = fminf(100.f, m_Stamina + 20.f);
		SetDialogue("[레벨업] 생존 레벨이 올랐습니다. 정수와 운동 효율이 증가합니다.");
	}
}

void PrototypeWorld::DamageBoss(float damage, const char* action)
{
	m_BossHealth = fmaxf(0.f, m_BossHealth - damage);
	AddCombatExperience(damage * 0.48f);

	if (m_BossHealth <= 0.f)
	{
		m_BossDefeated = true;
		m_Loot[4] = { ItemType::WeaponUpgrade, m_StartX+16.f, float(m_StartY), false };
		SetDialogue("[보스 처치] 폐기형 수호자가 멈췄습니다. 강화 부품이 드랍되었습니다.");
		return;
	}

	SetDialogue(std::string("[전투] ") + action + " 보스 체력이 감소했습니다.");
}

void PrototypeWorld::DrawLevelObjects(float elapsedSeconds)
{
	float shopX = 0.f;
	float shopY = 0.f;
	WorldToScreen(m_StartX-2.f, float(m_StartY), &shopX, &shopY);
	m_Renderer->DrawRect(shopX, shopY + 34.f, 62.f, 40.f, 0.13f, 0.20f, 0.19f);
	m_Renderer->DrawDiamond(shopX, shopY + 56.f, 72.f, 30.f, 0.20f, 0.32f, 0.28f);
	m_Renderer->DrawRect(shopX, shopY + 36.f, 14.f, 8.f, 4.f, 1.35f, 0.18f);

	for (const LootItem& item : m_Loot)
	{
		if (item.collected) continue;
		float itemX = 0.f;
		float itemY = 0.f;
		WorldToScreen(item.worldX, item.worldY, &itemX, &itemY);
		const float pulse = 0.52f + sinf(elapsedSeconds * 3.f + item.worldX) * 0.20f;
		float red = 0.22f;
		float green = 0.62f;
		float blue = 0.88f;
		if (item.type == ItemType::Food) { red = 0.74f; green = 0.72f; blue = 0.24f; }
		if (item.type == ItemType::MedKit) { red = 0.86f; green = 0.24f; blue = 0.30f; }
		if (item.type == ItemType::WeaponUpgrade) { red = 0.96f; green = 0.52f; blue = 0.14f; }
		if (item.type == ItemType::ExperienceChip) { red = 0.55f; green = 0.25f; blue = 0.95f; }
		m_Renderer->DrawCircle(itemX, itemY + 12.f, 22.f + pulse * 10.f, 16, red, green, blue, 0.13f);
		m_Renderer->DrawRect(itemX, itemY + 8.f, 17.f, 12.f, red * 2.4f, green * 2.4f, blue * 2.4f);
	}

	if (!m_BossDefeated)
	{
		float bossX = 0.f;
		float bossY = 0.f;
		WorldToScreen(m_StartX+16.f, float(m_StartY), &bossX, &bossY);
		const float pulse = 0.55f + sinf(elapsedSeconds * 2.4f) * 0.18f;
		m_Renderer->DrawCircle(bossX, bossY + 52.f, 44.f + pulse * 10.f, 24, 1.8f, 0.12f, 0.10f, 0.18f);
		m_Renderer->DrawRect(bossX, bossY + 28.f, 54.f, 56.f, 0.36f, 0.05f, 0.06f);
		m_Renderer->DrawCircle(bossX, bossY + 67.f, 18.f, 18, 3.8f, 0.18f, 0.10f);
	}
}
float PrototypeWorld::Noise(int x, int y, int salt) const
{
	unsigned int value = static_cast<unsigned int>(x) * 374761393u + static_cast<unsigned int>(y) * 668265263u + static_cast<unsigned int>(salt) * 1442695041u + m_WorldSeed;
	value = (value ^ (value >> 13)) * 1274126177u;
	value ^= value >> 16;
	return static_cast<float>(value & 0x00ffffffu) / 16777215.f;
}

bool PrototypeWorld::IsChunkActive(int tileX, int tileY) const
{
	const int playerChunkX = static_cast<int>(floorf(m_CameraX / static_cast<float>(kChunkTileSize)));
	const int playerChunkY = static_cast<int>(floorf(m_CameraY / static_cast<float>(kChunkTileSize)));
	const int chunkX = static_cast<int>(floorf(static_cast<float>(tileX) / static_cast<float>(kChunkTileSize)));
	const int chunkY = static_cast<int>(floorf(static_cast<float>(tileY) / static_cast<float>(kChunkTileSize)));
	return std::abs(chunkX - playerChunkX) <= kActiveChunkRadius && std::abs(chunkY - playerChunkY) <= kActiveChunkRadius;
}

int PrototypeWorld::FindNearbyResident() const
{
	int nearestIndex = -1;
	float nearestDistance = 2.6f;

	for (int index = 0; index < static_cast<int>(m_Residents.size()); ++index)
	{
		const ResidentNpc& resident = m_Residents[index];

		if (!IsChunkActive(static_cast<int>(floorf(resident.worldX)), static_cast<int>(floorf(resident.worldY)))) continue;
		const float deltaX = resident.worldX - m_PlayerX;
		const float deltaY = resident.worldY - m_PlayerY;
		const float distance = sqrtf(deltaX * deltaX + deltaY * deltaY);

		if (distance < nearestDistance)
		{
			nearestDistance = distance;
			nearestIndex = index;
		}
	}
	return nearestIndex;
}

void PrototypeWorld::WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const
{
	const float localX = worldX - m_CameraX;
	const float localY = worldY - m_CameraY;
	*screenX = (localX - localY) * (kTileWidth * 0.5f);
	*screenY = (localX + localY) * (kTileHeight * 0.5f) - 28.f;
}

void PrototypeWorld::Render(float elapsedSeconds)
{
	m_Renderer->BeginFrame(elapsedSeconds);

	for (int band = 0; band < 8; ++band)
	{
		const float y = -360.f + band * 92.f;
		const float tint = static_cast<float>(band) / 7.f;
		m_Renderer->DrawRect(0.f, y, static_cast<float>(m_WindowWidth), 96.f, 0.025f + tint * 0.025f, 0.055f + tint * 0.045f, 0.072f + tint * 0.052f);
	}

	DrawGround();

	const int centerTileX = static_cast<int>(floorf(m_CameraX));
	const int centerTileY = static_cast<int>(floorf(m_CameraY));

	for (int diagonal = 48; diagonal >= -48; --diagonal)
	{
		for (int tileX = centerTileX - 24; tileX <= centerTileX + 24; ++tileX)
		{
			const int tileY = centerTileY + diagonal - (tileX - centerTileX);

			if (std::abs(tileY - centerTileY) > 24) continue;
			float screenX = 0.f;
			float screenY = 0.f;
			WorldToScreen(static_cast<float>(tileX), static_cast<float>(tileY), &screenX, &screenY);
			if (fabsf(screenX) > m_WindowWidth*0.5f+110.f ||
				screenY < -m_WindowHeight*0.5f-260.f || screenY > m_WindowHeight*0.5f+16.f) continue;
			const int facility=FacilityAt(tileX,tileY);
			if(facility>=0)
			{
				DrawFacility(m_Facilities[facility],screenX,screenY);
				continue;
			}
			if(tileX>=-kWorldExtent && tileX<=kWorldExtent && tileY>=-kWorldExtent && tileY<=kWorldExtent &&
				m_FacilityFootprints[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent]) continue;
			const Terrain terrain = GetTerrain(tileX, tileY);

			if (terrain == Terrain::Ruin)
			{
				const float prominence=Noise(tileX,tileY,390);
				bool landmark=true;
				for(int ox=-1;ox<=1;++ox)
					for(int oy=-1;oy<=1;++oy)
						if((ox!=0 || oy!=0) && Noise(tileX+ox,tileY+oy,390)>prominence) landmark=false;
				if(landmark)
					DrawBuilding(tileX,tileY,screenX,screenY);
				else if(prominence>0.35f)
					DrawUrbanDebris(tileX,tileY,screenX,screenY,prominence>0.86f);
			}
			else if (terrain == Terrain::Rubble)
			{
				DrawStreetProp(tileX, tileY, screenX, screenY, elapsedSeconds);
			}

		}
	}

	for (const ResidentNpc& resident : m_Residents)
	{
		const int tileX = static_cast<int>(floorf(resident.worldX));
		const int tileY = static_cast<int>(floorf(resident.worldY));

		if (!IsChunkActive(tileX, tileY)) continue;
		float npcX = 0.f;
		float npcY = 0.f;
		WorldToScreen(resident.worldX, resident.worldY, &npcX, &npcY);
		DrawCharacter(npcX, npcY, resident.isLegacy, false);
	}

	DrawLevelObjects(elapsedSeconds);

	float playerX = 0.f;
	float playerY = 0.f;
	WorldToScreen(m_PlayerX, m_PlayerY, &playerX, &playerY);
	DrawCharacter(playerX, playerY, false, m_PlayerMoving);
	DrawHud(elapsedSeconds);
	m_Renderer->EndFrame();
}

PrototypeWorld::Terrain PrototypeWorld::GetBaseTerrain(int x, int y) const
{
	x-=m_StartX; y-=m_StartY;
	// Background geography: one old arterial, winding lanes and a settlement clearing.
	// The same mask drives collision, so new scenery never hides a walkable shortcut.
	const float mainY=(x>=-4 && x<=18)?0.f:1.4f*sinf(x*0.16f);
	const float westX=-17.f+1.2f*sinf(y*0.22f);
	const float researchX=11.f+1.2f*sinf(y*0.2f);
	const float eastX=20.f+1.1f*sinf(y*0.18f);
	if (fabsf(y-mainY)<=2.4f || x*x+y*y<=16 ||
		fabsf(x-westX)<=1.7f || fabsf(x-researchX)<=1.8f || fabsf(x-eastX)<=1.8f ||
		fabsf(y-(12.f+2.f*sinf(x*0.13f)))<=1.4f)
		return Terrain::Road;
	// Collapsed underground infrastructure forms connected excavation voids.
	const float basinA=(x-4.f)*(x-4.f)*0.05f+(y-8.f)*(y-8.f)*0.08f;
	const float basinB=(x+11.f)*(x+11.f)*0.04f+(y+7.f)*(y+7.f)*0.065f;
	if (basinA<1.f || basinB<1.f) return Terrain::Chasm;
	return Noise(x,y,81)>0.72f?Terrain::Ruin:Terrain::Rubble;
}
bool PrototypeWorld::CanWalk(float x, float y) const
{
	// Integer-centered tiles; keep the player's footprint inside the curb.
	const float radius = 0.18f;
	for (int ix = static_cast<int>(floorf(x - radius + 0.5f)); ix <= static_cast<int>(floorf(x + radius + 0.5f)); ++ix)
		for (int iy = static_cast<int>(floorf(y - radius + 0.5f)); iy <= static_cast<int>(floorf(y + radius + 0.5f)); ++iy)
			if (GetTerrain(ix, iy) != Terrain::Road) return false;
	return true;
}

void PrototypeWorld::DrawGround()
{
	const int cx = static_cast<int>(floorf(m_CameraX));
	const int cy = static_cast<int>(floorf(m_CameraY));
	// One continuous palette: tile boundaries have no outlines or inset panels.
	for (int x = cx - 24; x <= cx + 24; ++x)
		for (int y = cy - 24; y <= cy + 24; ++y)
		{
			// Procedural scenery also covers the viewport outside simulation chunks.
			float sx, sy;
			WorldToScreen(static_cast<float>(x),static_cast<float>(y),&sx,&sy);
			if (fabsf(sx)>m_WindowWidth*0.5f+33 || fabsf(sy)>m_WindowHeight*0.5f+17) continue;
			const Terrain ground=GetTerrain(x,y);
			const bool road = ground==Terrain::Road;
			// Slow spatial variation makes neighborhoods blend instead of checkerboarding.
			const float field = 0.5f+0.5f*sinf(x*0.12f+y*0.08f);
			const float industrial = 0.5f+0.5f*tanhf((x-28.f)*0.04f);
			const float coastal = 0.5f+0.5f*tanhf((y-28.f)*0.04f);
			m_Renderer->DrawDiamond(sx,sy,65,33,
				road?0.24f+field*0.025f:0.095f+field*0.02f+industrial*0.04f,
				road?0.28f+field*0.025f:0.13f+field*0.02f,
				road?0.30f+field*0.025f:0.15f+field*0.02f+coastal*0.03f);
			if(ground==Terrain::Chasm)
				m_Renderer->DrawDiamond(sx,sy,65,33,0.018f,0.041f,0.061f);
		}
	// Surface details are a separate pass so patches can cross cell seams.
	for (int x = cx - 24; x <= cx + 24; ++x)
		for (int y = cy - 24; y <= cy + 24; ++y)
		{
			// Procedural scenery also covers the viewport outside simulation chunks.
			float sx, sy;
			WorldToScreen(static_cast<float>(x),static_cast<float>(y),&sx,&sy);
			if (fabsf(sx)>m_WindowWidth*0.5f+40 || fabsf(sy)>m_WindowHeight*0.5f+24) continue;
			const Terrain terrain=GetTerrain(x,y);
			const float n=Noise(x,y,310);
			if (terrain==Terrain::Road)
			{
				if (n>0.88f)
					LandscapePatch(m_Renderer,sx+7*(n-0.5f),sy,26,9,n*17,0.35f,0.37f,0.38f,0.24f);
				if (n<0.13f)
				{
					m_Renderer->DrawLine(sx-14,sy-3,sx-3,sy+2,0.8f,0.17f,0.19f,0.17f,0.65f);
					m_Renderer->DrawLine(sx-3,sy+2,sx+6,sy-1,0.8f,0.17f,0.19f,0.17f,0.65f);
				}
				// A few weathered road markings survive beyond the settlement.
				if (y==0 && x>7 && x%3==0)
					m_Renderer->DrawLine(sx-10,sy-5,sx+10,sy+5,1.8f,0.57f,0.53f,0.36f,0.45f);
				const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
				const float edges[][4]={{0,16,32,0},{-32,0,0,16},{0,-16,-32,0},{32,0,0,-16}};
				for (int edge=0;edge<4;++edge)
					if (GetTerrain(x+dx[edge],y+dy[edge])!=Terrain::Road)
					{
						const float* e=edges[edge];
						// Fractured curbs and exposed reinforcement mark the collision boundary.
						m_Renderer->DrawLine(sx+e[0],sy+e[1],sx+e[2],sy+e[3],2.5f,0.40f,0.44f,0.44f);
						const float mx=sx+(e[0]+e[2])*0.5f,my=sy+(e[1]+e[3])*0.5f;
						m_Renderer->DrawLine(mx,my,mx-2,my+4+n*5,1.3f,0.45f,0.30f,0.20f);
					}
			}
			else
			{
				if (terrain==Terrain::Chasm)
				{
					if(n>0.65f)
						m_Renderer->DrawLine(sx-13,sy,sx+9,sy+1,1,0.27f,0.38f,0.34f,0.40f);
					const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
					for(int edge=0;edge<4;++edge)
						if(GetTerrain(x+dx[edge],y+dy[edge])!=Terrain::Chasm)
						{
							const float bx=sx+(dx[edge]-dy[edge])*16.f;
							const float by=sy+(dx[edge]+dy[edge])*8.f;
							LandscapePatch(m_Renderer,bx,by,15,7,n,0.25f,0.29f,0.30f);
							m_Renderer->DrawLine(bx,by,bx-3,by+11,1.4f,0.47f,0.31f,0.22f);
						}
				}
				else if(n>0.40f)
					LandscapePatch(m_Renderer,sx-5,sy,34,14,n*20,0.23f,0.26f,0.28f,0.35f);
			}
		}
}

void PrototypeWorld::DrawUrbanDebris(int x, int y, float sx, float sy, bool upright)
{
	const float n=Noise(x,y,333);
	sx+=(n-0.5f)*15;
	sy+=(Noise(x,y,334)-0.5f)*6;
	LandscapePatch(m_Renderer,sx+6,sy-3,25,8,n,0.035f,0.055f,0.07f,0.5f);
	// Leave scattered dust and small fragments between the larger debris piles.
	if(!upright && n<0.42f)
	{
		LandscapePatch(m_Renderer,sx-6,sy+1,10+n*12,4+n*5,n,0.25f,0.29f,0.30f,0.7f);
		m_Renderer->DrawLine(sx+3,sy+4,sx+13,sy+7,1.5f,0.36f,0.28f,0.23f);
		return;
	}
	// Broken layered alloys, concrete slabs, exposed rebar and severed conduits.
	const float slab[]={sx-24,sy+2,sx-9,sy+13,sx+15,sy+7,sx+22,sy-3,sx-6,sy-9};
	m_Renderer->DrawPolygon(slab,5,0.22f+n*0.08f,0.27f+n*0.06f,0.29f+n*0.06f);
	m_Renderer->DrawLine(sx-19,sy+2,sx-4,sy+8,2,0.43f,0.45f,0.43f);
	m_Renderer->DrawLine(sx-4,sy+8,sx+8,sy+3,1.5f,0.07f,0.11f,0.13f);
	if(upright)
	{
		const float h=35+n*45;
		const float shell[]={sx-13,sy+3,sx+8,sy-3,sx+5,sy+h-13,sx-7,sy+h};
		m_Renderer->DrawPolygon(shell,4,0.18f,0.24f,0.28f);
		m_Renderer->DrawLine(sx-8,sy+9,sx-5,sy+h-4,3,0.39f,0.44f,0.44f);
		m_Renderer->DrawLine(sx-2,sy+h-7,sx+4,sy+h+12,2,0.44f,0.29f,0.20f);
		m_Renderer->DrawLine(sx+2,sy+16,sx+3,sy+30,2,0.12f,0.39f,0.46f);
	}
	else if(n>0.55f)
	{
		m_Renderer->DrawLine(sx-14,sy+10,sx+8,sy+20,4,0.26f,0.30f,0.31f);
		m_Renderer->DrawLine(sx+8,sy+20,sx+20,sy+14,3,0.34f,0.24f,0.18f);
	}
	// Only occasional moss survives in cracks; vegetation is no longer the setting.
	if(n>0.94f)
		LandscapePatch(m_Renderer,sx-13,sy+4,9,4,n,0.19f,0.27f,0.16f,0.7f);
}
void PrototypeWorld::DrawBuilding(int x, int y, float sx, float sy)
{
	const float n=Noise(x,y,91);
	// Broad, stable neighborhoods: reused domestic space near spawn, old industry farther out.
	const bool settlement=x>-9 && x<8 && y>-8 && y<9;
	if (settlement && n<0.20f)
	{
		// Reclaimed concrete shell, timber repairs, patched cloth roof and household storage.
		const float wall[]={sx-24,sy+2,sx+14,sy-8,sx+15,sy+23,sx-21,sy+33};
		m_Renderer->DrawPolygon(wall,4,0.30f,0.29f,0.22f);
		m_Renderer->DrawLine(sx-21,sy+3,sx-21,sy+38,3,0.39f,0.29f,0.18f);
		m_Renderer->DrawLine(sx+18,sy-5,sx+18,sy+28,3,0.37f,0.28f,0.18f);
		const float cloth[]={sx-29,sy+33,sx-6,sy+46,sx+25,sy+31,sx+10,sy+23};
		m_Renderer->DrawPolygon(cloth,4,n>0.5f?0.46f:0.26f,n>0.5f?0.34f:0.36f,0.25f);
		m_Renderer->DrawLine(sx-6,sy+46,sx+10,sy+23,1,0.62f,0.55f,0.36f,0.65f);
		m_Renderer->DrawRect(sx-6,sy+12,12,19,0.10f,0.13f,0.10f);
		m_Renderer->DrawRect(sx-5,sy+19,7,5,0.78f,0.47f,0.18f,0.7f);
		LandscapePatch(m_Renderer,sx+20,sy+2,7,9,n,0.32f,0.22f,0.15f);
		m_Renderer->DrawLine(sx-24,sy+7,sx-8,sy+3,3,0.36f,0.28f,0.18f);
		return;
	}
	if (n<0.32f)
	{
		// Destroyed transit shelter with exposed alloy ribs and broken glass.
		DrawUrbanDebris(x,y,sx,sy,false);
		for(int rib=0;rib<3;++rib)
		{
			const float offset=(rib-1)*13.f;
			m_Renderer->DrawLine(sx-25,sy+offset*0.4f,sx-14,sy+28+offset*0.4f,2,0.30f,0.38f,0.36f);
			m_Renderer->DrawLine(sx-14,sy+28+offset*0.4f,sx+9,sy+36+offset*0.4f,2,0.34f,0.42f,0.39f);
			if(rib!=1) m_Renderer->DrawLine(sx+9,sy+36+offset*0.4f,sx+25,sy+3+offset*0.4f,2,0.27f,0.34f,0.33f);
		}
		const float glass[]={sx-13,sy+28,sx+8,sy+36,sx+15,sy+22};
		m_Renderer->DrawPolygon(glass,3,0.25f,0.44f,0.42f,0.33f);
		return;
	}
	// Sparse, tapered remnants of the former high-rise city.
	const float height=112+n*105;
	const float roof=sy+height;
	float px,py;
	WorldToScreen(m_PlayerX,m_PlayerY,&px,&py);
	const float alpha=fabsf(sx-px)<62 && sy<py+35 && roof>py-25?0.3f:1.f;
	const float wall[]={sx-25,sy,sx+6,sy-12,sx+3,roof-17,sx-16,roof};
	const float side[]={sx+6,sy-12,sx+24,sy,sx+17,roof-9,sx+3,roof-17};
	m_Renderer->DrawPolygon(wall,4,0.22f,0.28f,0.28f,alpha);
	m_Renderer->DrawPolygon(side,4,0.12f,0.18f,0.19f,alpha);
	for(int floor=1;floor<5;++floor)
	{
		const float by=sy+floor*(height/5);
		m_Renderer->DrawLine(sx-21,by,sx+3,by-9,2,0.40f,0.43f,0.38f,alpha);
		m_Renderer->DrawLine(sx-15,by+3,sx-14,by+13,5,0.065f,0.13f,0.15f,alpha);
		m_Renderer->DrawLine(sx-3,by,sx-2,by+10,4,0.07f,0.14f,0.16f,alpha);
	}
	m_Renderer->DrawLine(sx-16,roof,sx-10,roof+10,2,0.37f,0.36f,0.29f,alpha);
	m_Renderer->DrawLine(sx+4,roof-12,sx+10,roof+3,2,0.40f,0.39f,0.31f,alpha);
	const float tear[]={sx+17,sy+60,sx+9,sy+81,sx+19,sy+112};
	m_Renderer->DrawPolygon(tear,3,0.045f,0.09f,0.10f,alpha);
	for(int vine=0;vine<1;++vine)
		LandscapePatch(m_Renderer,sx-20+vine*5,sy+14+vine*21,10,17,n+vine,0.19f,0.25f,0.22f,alpha);
}

void PrototypeWorld::DrawStreetProp(int x, int y, float sx, float sy, float elapsedSeconds)
{
	const float n=Noise(x,y,101);
	const bool settlement=x>-9 && x<8 && y>-8 && y<9;
	if(settlement && n>0.52f && ((x>=-5 && x<=-1 && y>=3 && y<=6) || (x>=1 && x<=5 && y>=-6 && y<=-3)))
	{
		// Small garden plots next to salvaged water jars and a handmade trellis.
		LandscapePatch(m_Renderer,sx,sy,26,12,n,0.25f,0.20f,0.13f);
		for(int row=0;row<3;++row)
		{
			m_Renderer->DrawLine(sx-19+row*10,sy+5-row*4,sx-6+row*10,sy+11-row*4,2,0.38f,0.30f,0.18f);
			LandscapePatch(m_Renderer,sx-12+row*11,sy+9-row*4,6,4,n+row,0.33f,0.43f,0.20f);
		}
		m_Renderer->DrawLine(sx-22,sy,sx-22,sy+21,2,0.47f,0.35f,0.20f);
		m_Renderer->DrawLine(sx-22,sy+20,sx+12,sy+8,1,0.48f,0.42f,0.25f);
		return;
	}
	if(n<0.64f)
	{
		if(n>0.20f) DrawUrbanDebris(x,y,sx,sy,n>0.40f && Noise(x,y,339)>0.48f);
			else
				LandscapePatch(m_Renderer,sx+3,sy+2,17,7,n,0.27f,0.28f,0.28f,0.65f);
		return;
	}
	if(n<0.80f)
	{
		LandscapePatch(m_Renderer,sx-6,sy+2,17,7,n,0.29f,0.32f,0.33f);
		LandscapePatch(m_Renderer,sx+7,sy+4,11,6,n,0.35f,0.34f,0.30f);
		return;
	}
	if(n>0.91f)
	{
		// A derelict transit capsule: rounded hull, dark glass and weeds.
		LandscapePatch(m_Renderer,sx,sy+9,27,13,n,0.29f,0.35f,0.33f);
		LandscapePatch(m_Renderer,sx-3,sy+15,20,7,n,0.07f,0.17f,0.20f);
		m_Renderer->DrawLine(sx-23,sy+3,sx+18,sy-3,3,0.41f,0.30f,0.18f);
		m_Renderer->DrawLine(sx-10,sy+12,sx-5,sy+19,1,0.43f,0.48f,0.43f);
		LandscapePatch(m_Renderer,sx+17,sy+5,10,7,n,0.35f,0.25f,0.19f);
	}
	else
	{
		// Abandoned utility machinery with only an occasional surviving indicator.
		LandscapePatch(m_Renderer,sx,sy+8,17,12,n,0.24f,0.30f,0.28f);
		m_Renderer->DrawLine(sx-14,sy+9,sx-20,sy+24,4,0.32f,0.35f,0.29f);
		m_Renderer->DrawLine(sx-20,sy+24,sx-8,sy+29,3,0.33f,0.36f,0.30f);
		m_Renderer->DrawCircle(sx+6,sy+13,3,8,0.24f,0.56f,0.54f,0.45f+0.15f*sinf(elapsedSeconds));
		LandscapePatch(m_Renderer,sx-9,sy,14,6,n,0.20f,0.25f,0.25f);
	}
}
void PrototypeWorld::DrawLandscapeLandmark(int kind, float sx, float sy)
{
	float px,py;
	WorldToScreen(m_PlayerX,m_PlayerY,&px,&py);
	const float a=fabsf(sx-px)<115 && sy<py+30 && sy+170>py?0.4f:1.f;
	LandscapePatch(m_Renderer,sx+15,sy-8,83,24,static_cast<float>(kind),0.045f,0.08f,0.065f,0.3f);
	if(kind==0)
	{
		// The old station's immense support frame shelters improvised living space.
		m_Renderer->DrawLine(sx-70,sy+7,sx-63,sy+173,15,0.21f,0.29f,0.33f,a);
		m_Renderer->DrawLine(sx+59,sy+2,sx+52,sy+145,13,0.16f,0.23f,0.27f,a);
		const float viaduct[]={sx-103,sy+182,sx-72,sy+200,sx+91,sy+153,sx+71,sy+134};
		m_Renderer->DrawPolygon(viaduct,4,0.28f,0.36f,0.40f,a);
		m_Renderer->DrawLine(sx-88,sy+183,sx+67,sy+139,3,0.45f,0.47f,0.44f,a);
		m_Renderer->DrawLine(sx-88,sy+191,sx+76,sy+145,2,0.10f,0.36f,0.43f,a);
		m_Renderer->DrawLine(sx+65,sy+148,sx+93,sy+126,2,0.46f,0.31f,0.22f,a);
		// A lived-in workshop occupies the shell of an old neighborhood building.
		const float wall[]={sx-65,sy+7,sx+20,sy-20,sx+23,sy+47,sx-59,sy+68};
		const float side[]={sx+20,sy-20,sx+57,sy+1,sx+52,sy+62,sx+23,sy+47};
		m_Renderer->DrawPolygon(wall,4,0.37f,0.36f,0.28f,a);
		m_Renderer->DrawPolygon(side,4,0.24f,0.28f,0.24f,a);
		m_Renderer->DrawRect(sx-12,sy+23,25,42,0.10f,0.14f,0.12f,a);
		m_Renderer->DrawRect(sx-42,sy+40,20,18,0.09f,0.17f,0.16f,a);
		const float roof[]={sx-72,sy+66,sx-25,sy+92,sx+61,sy+62,sx+20,sy+43};
		m_Renderer->DrawPolygon(roof,4,0.27f,0.36f,0.33f,a);
		for(int seam=0;seam<5;++seam)
			m_Renderer->DrawLine(sx-66+seam*19,sy+66-seam*5,sx-23+seam*19,sy+88-seam*5,1.5f,0.43f,0.47f,0.36f,a);
		const float awning[]={sx-54,sy+39,sx+13,sy+21,sx+8,sy+6,sx-63,sy+23};
		m_Renderer->DrawPolygon(awning,4,0.57f,0.40f,0.24f,a);
		m_Renderer->DrawLine(sx-61,sy-4,sx-61,sy+23,3,0.43f,0.31f,0.18f,a);
		m_Renderer->DrawLine(sx+8,sy-18,sx+8,sy+6,3,0.43f,0.31f,0.18f,a);
		m_Renderer->DrawLine(sx-42,sy-4,sx-6,sy-15,6,0.45f,0.31f,0.17f,a);
		LandscapePatch(m_Renderer,sx+58,sy+7,12,16,2,0.38f,0.26f,0.16f,a);
		LandscapePatch(m_Renderer,sx+57,sy+20,10,4,2,0.12f,0.20f,0.18f,a);
		// Timber offcuts and a low amber lantern, beside a dead rooftop antenna.
		m_Renderer->DrawLine(sx-50,sy-16,sx-23,sy-24,5,0.38f,0.28f,0.15f,a);
		m_Renderer->DrawCircle(sx-28,sy+16,4,8,0.95f,0.55f,0.22f,a);
		m_Renderer->DrawLine(sx+29,sy+75,sx+32,sy+118,2,0.39f,0.43f,0.37f,a);
		m_Renderer->DrawLine(sx+11,sy+107,sx+47,sy+99,2,0.35f,0.40f,0.35f,a);
	}
	else if(kind==1)
	{
		// Collapsed energy / transit nexus, sunk into the city's lower service levels.
		const float foundation[]={sx-85,sy+8,sx-12,sy+36,sx+82,sy+7,sx+8,sy-28};
		m_Renderer->DrawPolygon(foundation,4,0.22f,0.29f,0.33f,a);
		LandscapePatch(m_Renderer,sx,sy+6,67,23,3,0.026f,0.07f,0.10f,a);
		m_Renderer->DrawLine(sx-54,sy+13,sx-48,sy+119,13,0.25f,0.33f,0.37f,a);
		m_Renderer->DrawLine(sx+54,sy+4,sx+47,sy+98,11,0.17f,0.25f,0.30f,a);
		// Broken elliptical induction ring: the gap and exposed cores show catastrophic damage.
		for(int arc=0;arc<22;++arc)
		{
			if(arc>=4 && arc<=7) continue;
			const float t=arc*6.2831853f/22, u=(arc+1)*6.2831853f/22;
			m_Renderer->DrawLine(sx+cosf(t)*79,sy+104+sinf(t)*32,sx+cosf(u)*79,sy+104+sinf(u)*32,
				7,0.36f,0.45f,0.49f,a);
			if(arc%3==0)
				m_Renderer->DrawLine(sx+cosf(t)*74,sy+104+sinf(t)*27,sx+cosf(u)*74,sy+104+sinf(u)*27,
					2,0.16f,0.52f,0.63f,0.6f*a);
		}
		m_Renderer->DrawLine(sx-17,sy+20,sx-12,sy+73,18,0.11f,0.20f,0.25f,a);
		m_Renderer->DrawLine(sx-19,sy+27,sx-17,sy+61,2,0.21f,0.50f,0.59f,a);
		m_Renderer->DrawLine(sx+10,sy+9,sx+24,sy+30,9,0.32f,0.27f,0.24f,a);
		m_Renderer->DrawLine(sx-66,sy+11,sx-24,sy-3,5,0.37f,0.30f,0.22f,a);
	}	else
	{
		// Former automated residential arcology, with a dead network spine.
		const float wall[]={sx-68,sy+8,sx+21,sy-23,sx+19,sy+125,sx-57,sy+157};
		const float side[]={sx+21,sy-23,sx+59,sy+1,sx+50,sy+140,sx+19,sy+125};
		m_Renderer->DrawPolygon(wall,4,0.29f,0.34f,0.32f,a);
		m_Renderer->DrawPolygon(side,4,0.15f,0.23f,0.23f,a);
		for(int floor=0;floor<4;++floor)
			for(int window=0;window<4;++window)
			{
				const float x=sx-53+window*19,y=sy+30+floor*29-window*6;
				m_Renderer->DrawRect(x,y,10,17,0.07f,0.15f,0.17f,a);
				if((floor+window)%3==0)
					m_Renderer->DrawLine(x-7,y-10,x+8,y-14,2,0.45f,0.45f,0.36f,a);
			}
		m_Renderer->DrawLine(sx+39,sy+21,sx+35,sy+135,6,0.08f,0.16f,0.21f,a);
		m_Renderer->DrawLine(sx+39,sy+40,sx+38,sy+75,2,0.18f,0.48f,0.59f,a);
		const float display[]={sx-79,sy+100,sx-46,sy+91,sx-46,sy+128,sx-79,sy+137};
		m_Renderer->DrawPolygon(display,4,0.05f,0.15f,0.21f,a);
		m_Renderer->DrawLine(sx-74,sy+115,sx-52,sy+108,2,0.25f,0.51f,0.57f,0.5f*a);
		const float broken[]={sx-57,sy+157,sx-32,sy+151,sx-11,sy+167,sx+19,sy+125};
		m_Renderer->DrawPolygon(broken,4,0.13f,0.20f,0.19f,a);
		m_Renderer->DrawLine(sx-15,sy+144,sx-8,sy+177,2,0.45f,0.43f,0.32f,a);
		m_Renderer->DrawLine(sx+40,sy+128,sx+44,sy+154,2,0.39f,0.39f,0.30f,a);
		for(int vine=0;vine<2;++vine)
			LandscapePatch(m_Renderer,sx+36-vine*7,sy+18+vine*18,12,14,static_cast<float>(vine),0.18f,0.25f,0.21f,a);
	}
}
void PrototypeWorld::DrawCharacter(float screenX, float screenY, bool legacy, bool moving)
{
	const float bob = moving ? sinf((m_PlayerX + m_PlayerY) * 4.f) * 2.f : 0.f;
	screenY += 29.f; // Anchor the feet to the same ground position used by collision.
	const float coatR = legacy ? 0.55f : 0.16f;
	const float coatG = legacy ? 0.26f : 0.42f;
	const float coatB = legacy ? 0.56f : 0.48f;
	m_Renderer->DrawCircle(screenX, screenY + 28.f + bob, 10.f, 16, 0.73f, 0.63f, 0.52f);
	const float coat[] = { screenX - 15.f, screenY + 18.f + bob, screenX + 15.f, screenY + 18.f + bob, screenX + 12.f, screenY - 16.f + bob, screenX - 12.f, screenY - 16.f + bob };
	m_Renderer->DrawPolygon(coat, 4, coatR, coatG, coatB);
	m_Renderer->DrawLine(screenX - 6.f, screenY - 16.f + bob, screenX - 8.f, screenY - 29.f + bob, 4.f, 0.05f, 0.07f, 0.08f);
	m_Renderer->DrawLine(screenX + 6.f, screenY - 16.f + bob, screenX + 9.f, screenY - 29.f + bob, 4.f, 0.05f, 0.07f, 0.08f);
	m_Renderer->DrawCircle(screenX, screenY + 42.f + bob, 18.f, 18, legacy ? 0.75f : 0.22f, legacy ? 0.26f : 0.62f, legacy ? 0.72f : 0.68f, 0.14f);
}
void PrototypeWorld::DrawHud(float)
{
	// Keep combat feedback local to an actual encounter; native panels label survival stats.
	if (!m_BossDefeated && IsBossInRange(9.f))
	{
		const float y=m_WindowHeight*0.5f-38;
		m_Renderer->DrawRect(0,y,286,10,0.10f,0.03f,0.04f,0.9f);
		const float width=280.f*m_BossHealth/260.f;
		m_Renderer->DrawRect(-140+width*0.5f,y,width,5,0.86f,0.22f,0.18f);
	}
}

std::array<int,4> PrototypeWorld::GetHudValues() const
{
	return {{static_cast<int>(m_Health),static_cast<int>(m_Stamina),static_cast<int>(m_Thirst),static_cast<int>(m_Contamination)}};
}

std::wstring PrototypeWorld::GetEquipmentText() const
{
	std::wstring text=m_HasGun?L"권총  "+std::to_wstring(m_Ammo)+L" / "+std::to_wstring(m_AmmoReserve):(m_HasKnife?L"전투 칼":L"맨손");
	if(m_Reloading) text+=L" · 장전 중";
	return text+L"\nG 채집  B 배낭  V 보관  T 도구\nQ 조사  E 대화  K 학습\nR 라디오  M 모스  J 기록\nH 위치  Space 다음  Esc 닫기";
}

void PrototypeWorld::DismissDialogue()
{
	m_DialogueRemaining=0.f;
	m_DialogueText.clear();
	m_DialoguePages.clear();
	m_DialoguePage=0;
}