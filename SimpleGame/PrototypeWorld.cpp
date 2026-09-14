#include "stdafx.h"
#include "PrototypeWorld.h"
#include "Renderer.h"

#include <Windows.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	const float kTileWidth = 64.f;
	const float kTileHeight = 32.f;
	const float kPlayerSpeed = 3.6f;
	const int kChunkTileSize = 16;
	const int kActiveChunkRadius = 1;
}

PrototypeWorld::PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight)
	: m_Renderer(renderer), m_WindowWidth(windowWidth), m_WindowHeight(windowHeight)
{
	std::cout << "\n[기록 보관소] 신호가 감지되었습니다. WASD 또는 방향키로 폐허를 탐험하세요.\n";
	std::cout << "[레벨 1] F: 습득·무기상 구매, Z: 근접 공격, X: 사격, C: 장전.\n";
	SetDialogue("[레벨 1] 왼쪽 무기상에서 F로 칼과 권총을 준비하세요. 길의 보급품을 파밍한 뒤 붉은 보스를 처치하세요.");

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		m_Loot[index].worldX += (Noise(index, 1, 2001) - 0.5f) * 1.2f;
		m_Loot[index].worldY += (Noise(index, 2, 2002) - 0.5f) * 1.6f;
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
		m_PlayerX += worldMoveX * kPlayerSpeed * deltaTime;
		m_PlayerY += worldMoveY * kPlayerSpeed * deltaTime;
		m_Stamina = fmaxf(18.f, m_Stamina - deltaTime * 0.8f);
		m_ExerciseDistance += kPlayerSpeed * deltaTime;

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

void PrototypeWorld::PrintGeneratedNpcDialogue()
{
	const int residentIndex = FindNearbyResident();

	if (residentIndex < 0) return;
	const ResidentNpc& resident = m_Residents[residentIndex];
	const int tileX = static_cast<int>(floorf(resident.worldX));
	const int tileY = static_cast<int>(floorf(resident.worldY));
	const int encounter = m_NpcConversationCount++;
	const char* names[] = { "서린", "도윤", "하진", "민서", "유라", "태오", "지안", "시온" };
	const char* moods[] = { "조심스레 주변을 살피며", "낡은 무전기를 끌어안고", "숨을 고르며", "먼 곳의 불빛을 바라보며", "먼지를 털어 내며" };
	const char* clues[] = { "정수 장치가 아직 살아 있을지도 몰라", "누군가 보급 상자를 옮기는 걸 봤어", "저쪽 건물에서 구조 신호가 반복돼", "낡은 승강기가 한 번은 움직였어", "벽의 모스 부호가 길을 가리키고 있어" };
	const char* directions[] = { "북동쪽", "북서쪽", "남동쪽", "남서쪽", "무너진 고가도로 너머", "폐역 아래" };
	const char* districts[] = { "A", "B", "C", "D", "E", "F" };
	const int nameIndex = residentIndex;
	const int moodIndex = static_cast<int>(Noise(tileX, tileY, 1301 + encounter) * 5.f) % 5;
	const int clueIndex = static_cast<int>(Noise(tileX, tileY, 1401 + encounter) * 5.f) % 5;
	const int directionIndex = static_cast<int>(Noise(tileX, tileY, 1501 + encounter) * 6.f) % 6;
	const int districtIndex = static_cast<int>(Noise(tileX, tileY, 1601 + encounter) * 6.f) % 6;
	const int building = 10 + static_cast<int>(Noise(tileX, tileY, 1701 + encounter) * 80.f);
	const int floor = 1 + static_cast<int>(Noise(tileX, tileY, 1801 + encounter) * 8.f);
	std::string dialogue = std::string("[생존자 ") + names[nameIndex] + "] " + moods[moodIndex] + " 말한다. \"" + directions[directionIndex] + "의 " + districts[districtIndex] + "-" + std::to_string(building) + " / 0" + std::to_string(floor) + "을 기억해. " + clues[clueIndex] + ".\"";
	SetDialogue(dialogue);
	std::cout << dialogue << "\n";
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
	m_DialogueRemaining = 8.f;
}

const std::wstring& PrototypeWorld::GetDialogueText() const
{
	static const std::wstring emptyText;
	return m_DialogueRemaining > 0.f ? m_DialogueText : emptyText;
}
void PrototypeWorld::BroadcastSignal()
{
	m_InteractionPulse = 2.5f;
	SetDialogue("[라디오] ... --- ... / B-17 / 04. 반복한다. 살아 있다면 빛을 따라와.");
	std::cout << "[라디오] ... --- ... / B-17 / 04. 반복한다. 살아 있다면 빛을 따라와.\n";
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
	const float dx = m_PlayerX + 2.f;
	const float dy = m_PlayerY;
	return dx * dx + dy * dy < 5.8f;
}

bool PrototypeWorld::IsBossInRange(float range) const
{
	if (m_BossDefeated) return false;
	const float dx = 16.f - m_PlayerX;
	const float dy = -m_PlayerY;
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
		m_Loot[4] = { ItemType::WeaponUpgrade, 16.f, 0.f, false };
		SetDialogue("[보스 처치] 폐기형 수호자가 멈췄습니다. 강화 부품이 드랍되었습니다.");
		return;
	}

	SetDialogue(std::string("[전투] ") + action + " 보스 체력이 감소했습니다.");
}

void PrototypeWorld::DrawLevelObjects(float elapsedSeconds)
{
	float shopX = 0.f;
	float shopY = 0.f;
	WorldToScreen(-2.f, 0.f, &shopX, &shopY);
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
		WorldToScreen(16.f, 0.f, &bossX, &bossY);
		const float pulse = 0.55f + sinf(elapsedSeconds * 2.4f) * 0.18f;
		m_Renderer->DrawCircle(bossX, bossY + 52.f, 44.f + pulse * 10.f, 24, 1.8f, 0.12f, 0.10f, 0.18f);
		m_Renderer->DrawRect(bossX, bossY + 28.f, 54.f, 56.f, 0.36f, 0.05f, 0.06f);
		m_Renderer->DrawCircle(bossX, bossY + 67.f, 18.f, 18, 3.8f, 0.18f, 0.10f);
	}
}
float PrototypeWorld::Noise(int x, int y, int salt) const
{
	unsigned int value = static_cast<unsigned int>(x) * 374761393u + static_cast<unsigned int>(y) * 668265263u + static_cast<unsigned int>(salt) * 1442695041u;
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

	for (int diagonal = -18; diagonal <= 18; ++diagonal)
	{
		for (int tileX = centerTileX - 14; tileX <= centerTileX + 14; ++tileX)
		{
			const int tileY = centerTileY + diagonal - (tileX - centerTileX);

			if (!IsChunkActive(tileX, tileY)) continue;
			float screenX = 0.f;
			float screenY = 0.f;
			WorldToScreen(static_cast<float>(tileX), static_cast<float>(tileY), &screenX, &screenY);
			const float feature = Noise(tileX, tileY, 81);

			if (feature > 0.87f)
			{
				DrawBuilding(tileX, tileY, screenX, screenY);
			}
			else if (feature > 0.66f)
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

void PrototypeWorld::DrawGround()
{
	const int centerTileX = static_cast<int>(floorf(m_CameraX));
	const int centerTileY = static_cast<int>(floorf(m_CameraY));

	for (int diagonal = -18; diagonal <= 18; ++diagonal)
	{
		for (int tileX = centerTileX - 14; tileX <= centerTileX + 14; ++tileX)
		{
			const int tileY = centerTileY + diagonal - (tileX - centerTileX);

			if (!IsChunkActive(tileX, tileY)) continue;
			float screenX = 0.f;
			float screenY = 0.f;
			WorldToScreen(static_cast<float>(tileX), static_cast<float>(tileY), &screenX, &screenY);
			const float noise = Noise(tileX, tileY, 31);
			const bool safeRoute = tileX >= -2 && tileX <= 16 && std::abs(tileY) <= 1;
			const bool roadway = safeRoute || ((tileX - tileY) % 9 == 0) || ((tileX + tileY) % 13 == 0);
			const float base = roadway ? 0.055f : 0.075f + noise * 0.04f;
			m_Renderer->DrawDiamond(screenX, screenY, kTileWidth + 1.f, kTileHeight + 1.f, base, base + 0.026f, base + 0.033f);

			if (roadway && Noise(tileX, tileY, 32) > 0.52f)
			{
				m_Renderer->DrawLine(screenX - 8.f, screenY - 4.f, screenX + 8.f, screenY + 4.f, 1.3f, 0.48f, 0.39f, 0.16f, 0.45f);
			}
		}
	}
}

void PrototypeWorld::DrawBuilding(int tileX, int tileY, float screenX, float screenY)
{
	const float height = 72.f + Noise(tileX, tileY, 91) * 110.f;
	const float width = 48.f + Noise(tileX, tileY, 92) * 30.f;
	const float roofY = screenY + height;
	m_Renderer->DrawDiamond(screenX, roofY, width, width * 0.46f, 0.10f, 0.16f, 0.17f);
	const float leftWall[] = { screenX - width * 0.5f, roofY, screenX, roofY - width * 0.23f, screenX, screenY - width * 0.23f, screenX - width * 0.5f, screenY };
	const float rightWall[] = { screenX, roofY - width * 0.23f, screenX + width * 0.5f, roofY, screenX + width * 0.5f, screenY, screenX, screenY - width * 0.23f };
	m_Renderer->DrawPolygon(leftWall, 4, 0.055f, 0.105f, 0.115f);
	m_Renderer->DrawPolygon(rightWall, 4, 0.035f, 0.071f, 0.082f);

	if (Noise(tileX, tileY, 93) > 0.46f)
	{
		m_Renderer->DrawRect(screenX + width * 0.17f, screenY + height * 0.42f, 6.f, 11.f, 0.85f, 0.48f, 0.13f, 0.82f);
	}
	if (Noise(tileX, tileY, 94) > 0.72f)
	{
		m_Renderer->DrawLine(screenX - width * 0.25f, roofY + 4.f, screenX + width * 0.08f, roofY + 24.f, 2.f, 0.32f, 0.37f, 0.34f);
	}
}

void PrototypeWorld::DrawStreetProp(int tileX, int tileY, float screenX, float screenY, float elapsedSeconds)
{
	const float type = Noise(tileX, tileY, 101);

	if (type > 0.6f)
	{
		m_Renderer->DrawLine(screenX, screenY, screenX, screenY + 40.f, 3.f, 0.12f, 0.19f, 0.20f);
		const float flicker = 0.35f + 0.22f * sinf(elapsedSeconds * 4.f + tileX * 2.f);
		m_Renderer->DrawCircle(screenX, screenY + 42.f, 7.f + flicker * 7.f, 16, 2.40f, 0.62f, 0.10f, flicker);
		m_Renderer->DrawCircle(screenX, screenY + 42.f, 4.f, 12, 5.00f, 1.65f, 0.22f);
	}
	else
	{
		m_Renderer->DrawDiamond(screenX, screenY + 5.f, 24.f, 12.f, 0.17f, 0.22f, 0.22f);
		m_Renderer->DrawRect(screenX, screenY + 10.f, 13.f, 7.f, 0.22f, 0.27f, 0.27f);
	}
}

void PrototypeWorld::DrawCharacter(float screenX, float screenY, bool legacy, bool moving)
{
	const float bob = moving ? sinf((m_PlayerX + m_PlayerY) * 4.f) * 2.f : 0.f;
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
void PrototypeWorld::DrawHud(float elapsedSeconds)
{
	const float left = -static_cast<float>(m_WindowWidth) * 0.5f + 42.f;
	const float top = static_cast<float>(m_WindowHeight) * 0.5f - 38.f;
	m_Renderer->DrawRect(left + 102.f, top - 22.f, 210.f, 108.f, 0.018f, 0.032f, 0.039f, 0.82f);
	const float values[] = { m_Health, m_Stamina, m_Thirst, m_Contamination };
	const float colors[][3] = { { 0.82f, 0.22f, 0.19f }, { 0.24f, 0.72f, 0.66f }, { 0.26f, 0.55f, 0.89f }, { 0.88f, 0.67f, 0.19f } };

	for (int index = 0; index < 4; ++index)
	{
		const float y = top - 18.f - index * 15.f;
		m_Renderer->DrawRect(left + 104.f, y, 166.f, 7.f, 0.05f, 0.08f, 0.09f, 0.95f);
		m_Renderer->DrawRect(left + 21.f + values[index] * 0.83f, y, values[index] * 1.66f, 5.f, colors[index][0], colors[index][1], colors[index][2]);
	}
	m_Renderer->DrawRect(left + 104.f, top - 82.f, 166.f, 7.f, 0.05f, 0.08f, 0.09f, 0.95f);
	m_Renderer->DrawRect(left + 21.f + (m_CombatExperience / (m_CombatLevel * 60.f)) * 0.83f, top - 82.f, (m_CombatExperience / (m_CombatLevel * 60.f)) * 1.66f, 5.f, 0.94f, 0.42f, 0.18f);
	m_Renderer->DrawRect(left + 104.f, top - 97.f, 166.f, 7.f, 0.05f, 0.08f, 0.09f, 0.95f);
	m_Renderer->DrawRect(left + 21.f + (m_SurvivalExperience / (m_SurvivalLevel * 55.f)) * 0.83f, top - 97.f, (m_SurvivalExperience / (m_SurvivalLevel * 55.f)) * 1.66f, 5.f, 0.30f, 0.78f, 0.42f);

	if (!m_BossDefeated)
	{
		m_Renderer->DrawRect(0.f, static_cast<float>(m_WindowHeight) * 0.5f - 34.f, 310.f, 11.f, 0.10f, 0.03f, 0.04f, 0.90f);
		m_Renderer->DrawRect(-155.f + (m_BossHealth / 260.f) * 155.f, static_cast<float>(m_WindowHeight) * 0.5f - 34.f, (m_BossHealth / 260.f) * 310.f, 7.f, 0.92f, 0.12f, 0.10f);
	}

	const float signal = 0.48f + 0.34f * sinf(elapsedSeconds * 2.8f);
	m_Renderer->DrawCircle(static_cast<float>(m_WindowWidth) * 0.5f - 62.f, static_cast<float>(m_WindowHeight) * 0.5f - 58.f, 22.f + signal * 10.f, 24, 0.95f, 0.58f, 0.17f, 0.10f);
	m_Renderer->DrawLine(static_cast<float>(m_WindowWidth) * 0.5f - 62.f, static_cast<float>(m_WindowHeight) * 0.5f - 75.f, static_cast<float>(m_WindowWidth) * 0.5f - 62.f, static_cast<float>(m_WindowHeight) * 0.5f - 42.f, 2.f, 0.98f, 0.75f, 0.24f);

	if (m_InteractionPulse > 0.f)
	{
		m_Renderer->DrawCircle(0.f, -static_cast<float>(m_WindowHeight) * 0.5f + 84.f, 34.f + sinf(elapsedSeconds * 8.f) * 5.f, 28, 0.84f, 0.52f, 0.18f, 0.32f);
	}
}
