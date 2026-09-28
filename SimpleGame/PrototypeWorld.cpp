#include "stdafx.h"
#include "PrototypeWorld.h"
#include "ScreenScale.h"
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
	const float kPlayerSpeed = PlayerMotion::WalkSpeed;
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
	SetDialogue("[정착] 10개 마을이 월드에서 생활합니다. I 마을 / E 대화 / Y 지원 / P 연구 / U 공개. Q 조사와 K 학습으로 새 지식의 단서를 찾으세요.");

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		m_Loot[index].worldX += m_StartX + (Noise(index, 1, 2001) - 0.5f) * 1.2f;
		m_Loot[index].worldY += m_StartY + (Noise(index, 2, 2002) - 0.5f) * 1.6f;
	}

	RebuildSceneGraph();
}

void PrototypeWorld::RebuildSceneGraph()
{
	m_SceneGraph.Clear();
	m_FacilityActors.clear();
	m_ResidentActors.clear();

	m_PlayerActor = m_SceneGraph.AddActor(ActorType::Player, m_PlayerX, m_PlayerY, 30);
	m_WeaponShopActor = m_SceneGraph.AddActor(ActorType::WeaponShop, m_StartX - 2.f, static_cast<float>(m_StartY), 20);
	m_BossActor = m_SceneGraph.AddActor(ActorType::Boss, m_StartX + 16.f, static_cast<float>(m_StartY), 25);

	for (const Facility& facility : m_Facilities)
	{
		m_FacilityActors.push_back(m_SceneGraph.AddActor(ActorType::Facility,
			static_cast<float>(facility.x), static_cast<float>(facility.y), 10));
	}

	for (const ResidentNpc& resident : m_Residents)
	{
		m_ResidentActors.push_back(m_SceneGraph.AddActor(ActorType::Resident,
			resident.worldX, resident.worldY, 20));
	}

	for (int index = 0; index < static_cast<int>(m_Loot.size()); ++index)
	{
		const LootItem& loot = m_Loot[index];
		m_LootActors[index] = m_SceneGraph.AddActor(ActorType::Loot, loot.worldX, loot.worldY, 22);
	}

	SyncSceneActors();
	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, kActiveChunkRadius);
}

void PrototypeWorld::SyncSceneActors()
{
	Actor* player = m_SceneGraph.FindActor(m_PlayerActor);

	if (player != nullptr)
	{
		player->SetPosition(m_PlayerX, m_PlayerY);
	}
}

bool PrototypeWorld::IsActorActive(ActorId id) const
{
	return m_SceneGraph.IsActorActive(id);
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
    const float motionDt=(std::max)(0.f,(std::min)(deltaTime,.25f));
    const auto previousMotion=m_PlayerMotion;
    float actualDistance=0.f;
	m_WorldSeconds += motionDt;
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
		const float distance = (m_RunHeld?PlayerMotion::RunSpeed:kPlayerSpeed) * motionDt;
		const int steps = static_cast<int>(ceilf(distance / 0.1f));
		for (int step = 0; step < steps; ++step)
		{
			const float dx = worldMoveX * distance / steps;
			const float dy = worldMoveY * distance / steps;
			if (CanWalk(m_PlayerX + dx, m_PlayerY)) m_PlayerX += dx;
			if (CanWalk(m_PlayerX, m_PlayerY + dy)) m_PlayerY += dy;
		}
		const float traveled = hypotf(m_PlayerX - oldX, m_PlayerY - oldY);
        actualDistance=traveled;
		m_PlayerMoving = traveled > 0.0001f;
        if(m_PlayerMoving) {
            const float dx=m_PlayerX-oldX,dy=m_PlayerY-oldY;
            m_PlayerFacing=PlayerMotion::Direction(dx-dy,dx+dy);
        } else m_PlayerFacing=PlayerMotion::Direction(screenMoveX,screenMoveY);
		m_Stamina = fmaxf(18.f, m_Stamina - traveled * (m_RunHeld?.66f:.22f));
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
    m_PlayerMotion=m_PlayerMoving?(m_RunHeld?PlayerMotion::Run:PlayerMotion::Walk):PlayerMotion::Idle;
    if((previousMotion==PlayerMotion::Idle)!=(m_PlayerMotion==PlayerMotion::Idle)) {
        m_PlayerGaitPhase=0.f;
        m_PlayerEntryDistance=0.f;
    }
    if(m_PlayerMotion!=PlayerMotion::Idle) m_PlayerEntryDistance+=actualDistance;
    m_PlayerGaitPhase=PlayerMotion::Advance(m_PlayerGaitPhase,actualDistance,m_PlayerMotion,motionDt);
	m_Thirst = fmaxf(0.f, m_Thirst - deltaTime * 0.12f);
	m_CameraX += (m_PlayerX - m_CameraX) * fminf(1.f, deltaTime * 5.f);
	m_CameraY += (m_PlayerY - m_CameraY) * fminf(1.f, deltaTime * 5.f);
	SyncSceneActors();
	for(size_t i=0;i<m_Residents.size();++i) {
		ResidentNpc& npc=m_Residents[i];
		if(npc.rethinkAt<=m_WorldSeconds) {
			Village& village=m_Villages[npc.village];
			const int cycle=int(m_WorldSeconds/11.f)+int(i);
			const Facility* workplace=nullptr;
			const int facility=npc.role==0?village.storage:(npc.role==1?village.kitchen:village.square);
			if(facility>=0) workplace=&m_Facilities[facility];
			const float targetX=workplace?float(workplace->x):float(village.hubX);
			const float targetY=workplace?float(workplace->y-WorldContent::FacilityParcelRadius(workplace->type)-2):float(village.hubY);
			bool found=false;
			for(int radius=0;radius<=8 && !found;++radius)
				for(int offset=0;offset<8 && !found;++offset) {
					const int dx=((offset+cycle)%3-1)*radius;
					const int dy=(((offset+cycle)/3)%3-1)*radius;
					const float x=targetX+dx,y=targetY+dy;
					if(CanWalk(x,y)) {npc.goalX=x;npc.goalY=y;found=true;}
				}
			npc.rethinkAt=m_WorldSeconds+11.f;
			++npc.workDone;
			if(npc.role==0) ++village.materials;
			if(npc.role==1) village.food=(std::min)(20,village.food+1);
			if(npc.role==2 && npc.personalKnowledge<m_PublicKnowledge && npc.workDone%2==0)
				++npc.personalKnowledge;
			if(npc.role==2 && npc.personalKnowledge>0 && npc.workDone%3==0)
				++village.improvements;
		}
		const float dx=npc.goalX-npc.worldX,dy=npc.goalY-npc.worldY;
		const float distance=sqrtf(dx*dx+dy*dy);
		if(distance>0.12f) {
			const float step=(std::min)(distance,motionDt*1.25f);
			const float x=npc.worldX+dx/distance*step,y=npc.worldY+dy/distance*step;
			if(CanWalk(x,npc.worldY)) npc.worldX=x;
			if(CanWalk(npc.worldX,y)) npc.worldY=y;
			Actor* actor=m_SceneGraph.FindActor(m_ResidentActors[i]);
			if(actor) actor->SetPosition(npc.worldX,npc.worldY);
		}
	}
	m_SceneGraph.Update(deltaTime);
	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, kActiveChunkRadius);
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
	const int npc=FindNearbyResident();
	if (npc < 0)
	{
		SetDialogue("[시스템] 이 근처에는 대화할 생존자가 없습니다. 불빛이나 무전 신호를 따라가 보세요.");
		std::cout << "[시스템] 이 근처에는 대화할 생존자가 없습니다. 불빛이나 무전 신호를 따라가 보세요.\n";
		return;
	}
	m_InteractionPulse = 2.5f;
	m_Residents[npc].relationship=(std::min)(100,m_Residents[npc].relationship+2);
	PrintGeneratedNpcDialogue();
}

void PrototypeWorld::HelpResident()
{
	const int index=FindNearbyResident();
	if(index<0) {SetDialogue("[지원] 주민에게 가까이 가서 Y를 누르세요.");return;}
	ResidentNpc& npc=m_Residents[index];
	Village& village=m_Villages[npc.village];
	if(m_Resources[5]>0) {--m_Resources[5];village.food+=2;}
	else if(m_Resources[0]>0) {--m_Resources[0];++village.materials;}
	else {SetDialogue("[지원] 작물이나 목재를 채집해 주민에게 가져오세요. G 채집 / B 배낭");return;}
	npc.relationship=(std::min)(100,npc.relationship+15);
	SetDialogue("[마을 지원] 물자가 공동 거점에 전달되었습니다. 이 주민의 신뢰가 높아졌습니다. I 마을 상태");
}

void PrototypeWorld::PioneerKnowledge()
{
	if(m_PlayerDiscovery>0) {SetDialogue("[근본 연구] 이미 이 시제품의 첫 지식 경계를 개척했습니다. U로 주민에게 공개하세요.");return;}
	if(m_Knowledge[1]<1) {SetDialogue("[근본 연구] 먼저 시설을 Q로 조사하고 K로 기계 분야 자료를 학습하세요.");return;}
	int home=-1;
	for(int i=0;i<int(m_Facilities.size());++i)
		if(m_Facilities[i].type==20 && m_Facilities[i].district==m_Cities[m_StartCity].firstDistrict) {home=i;break;}
	if(home<0 || hypotf(m_PlayerX-m_Facilities[home].x,m_PlayerY-m_Facilities[home].y)>12.f) {
		SetDialogue("[근본 연구] 시작 마을의 개인 주거·작업대로 돌아가 P를 누르세요.");return;
	}
	m_PlayerDiscovery=1;
	SetDialogue("[근본 연구] 플레이어가 복구 동력의 새로운 원리를 처음 확정했습니다. NPC는 이 경계를 독자적으로 넘지 못합니다. U로 공개하면 주민이 개선·보급합니다.");
}

void PrototypeWorld::ShareKnowledge()
{
	const int index=FindNearbyResident();
	if(index<0) {SetDialogue("[지식 공개] 주민에게 가까이 가서 U를 누르세요.");return;}
	if(m_PlayerDiscovery<=m_PublicKnowledge) {SetDialogue("[지식 공개] 공개할 새로운 근본 지식이 없습니다. Q 조사 / K 학습 / P 연구");return;}
	m_PublicKnowledge=m_PlayerDiscovery;
	ResidentNpc& npc=m_Residents[index];
	npc.personalKnowledge=(std::max)(npc.personalKnowledge,m_PublicKnowledge);
	npc.relationship=(std::min)(100,npc.relationship+12);
	SetDialogue("[지식 공개] 새로운 원리가 사회에 공유되었습니다. 주민들은 시간에 따라 학습하고 기존 기술을 개선하지만 다음 경계는 스스로 해금하지 못합니다.");
}

void PrototypeWorld::ShowVillage()
{
	int nearest=0;float distance=1e30f;
	for(int i=0;i<int(m_Villages.size());++i) {
		const float dx=m_PlayerX-m_Villages[i].hubX,dy=m_PlayerY-m_Villages[i].hubY;
		if(dx*dx+dy*dy<distance) {distance=dx*dx+dy*dy;nearest=i;}
	}
	const Village& v=m_Villages[nearest];
	int people=0,trust=0;
	for(const ResidentNpc& npc:m_Residents) if(npc.village==nearest) {++people;trust+=npc.relationship;}
	SetDialogue("[집단 마을] "+std::to_string(nearest+1)+"번 거점 · 주민 "+std::to_string(people)+
		"명 · 식량 "+std::to_string(v.food)+" · 자재 "+std::to_string(v.materials)+
		" · 개선 "+std::to_string(v.improvements)+"\n관계 합계 "+std::to_string(trust)+
		" · 공개 지식 "+std::to_string(m_PublicKnowledge)+" · 플레이어 개척 "+std::to_string(m_PlayerDiscovery)+
		"\nE 대화 / Y 물자 지원 / P 근본 연구 / U 지식 공개");
}

void PrototypeWorld::SetDialogue(const std::string& utf8Text)
{
	m_InspectionPanel=false;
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
	Actor* itemActor = m_SceneGraph.FindActor(m_LootActors[itemIndex]);

	if (itemActor != nullptr) itemActor->SetEnabled(false);

	m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, kActiveChunkRadius);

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
		const Actor* actor = m_SceneGraph.FindActor(m_LootActors[index]);

		if (item.collected || actor == nullptr || !actor->IsActive()) continue;
		const float dx = actor->GetWorldX() - m_PlayerX;
		const float dy = actor->GetWorldY() - m_PlayerY;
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
	const Actor* shop = m_SceneGraph.FindActor(m_WeaponShopActor);

	if (shop == nullptr || !shop->IsActive()) return false;

	const float dx = shop->GetWorldX() - m_PlayerX;
	const float dy = shop->GetWorldY() - m_PlayerY;
	return dx * dx + dy * dy < 5.8f;
}

bool PrototypeWorld::IsBossInRange(float range) const
{
	const Actor* boss = m_SceneGraph.FindActor(m_BossActor);

	if (m_BossDefeated || boss == nullptr || !boss->IsActive()) return false;

	const float dx = boss->GetWorldX() - m_PlayerX;
	const float dy = boss->GetWorldY() - m_PlayerY;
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
		Actor* boss = m_SceneGraph.FindActor(m_BossActor);
		Actor* reward = m_SceneGraph.FindActor(m_LootActors[4]);

		if (boss != nullptr) boss->SetEnabled(false);

		if (reward != nullptr)
		{
			reward->SetPosition(m_Loot[4].worldX, m_Loot[4].worldY);
			reward->SetEnabled(true);
		}

		m_SceneGraph.Cull(m_CameraX, m_CameraY, kChunkTileSize, kActiveChunkRadius);
		SetDialogue("[보스 처치] 폐기형 수호자가 멈췄습니다. 강화 부품이 드랍되었습니다.");
		return;
	}

	SetDialogue(std::string("[전투] ") + action + " 보스 체력이 감소했습니다.");
}

void PrototypeWorld::DrawLevelObject(int kind, int index, float elapsedSeconds)
{
    if(m_Renderer->HasPhotoAssets())
    {
        if(kind==0)
        {
            const Actor* shop=m_SceneGraph.FindActor(m_WeaponShopActor);
            if(shop==nullptr || !shop->IsActive()) return;
            float sx,sy;
            WorldToScreen(shop->GetWorldX(),shop->GetWorldY(),&sx,&sy);
            m_Renderer->DrawGroundShadow(sx+4.f,sy-4.f,42.f,13.f,0.70f);
            m_Renderer->DrawSprite(8,0,sx,sy-5.f,42.f,36.f,0.94f);
            m_Renderer->DrawSprite(7,2,sx+40.f,sy-4.f,WorldContent::kHumanSpriteWidth,WorldContent::kNpcScreenHeight,0.92f);
            return;
        }
        if(kind==1)
        {
            const LootItem& item=m_Loot[index];
            const Actor* actor=m_SceneGraph.FindActor(m_LootActors[index]);
            if(item.collected || actor==nullptr || !actor->IsActive()) return;
            float sx,sy;
            WorldToScreen(actor->GetWorldX(),actor->GetWorldY(),&sx,&sy);
            const int quadrant=item.type==ItemType::MedKit?2:
                item.type==ItemType::ExperienceChip ||
                item.type==ItemType::WeaponUpgrade?3:1;
            const float bob=sinf(elapsedSeconds*2.f+actor->GetWorldX())*1.2f;
            m_Renderer->DrawGroundShadow(sx,sy-4.f,18.f,6.f,0.52f);
            m_Renderer->DrawSprite(8,quadrant,sx,sy-5.f+bob,
                quadrant==1?20.f:18.f,quadrant==1?17.f:16.f,0.96f);
            return;
        }
        const Actor* boss=m_SceneGraph.FindActor(m_BossActor);
        if(m_BossDefeated || boss==nullptr || !boss->IsActive()) return;
        float sx,sy;
        WorldToScreen(boss->GetWorldX(),boss->GetWorldY(),&sx,&sy);
        m_Renderer->DrawGroundShadow(sx+5.f,sy-7.f,62.f,19.f,0.78f);
        m_Renderer->DrawSprite(7,3,sx,sy-9.f,WorldContent::kHumanSpriteWidth*1.35f,WorldContent::kBossScreenHeight,0.94f);
        return;
    }
    if(kind==0)
    {
        const Actor* shop=m_SceneGraph.FindActor(m_WeaponShopActor);
        if(shop==nullptr || !shop->IsActive()) return;
        float sx,sy;
        WorldToScreen(shop->GetWorldX(),shop->GetWorldY(),&sx,&sy);
        m_Renderer->DrawRect(sx,sy+34.f,62.f,40.f,0.13f,0.20f,0.19f);
        m_Renderer->DrawDiamond(sx,sy+56.f,72.f,30.f,0.20f,0.32f,0.28f);
        m_Renderer->DrawRect(sx,sy+36.f,14.f,8.f,4.f,1.35f,0.18f);
        return;
    }
    if(kind==1)
    {
        const LootItem& item=m_Loot[index];
        const Actor* actor=m_SceneGraph.FindActor(m_LootActors[index]);
        if(item.collected || actor==nullptr || !actor->IsActive()) return;
        float sx,sy;
        WorldToScreen(actor->GetWorldX(),actor->GetWorldY(),&sx,&sy);
        const float pulse=0.52f+sinf(elapsedSeconds*3.f+actor->GetWorldX())*0.20f;
        float red=0.22f,green=0.62f,blue=0.88f;
        if(item.type==ItemType::Food) {red=0.74f;green=0.72f;blue=0.24f;}
        if(item.type==ItemType::MedKit) {red=0.86f;green=0.24f;blue=0.30f;}
        if(item.type==ItemType::WeaponUpgrade) {red=0.96f;green=0.52f;blue=0.14f;}
        if(item.type==ItemType::ExperienceChip) {red=0.55f;green=0.25f;blue=0.95f;}
        m_Renderer->DrawCircle(sx,sy+12.f,22.f+pulse*10.f,16,red,green,blue,0.13f);
        m_Renderer->DrawRect(sx,sy+8.f,17.f,12.f,red*2.4f,green*2.4f,blue*2.4f);
        return;
    }
    const Actor* boss=m_SceneGraph.FindActor(m_BossActor);
    if(m_BossDefeated || boss==nullptr || !boss->IsActive()) return;
    float sx,sy;
    WorldToScreen(boss->GetWorldX(),boss->GetWorldY(),&sx,&sy);
    const float pulse=0.55f+sinf(elapsedSeconds*2.4f)*0.18f;
    m_Renderer->DrawCircle(sx,sy+52.f,44.f+pulse*10.f,24,1.8f,0.12f,0.10f,0.18f);
    m_Renderer->DrawRect(sx,sy+28.f,54.f,56.f,0.36f,0.05f,0.06f);
    m_Renderer->DrawCircle(sx,sy+67.f,18.f,18,3.8f,0.18f,0.10f);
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
	return SceneGraph::IsInActiveChunk(static_cast<float>(tileX), static_cast<float>(tileY),
		m_CameraX, m_CameraY, kChunkTileSize, kActiveChunkRadius);
}

int PrototypeWorld::FindNearbyResident() const
{
	int nearestIndex = -1;
	float nearestDistance = 2.6f;

	for (int index = 0; index < static_cast<int>(m_Residents.size()); ++index)
	{
		const Actor* actor = m_SceneGraph.FindActor(m_ResidentActors[index]);

		if (actor == nullptr || !actor->IsActive()) continue;
		const float deltaX = actor->GetWorldX() - m_PlayerX;
		const float deltaY = actor->GetWorldY() - m_PlayerY;
		const float distance = sqrtf(deltaX * deltaX + deltaY * deltaY);

		if (distance < nearestDistance)
		{
			nearestDistance = distance;
			nearestIndex = index;
		}
	}
	return nearestIndex;
}

float PrototypeWorld::PerspectiveScale(float worldX, float worldY) const
{
    // Orthographic isometric projection: camera motion only translates the world.
    // Ground, facades, shadows and signs must never change size while walking.
    (void)worldX;(void)worldY;
    return 1.f;
}

void PrototypeWorld::WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const
{
    const float localX=worldX-m_CameraX,localY=worldY-m_CameraY;
    const float scale=PerspectiveScale(worldX,worldY);
    *screenX=(localX-localY)*(kTileWidth*0.5f)*scale;
    *screenY=((localX+localY)*(kTileHeight*0.5f)-28.f)*scale;
}

void PrototypeWorld::Render(float elapsedSeconds)
{
    m_Renderer->SetTerrainCamera(m_CameraX,m_CameraY);
    const float entryDistance=m_PlayerMotion==PlayerMotion::Run?.18f:.12f;
    const float entryBlend=(std::min)(1.f,m_PlayerEntryDistance/entryDistance);
    m_Renderer->SetPlayerAnimation(int(m_PlayerMotion),m_PlayerFacing,m_PlayerGaitPhase,entryBlend);
    m_Renderer->BeginFrame(elapsedSeconds);
    for(int band=0;band<8;++band)
    {
        const float y=-360.f+band*92.f;
        const float tint=float(band)/7.f;
        m_Renderer->DrawRect(0.f,y,float(m_WindowWidth),96.f,
            0.025f+tint*0.025f,0.055f+tint*0.045f,0.072f+tint*0.052f);
    }
    DrawGround();
    const int centerX=int(floorf(m_CameraX)),centerY=int(floorf(m_CameraY));
    std::vector<int> visibleFacilities;
    visibleFacilities.reserve(64);
    struct RenderActor { const Actor* actor; int kind; int index; };
    std::vector<RenderActor> actors;
    actors.reserve(m_Residents.size()+m_Loot.size()+3);
    auto addActor=[&](ActorId id,int kind,int index) {
        const Actor* actor=m_SceneGraph.FindActor(id);
        if(actor && actor->IsActive()) actors.push_back({actor,kind,index});
    };
    addActor(m_WeaponShopActor,0,0);
    for(int index=0;index<int(m_Loot.size());++index)
        if(!m_Loot[index].collected) addActor(m_LootActors[index],1,index);
    for(int index=0;index<int(m_Residents.size());++index)
        addActor(m_ResidentActors[index],2,index);
    if(!m_BossDefeated) addActor(m_BossActor,3,0);
    addActor(m_PlayerActor,4,0);
    auto inLayer=[&](float x,float y,int diagonal) {
        const float depth=x+y-float(centerX+centerY);
        return depth<=float(diagonal) && depth>float(diagonal-1);
    };
    auto paintAt=[&](float x,float y,auto draw) {
        float sx,sy;
        WorldToScreen(x,y,&sx,&sy);
        if(fabsf(sx)>m_WindowWidth*0.5f+190.f ||
           sy< -m_WindowHeight*0.5f-280.f || sy>m_WindowHeight*0.5f+100.f) return;
        m_Renderer->SetObjectScale(sx,sy,PerspectiveScale(x,y));
        draw(sx,sy);
        m_Renderer->ResetObjectScale();
    };
    // The camera looks from the negative x+y direction. Process each world
    // diagonal back to front; actors and signs share the same depth layers.
    for(int diagonal=60;diagonal>=-60;--diagonal)
    {
        for(int tileX=centerX-30;tileX<=centerX+30;++tileX)
        {
            const int tileY=centerY+diagonal-(tileX-centerX);
            if(std::abs(tileY-centerY)>30) continue;
            float sx,sy;
            WorldToScreen(float(tileX),float(tileY),&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+140.f ||
               sy< -m_WindowHeight*0.5f-290.f || sy>m_WindowHeight*0.5f+40.f) continue;
            const int facility=FacilityAt(tileX,tileY);
            if(facility>=0 && IsActorActive(m_FacilityActors[facility]))
            {
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawFacility(m_Facilities[facility],x,y);
                });
                visibleFacilities.push_back(facility);
                continue;
            }
            if(tileX>=-kWorldExtent && tileX<=kWorldExtent &&
               tileY>=-kWorldExtent && tileY<=kWorldExtent &&
               m_FacilityFootprints[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent]) continue;
            const int building=BuildingAt(tileX,tileY);
            if(building>=0)
            {
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawBuilding(tileX,tileY,x,y);
                });
                continue;
            }
            if(tileX>=-kWorldExtent && tileX<=kWorldExtent &&
               tileY>=-kWorldExtent && tileY<=kWorldExtent &&
               (m_BuildingFootprints[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent] ||
                m_BuildingAccess[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent] ||
                m_FacilityAccess[(tileY+kWorldExtent)*kWorldSide+tileX+kWorldExtent] ||
                m_SidewalkTiles[(tileY+kWorldExtent)*kWorldSide+
                   tileX+kWorldExtent])) continue;
            const Terrain terrain=GetTerrain(tileX,tileY);
            bool nearAccess=false;
            if(terrain==Terrain::Forest || terrain==Terrain::Mountain) {
                for(int oy=-2;oy<=2 && !nearAccess;++oy) for(int ox=-2;ox<=2;++ox) {
                    const int ax=tileX+ox,ay=tileY+oy;
                    if(abs(ax)>=kWorldExtent || abs(ay)>=kWorldExtent) continue;
                    const int cell=(ay+kWorldExtent)*kWorldSide+ax+kWorldExtent;
                    if(m_FacilityAccess[cell] || m_BuildingAccess[cell]) {nearAccess=true;break;}
                }
            }
            if(!nearAccess && (terrain==Terrain::Forest || terrain==Terrain::Mountain) &&
               Noise(tileX,tileY,310)>(terrain==Terrain::Forest?0.74f:0.60f))
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawTerrainDecoration(tileX,tileY,x,y);
                });
            if(terrain==Terrain::Ruin)
            {
                const float prominence=Noise(tileX,tileY,390);
                if(prominence>0.35f)
                    paintAt(float(tileX),float(tileY),[&](float x,float y) {
                        DrawUrbanDebris(tileX,tileY,x,y,prominence>0.86f);
                    });
            }
            else if(terrain==Terrain::Rubble)
                paintAt(float(tileX),float(tileY),[&](float x,float y) {
                    DrawStreetProp(tileX,tileY,x,y,elapsedSeconds);
                });
        }
        // A sign is anchored three tiles toward the viewer from its facade.
        // Nearby buildings can occlude it only when they are truly in front.
        for(int facility:visibleFacilities)
        {
            const Facility& site=m_Facilities[facility];
            if(site.x+site.y-WorldContent::FacilityParcelRadius(site.type)-1-centerX-centerY!=diagonal) continue;
            paintAt(float(site.x),float(site.y-WorldContent::FacilityParcelRadius(site.type)-1),[&](float,float) {
                DrawFacilitySign(site);
            });
        }
        for(const BuildingParcel& parcel:m_Buildings) {
            const int dx=parcel.x+parcel.facingX,dy=parcel.y+parcel.facingY;
            if(dx+dy-centerX-centerY!=diagonal ||
               abs(dx-centerX)>25 || abs(dy-centerY)>25) continue;
            paintAt(float(dx),float(dy),[&](float,float) {
                DrawAddressSign(float(dx)-parcel.facingY*0.30f,
                    float(dy)+parcel.facingX*0.30f,parcel.number,false);
            });
        }
        for(const RenderActor& entry:actors)
        {
            const float x=entry.actor->GetWorldX(),y=entry.actor->GetWorldY();
            if(!inLayer(x,y,diagonal)) continue;
            paintAt(x,y,[&](float sx,float sy) {
                if(entry.kind==2)
                    DrawCharacter(sx,sy,m_Residents[entry.index].isLegacy,false);
                else if(entry.kind==4)
                    DrawCharacter(sx,sy,false,m_PlayerMoving,true);
                else DrawLevelObject(entry.kind,entry.index,elapsedSeconds);
            });
        }
    }
    DrawHud(elapsedSeconds);
    m_Renderer->EndFrame();
}

float PrototypeWorld::RiverCenterSmooth(float x) const
{
    const float phase=float(m_WorldSeed&1023u)*0.00614192f;
    return -95.f+0.13f*x+27.f*sinf(x*0.010f+phase)+
        8.f*sinf(x*0.033f+phase*1.7f);
}

float PrototypeWorld::RiverHalfWidthSmooth(float x) const
{
    const float phase=float((m_WorldSeed>>10)&1023u)*0.00614192f;
    return 5.f+1.4f*sinf(x*0.018f+phase);
}

bool PrototypeWorld::IsRiverWater(float x,float y) const
{
    return x>-900.f && x<850.f &&
        fabsf(y-RiverCenterSmooth(x))<RiverHalfWidthSmooth(x);
}

float PrototypeWorld::RiverCenterAt(int x) const
{
    return RiverCenterSmooth(float(x));
}

float PrototypeWorld::RiverHalfWidthAt(int x) const
{
    return RiverHalfWidthSmooth(float(x));
}

PrototypeWorld::Terrain PrototypeWorld::GetBaseTerrain(int x, int y) const
{
    // Geography is resolved before any road, rail or parcel is laid down.
    const float river=RiverCenterAt(x),riverDistance=fabsf(y-river);
    const float riverWidth=RiverHalfWidthAt(x);
    if(x>-900 && x<850 && riverDistance<riverWidth) return Terrain::Water;
    const float coastPhase=float((m_WorldSeed>>20)&511u)*0.01227f;
    if((x<-785+int(13.f*sinf(y*0.014f+coastPhase)) && y>190) ||
       (y>835+int(16.f*sinf(x*0.012f+coastPhase)) && (x<-290 || x>420)))
        return Terrain::Water;
    // Riparian ground remains unbuilt even where it cuts through a city.
    if(x>-900 && x<850 && riverDistance<riverWidth+3.5f) return Terrain::Field;
    for(int cityIndex=0;cityIndex<int(m_Cities.size());++cityIndex)
    {
        const City& city=m_Cities[cityIndex];
        const int dx=x-city.x,dy=y-city.y;
        if(dx*dx+dy*dy<city.radius*city.radius)
        {
            const float radial=hypotf(float(dx),float(dy))/float(city.radius);
            const float blocks=Noise(x/9,y/9,81)*0.62f+Noise(x,y,91)*0.38f;
            const float threshold=0.40f+radial*0.17f+(cityIndex==0?-0.03f:0.f);
            return blocks>threshold?Terrain::Ruin:Terrain::Rubble;
        }
    }
    const float ridge=Noise(x/32,y/32,277)*0.65f+Noise(x/9,y/9,279)*0.35f;
    if((x>150 && y<120 && ridge>0.50f) ||
       (x>380 && y>100 && ridge>0.67f) ||
       (y<-400 && ridge>0.61f))
        return Terrain::Mountain;
    if(x<80 && y>100)
        return Noise(x/13,y/13,171)>0.37f?Terrain::Field:Terrain::Forest;
    if(Noise(x/17,y/17,173)>0.38f) return Terrain::Forest;
    return Terrain::Field;
}

bool PrototypeWorld::CanWalk(float x, float y) const
{
    const float radius=0.18f;
    for(int ix=int(floorf(x-radius+0.5f));ix<=int(floorf(x+radius+0.5f));++ix)
        for(int iy=int(floorf(y-radius+0.5f));iy<=int(floorf(y+radius+0.5f));++iy)
        {
            const Terrain terrain=GetTerrain(ix,iy);
            if(terrain!=Terrain::Road && terrain!=Terrain::Bridge &&
               IsRiverWater(x,y)) return false;
            if(ix>=-kWorldExtent && ix<=kWorldExtent &&
               iy>=-kWorldExtent && iy<=kWorldExtent &&
               !m_BuildingFootprints.empty())
            {
                const int cell=(iy+kWorldExtent)*kWorldSide+ix+kWorldExtent;
                if(m_BuildingFootprints[cell]) return false;
                if(m_BuildingAccess[cell] || m_FacilityAccess[cell] || m_SidewalkTiles[cell])
                    continue;
            }
            if(terrain!=Terrain::Road && terrain!=Terrain::Bridge &&
               terrain!=Terrain::Rubble && terrain!=Terrain::Forest &&
               terrain!=Terrain::Field) return false;
        }
    // A sparse, generated mask makes nearby-object checks cheap. The
    // ellipse follows the sprite's screen-horizontal footprint.
    if(!m_StreetPropTiles.empty())
        for(int tx=int(floorf(x+0.5f))-2;tx<=int(floorf(x+0.5f))+2;++tx)
            for(int ty=int(floorf(y+0.5f))-2;ty<=int(floorf(y+0.5f))+2;++ty)
            {
                if(tx<-kWorldExtent || tx>kWorldExtent ||
                   ty<-kWorldExtent || ty>kWorldExtent) continue;
                const int cell=(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent;
                if(!m_StreetPropTiles[cell]) continue;
                StreetPropSpec prop;
                if(!StreetPropAt(tx,ty,&prop)) continue;
                const float dx=x-float(tx),dy=y-float(ty);
                const float along=fabsf(dx-dy)*0.70710678f;
                const float across=fabsf(dx+dy)*0.70710678f;
                const float length=prop.lengthRadius*prop.size+radius;
                const float width=prop.widthRadius*prop.size+radius;
                if(along*along/(length*length)+
                   across*across/(width*width)<1.f) return false;
            }
    return true;
}

void PrototypeWorld::DrawGround()
{
	const int cx = static_cast<int>(floorf(m_CameraX));
	const int cy = static_cast<int>(floorf(m_CameraY));
	// One continuous palette: tile boundaries have no outlines or inset panels.
	for (int x = cx - 30; x <= cx + 30; ++x)
		for (int y = cy - 30; y <= cy + 30; ++y)
		{
			// Procedural scenery also covers the viewport outside simulation chunks.
			float sx, sy;
			WorldToScreen(static_cast<float>(x),static_cast<float>(y),&sx,&sy);
			if (fabsf(sx)>m_WindowWidth*0.5f+33 || fabsf(sy)>m_WindowHeight*0.5f+17) continue;
			const Terrain ground=GetTerrain(x,y);
			const Terrain materialGround=(ground==Terrain::Bridge && m_Renderer->HasPhotoAssets()) ? GetBaseTerrain(x,y) : ground;
			const bool riverBed=m_Renderer->HasPhotoAssets() &&
                materialGround==Terrain::Water &&
                IsRiverWater(float(x),float(y));
			const bool road = ground==Terrain::Road || ground==Terrain::Bridge;
			// Material palettes follow the generated terrain rather than screen position.
            const float variation=Noise(x/7,y/7,307)*0.035f+Noise(x,y,308)*0.018f;
            float r=0.24f,g=0.25f,b=0.25f;
            switch(ground)
            {
            case Terrain::Road:     r=0.25f; g=0.27f; b=0.28f; break;
            case Terrain::Bridge:   r=0.43f; g=0.41f; b=0.34f; break;
            case Terrain::Ruin:     r=0.16f; g=0.19f; b=0.20f; break;
            case Terrain::Rubble:   r=0.29f; g=0.27f; b=0.23f; break;
            case Terrain::Chasm:    r=0.04f; g=0.08f; b=0.10f; break;
            case Terrain::Water:    r=0.05f; g=0.16f; b=0.21f; break;
            case Terrain::Forest:   r=0.13f; g=0.23f; b=0.17f; break;
            case Terrain::Field:
                if(x>-900 && x<850 && fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f)
                    {r=0.34f;g=0.32f;b=0.25f;}
                else {r=0.31f;g=0.31f;b=0.21f;}
                break;
            case Terrain::Mountain: r=0.28f; g=0.32f; b=0.33f; break;
            }
            float corners[8];
            const float offsets[4][2]={{0.5f,0.5f},{0.5f,-0.5f},
                {-0.5f,-0.5f},{-0.5f,0.5f}};
            for(int corner=0;corner<4;++corner)
                WorldToScreen(x+offsets[corner][0],y+offsets[corner][1],
                    &corners[corner*2],&corners[corner*2+1]);
            if(m_Renderer->HasPhotoAssets())
            {
                // Water and asphalt are overlays on the natural ground. Their
                // exposed edges taper into that ground instead of ending on
                // a sharp square tile boundary.
                auto atlasFor=[&](Terrain material,int& layer,int& quadrant)
                {
                    layer=0;quadrant=0;
                    switch(material)
                    {
                    case Terrain::Road: quadrant=(abs(x)<kWorldExtent && abs(y)<kWorldExtent && m_RoadClasses[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]==0)?2:0; break;
                    case Terrain::Water: quadrant=1; break;
                    case Terrain::Ruin:
                    case Terrain::Rubble: quadrant=2; break;
                    case Terrain::Chasm: layer=1;quadrant=3;break;
                    case Terrain::Bridge: layer=1;quadrant=0;break;
                    case Terrain::Forest: layer=1;quadrant=1;break;
                    case Terrain::Field:
                        if(x>-900 && x<850 &&
                           fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f)
                            quadrant=3;
                        else {layer=1;quadrant=2;}
                        break;
                    case Terrain::Mountain: layer=1;quadrant=3;break;
                    }
                };
                auto atlasUv=[](int quadrant,float* uv)
                {
                    const float u0=(quadrant%2)*0.5f+0.008f;
                    const float u1=(quadrant%2)*0.5f+0.492f;
                    const float v0=(quadrant/2)*0.5f+0.008f;
                    const float v1=(quadrant/2)*0.5f+0.492f;
                    const float values[]={u0,v0,u1,v0,u1,v1,u0,v1};
                    for(int i=0;i<8;++i) uv[i]=values[i];
                };
                int layer=0,quadrant=0;
                atlasFor(riverBed?Terrain::Field:materialGround,layer,quadrant);
                float uv[8];
                atlasUv(quadrant,uv);
                const float tint=0.88f+variation*1.5f;
                int edgeMask=0;
                Terrain blendBeneath=GetBaseTerrain(x,y);
                if(!riverBed && ground!=Terrain::Bridge &&
                   (materialGround==Terrain::Water ||
                    materialGround==Terrain::Road))
                {
                    const int dx[]={1,0,-1,0},dy[]={0,-1,0,1};
                    for(int edge=0;edge<4;++edge)
                    {
                        const int nx=x+dx[edge],ny=y+dy[edge];
                        const Terrain adjacent=GetTerrain(nx,ny);
                        const bool continuation=materialGround==Terrain::Road?
                            adjacent==Terrain::Road || adjacent==Terrain::Bridge:
                            adjacent==Terrain::Water ||
                            (adjacent==Terrain::Bridge &&
                             GetBaseTerrain(nx,ny)==Terrain::Water);
                        if(!continuation) edgeMask|=1<<edge;
                    }
                }
                // Blend natural material boundaries too; never pull road or
                // water over a dry tile merely to soften a biome border.
                if(!riverBed && !road && materialGround!=Terrain::Water) {
                    const int dx[]={1,0,-1,0},dy[]={0,-1,0,1};
                    for(int edge=0;edge<4;++edge) {
                        const Terrain adjacent=GetTerrain(x+dx[edge],y+dy[edge]);
                        if(adjacent==Terrain::Road || adjacent==Terrain::Bridge ||
                           adjacent==Terrain::Water) continue;
                        int otherLayer,otherCell;
                        atlasFor(adjacent,otherLayer,otherCell);
                        if(otherLayer==layer && otherCell==quadrant) continue;
                        if(edgeMask==0) blendBeneath=adjacent;
                        edgeMask|=1<<edge;
                    }
                }
                if(edgeMask)
                {
                    Terrain beneath=materialGround==Terrain::Water?
                        Terrain::Field:blendBeneath;
                    if(beneath==Terrain::Water) beneath=Terrain::Field;
                    int baseLayer=0,baseQuadrant=0;
                    atlasFor(beneath,baseLayer,baseQuadrant);
                    float baseUv[8];
                    atlasUv(baseQuadrant,baseUv);
                    m_Renderer->DrawTexturedQuad(corners,baseUv,baseLayer,
                        tint,tint,tint);
                    m_Renderer->DrawTerrainQuad(corners,uv,layer,edgeMask,
                        Noise(x,y,391),tint);
                }
                else m_Renderer->DrawTexturedQuad(corners,uv,layer,tint,tint,tint);
                if(ground!=Terrain::Bridge)
                {
                    const float patch=Noise(x/3,y/3,407)*0.55f+
                        Noise(x,y,408)*0.45f;
                    int patchQuadrant=-1;
                    if((ground==Terrain::Ruin ||
                        ground==Terrain::Rubble) && patch>0.76f)
                        patchQuadrant=2;
                    else if(ground==Terrain::Field &&
                        x>-900 && x<850 &&
                        fabsf(y-RiverCenterAt(x))<
                            RiverHalfWidthAt(x)+4.f &&
                        patch>0.73f)
                        patchQuadrant=3;
                    if(patchQuadrant>=0)
                    {
                        float patchUv[8];
                        atlasUv(patchQuadrant,patchUv);
                        m_Renderer->DrawTerrainQuad(corners,patchUv,17,
                            15,Noise(x,y,411),tint);
                    }
                }
            }
            else m_Renderer->DrawPolygon(corners,4,r+variation,g+variation,b+variation);
            if(m_Renderer->HasPhotoAssets() &&
               x>=-kWorldExtent && x<=kWorldExtent &&
               y>=-kWorldExtent && y<=kWorldExtent &&
               m_SidewalkTiles[(y+kWorldExtent)*kWorldSide+x+kWorldExtent])
            {
                const float walkUv[]={0.008f,0.008f,0.492f,0.008f,
                    0.492f,0.492f,0.008f,0.492f};
                m_Renderer->DrawTexturedQuad(corners,walkUv,17,
                    0.79f,0.78f,0.73f,0.50f);
                const int sideX[]={1,0,-1,0};
                const int sideY[]={0,1,0,-1};
                const int first[]={0,3,2,1};
                const int second[]={1,0,3,2};
                for(int edge=0;edge<4;++edge)
                {
                    const Terrain neighbor=
                        GetTerrain(x+sideX[edge],y+sideY[edge]);
                    if(neighbor!=Terrain::Road &&
                       neighbor!=Terrain::Bridge) continue;
                    const int a=first[edge]*2,b=second[edge]*2;
                    m_Renderer->DrawLine(corners[a],corners[a+1],
                        corners[b],corners[b+1],1.5f,
                        0.52f,0.50f,0.44f,0.45f);
                }
            }
		}
    // A continuous river surface follows the same smooth centerline used
    // by world generation. Render it over a gravel riverbed before bridges.
    if(m_Renderer->HasPhotoAssets())
    {
        const float waterUv[]={0.508f,0.008f,0.992f,0.008f,
            0.992f,0.492f,0.508f,0.492f};
        auto paintRiverStrip=[&](float x0,float x1,float bottom0,
            float bottom1,float top0,float top1,float red,float green,
            float blue,float alpha)
        {
            top0=(std::max)(top0,bottom0);
            top1=(std::max)(top1,bottom1);
            if(top0<=bottom0 && top1<=bottom1) return;
            float corners[8];
            WorldToScreen(x1,top1,&corners[0],&corners[1]);
            WorldToScreen(x1,bottom1,&corners[2],&corners[3]);
            WorldToScreen(x0,bottom0,&corners[4],&corners[5]);
            WorldToScreen(x0,top0,&corners[6],&corners[7]);
            m_Renderer->DrawTexturedQuad(corners,waterUv,0,
                red,green,blue,alpha);
        };
        for(int x=(std::max)(-899,cx-31);x<=(std::min)(849,cx+31);++x)
        {
            const float x0=float(x)-0.5f,x1=float(x)+0.5f;
            const float low0=RiverCenterSmooth(x0)-RiverHalfWidthSmooth(x0);
            const float low1=RiverCenterSmooth(x1)-RiverHalfWidthSmooth(x1);
            const float high0=RiverCenterSmooth(x0)+RiverHalfWidthSmooth(x0);
            const float high1=RiverCenterSmooth(x1)+RiverHalfWidthSmooth(x1);
            const int minY=(std::max)(cy-31,int(floorf((std::min)(low0,low1)-0.5f)));
            const int maxY=(std::min)(cy+31,int(ceilf((std::max)(high0,high1)+0.5f)));
            for(int y=minY;y<=maxY;++y)
            {
                // Shore roads and bridge approaches remain above the river.
                if(GetTerrain(x,y)==Terrain::Road) continue;
                const float cellLow=float(y)-0.5f;
                const float cellHigh=float(y)+0.5f;
                const float bottom0=(std::max)(cellLow,low0);
                const float bottom1=(std::max)(cellLow,low1);
                const float top0=(std::min)(cellHigh,high0);
                const float top1=(std::min)(cellHigh,high1);
                paintRiverStrip(x0,x1,bottom0,bottom1,top0,top1,
                    0.84f,0.91f,0.93f,0.96f);
                paintRiverStrip(x0,x1,bottom0,bottom1,
                    (std::min)(top0,low0+0.72f),
                    (std::min)(top1,low1+0.72f),
                    0.67f,1.0f,0.86f,0.48f);
                paintRiverStrip(x0,x1,
                    (std::max)(bottom0,high0-0.72f),
                    (std::max)(bottom1,high1-0.72f),top0,top1,
                    0.67f,1.0f,0.86f,0.48f);
            }
        }
    }
	// The deck covers the riverbed. Exposed piers are added only beneath
	// its camera-facing edge, with their tops ending at the deck line.
	if(m_Renderer->HasPhotoAssets())
	{
        const float deckUv[]={0.008f,0.008f,0.492f,0.008f,
            0.492f,0.492f,0.008f,0.492f};
        for(const BridgeSpan& span:m_BridgeSpans)
        {
            float projected[8];
            for(int corner=0;corner<4;++corner)
                WorldToScreen(span.corners[corner*2],
                    span.corners[corner*2+1],
                    &projected[corner*2],&projected[corner*2+1]);
            const float mx=(projected[0]+projected[2]+
                projected[4]+projected[6])*0.25f;
            const float my=(projected[1]+projected[3]+
                projected[5]+projected[7])*0.25f;
            if(fabsf(mx)>m_WindowWidth*0.5f+190.f ||
               fabsf(my)>m_WindowHeight*0.5f+110.f) continue;
            const float crossA=hypotf(span.corners[6]-span.corners[4],
                span.corners[7]-span.corners[5]);
            const float crossB=hypotf(span.corners[0]-span.corners[2],
                span.corners[1]-span.corners[3]);
            const int strips=(std::max)(1,int(ceilf(
                (std::max)(crossA,crossB))));
            for(int strip=0;strip<strips;++strip)
            {
                const float low=float(strip)/float(strips);
                const float high=float(strip+1)/float(strips);
                float world[8],screen[8];
                for(int axis=0;axis<2;++axis)
                {
                    const float bLow=span.corners[2+axis];
                    const float bHigh=span.corners[axis];
                    const float aLow=span.corners[4+axis];
                    const float aHigh=span.corners[6+axis];
                    world[axis]=bLow+(bHigh-bLow)*high;
                    world[2+axis]=bLow+(bHigh-bLow)*low;
                    world[4+axis]=aLow+(aHigh-aLow)*low;
                    world[6+axis]=aLow+(aHigh-aLow)*high;
                }
                for(int corner=0;corner<4;++corner)
                    WorldToScreen(world[corner*2],world[corner*2+1],
                        &screen[corner*2],&screen[corner*2+1]);
                m_Renderer->DrawTexturedQuad(screen,deckUv,1,
                    0.89f,0.88f,0.85f);
                if(span.approach)
                    m_Renderer->DrawTexturedQuad(screen,deckUv,0,
                        0.80f,0.80f,0.79f,0.23f);
            }
        }
		for(int x=cx-30;x<=cx+30;++x)
			for(int y=cy-30;y<=cy+30;++y)
			{
				if(GetTerrain(x,y)!=Terrain::Bridge) continue;
                if(x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_BridgeRunTiles[(y+kWorldExtent)*kWorldSide+
                       x+kWorldExtent]) continue;
				float sx,sy;
				WorldToScreen(float(x),float(y),&sx,&sy);
				if(fabsf(sx)>m_WindowWidth*0.5f+45 ||
					fabsf(sy)>m_WindowHeight*0.5f+30) continue;
				float corners[8];
				const float offsets[4][2]={{0.5f,0.5f},{0.5f,-0.5f},
					{-0.5f,-0.5f},{-0.5f,0.5f}};
				for(int corner=0;corner<4;++corner)
					WorldToScreen(x+offsets[corner][0],y+offsets[corner][1],
						&corners[corner*2],&corners[corner*2+1]);
				const float uv[]={0.008f,0.008f,0.492f,0.008f,
					0.492f,0.492f,0.008f,0.492f};
				m_Renderer->DrawTexturedQuad(corners,uv,1,0.91f,0.91f,0.91f);
                const bool shoreApproach=
                    GetTerrain(x+1,y)==Terrain::Road ||
                    GetTerrain(x-1,y)==Terrain::Road ||
                    GetTerrain(x,y+1)==Terrain::Road ||
                    GetTerrain(x,y-1)==Terrain::Road;
                if(shoreApproach)
                {
                    const float roadUv[]={0.008f,0.008f,0.492f,0.008f,
                        0.492f,0.492f,0.008f,0.492f};
                    m_Renderer->DrawTexturedQuad(corners,roadUv,0,
                        0.85f,0.85f,0.85f,0.32f);
                }
			}
		for(int x=cx-30;x<=cx+30;++x)
			for(int y=cy-30;y<=cy+30;++y)
			{
				if(GetTerrain(x,y)!=Terrain::Bridge ||
					GetBaseTerrain(x,y)!=Terrain::Water) continue;
				const bool frontEdge=GetTerrain(x-1,y)!=Terrain::Bridge ||
					GetTerrain(x,y-1)!=Terrain::Bridge;
				if(!frontEdge ||
					GetBaseTerrain(x-1,y)!=Terrain::Water ||
					GetBaseTerrain(x,y-1)!=Terrain::Water) continue;
				const bool alongY=GetTerrain(x,y-2)==Terrain::Bridge &&
					GetTerrain(x,y+2)==Terrain::Bridge;
				if((alongY?y:x)%5!=0) continue;
				float sx,sy;
				WorldToScreen(float(x),float(y),&sx,&sy);
				if(fabsf(sx)>m_WindowWidth*0.5f+45 ||
					fabsf(sy)>m_WindowHeight*0.5f+65) continue;
				m_Renderer->SetObjectScale(sx,sy,PerspectiveScale(float(x),float(y)));
				m_Renderer->DrawGroundShadow(sx+5.f,sy-55.f,35.f,13.f,0.46f);
				m_Renderer->DrawSprite(12,0,sx+3.f,sy-56.f,38.f,41.f,0.78f);
				m_Renderer->ResetObjectScale();
			}
	}
	// Surface details are a separate pass so patches can cross cell seams.
	for (int x = cx - 30; x <= cx + 30; ++x)
		for (int y = cy - 30; y <= cy + 30; ++y)
		{
			// Procedural scenery also covers the viewport outside simulation chunks.
			float sx, sy;
			WorldToScreen(static_cast<float>(x),static_cast<float>(y),&sx,&sy);
			if (fabsf(sx)>m_WindowWidth*0.5f+40 || fabsf(sy)>m_WindowHeight*0.5f+24) continue;
			struct TileScaleGuard {
                Renderer* renderer;
                ~TileScaleGuard() { renderer->ResetObjectScale(); }
            } guard{m_Renderer};
            m_Renderer->SetObjectScale(sx,sy,PerspectiveScale(float(x),float(y)));
            const Terrain terrain=GetTerrain(x,y);
            const float n=Noise(x,y,310);
            if(terrain==Terrain::Bridge)
            {
                if(m_Renderer->HasPhotoAssets() &&
                   x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_BridgeRunTiles[(y+kWorldExtent)*kWorldSide+
                       x+kWorldExtent]) continue;
                // A distinct deck and two guard rails make the crossing
                // legible above water, including on damaged rail routes.
                const bool photo=m_Renderer->HasPhotoAssets();
                if(!photo)
                    m_Renderer->DrawDiamond(sx,sy+4,65,32,0.47f,0.46f,0.39f);
                const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
                const float edges[][4]={{0,16,32,0},{-32,0,0,16},
                    {0,-16,-32,0},{32,0,0,-16}};
                for(int edge=0;edge<4;++edge)
                {
                    if(GetTerrain(x+dx[edge],y+dy[edge])==Terrain::Bridge ||
                       (photo && GetBaseTerrain(x,y)!=Terrain::Water)) continue;
                    const float* e=edges[edge];
                    m_Renderer->DrawLine(sx+e[0],sy+e[1]+5,
                        sx+e[2],sy+e[3]+5,photo?2.3f:3.5f,
                        photo?0.29f:0.78f,photo?0.32f:0.67f,
                        photo?0.30f:0.43f);
                    const float mx=sx+(e[0]+e[2])*0.5f;
                    const float my=sy+(e[1]+e[3])*0.5f;
                    m_Renderer->DrawLine(mx,my,mx,my+(photo?11.f:17.f),
                        photo?1.6f:2.8f,photo?0.34f:0.60f,
                        photo?0.35f:0.56f,photo?0.31f:0.43f);
                }
                if((x+y)%4==0)
                {
                    const bool alongX=
                        GetTerrain(x-1,y)==Terrain::Bridge &&
                        GetTerrain(x+1,y)==Terrain::Bridge;
                    m_Renderer->DrawLine(sx-9,sy+(alongX?-4.f:4.f),
                        sx+9,sy+(alongX?4.f:-4.f),1.2f,
                        0.62f,0.58f,0.43f,0.24f);
                }
                continue;
            }
            if(terrain==Terrain::Water)
            {
                if(!m_Renderer->HasPhotoAssets() && n>0.68f) m_Renderer->DrawLine(sx-17,sy-1,sx+14,sy+4,1.2f,0.28f,0.48f,0.52f,0.45f);
                continue;
            }
            if(terrain==Terrain::Forest)
            {
                if(!m_Renderer->HasPhotoAssets() && n>0.74f)
                    LandscapePatch(m_Renderer,sx+6,sy-3,24,9,n,0.06f,0.13f,0.10f,0.43f);
                continue;
            }
            if(terrain==Terrain::Field)
            {
                const bool bank=x>-900 && x<850 &&
                    fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+4.f;
                if(m_Renderer->HasPhotoAssets()) continue;
                if(bank)
                {
                    if(n>0.55f)
                    {
                        m_Renderer->DrawLine(sx-12,sy-3,sx-14,sy+8,1.2f,0.45f,0.48f,0.31f);
                        m_Renderer->DrawLine(sx+8,sy-2,sx+10,sy+7,1.f,0.43f,0.46f,0.30f);
                        LandscapePatch(m_Renderer,sx+3,sy-4,11,4,n,0.42f,0.39f,0.31f,0.52f);
                    }
                }
                else if(n>0.45f)
                    for(int furrow=0;furrow<3;++furrow)
                        m_Renderer->DrawLine(sx-21,sy-7+furrow*6,sx+17,sy+1+furrow*6,
                            1.4f,0.49f,0.44f,0.27f,0.42f);
                continue;
            }
            if(terrain==Terrain::Mountain) continue;
			if (terrain==Terrain::Road)
			{
				if (!m_Renderer->HasPhotoAssets() && n>0.88f)
					LandscapePatch(m_Renderer,sx+7*(n-0.5f),sy,26,9,n*17,0.35f,0.37f,0.38f,0.24f);
				if (!m_Renderer->HasPhotoAssets() && n<0.13f)
				{
					m_Renderer->DrawLine(sx-14,sy-3,sx-3,sy+2,0.8f,0.17f,0.19f,0.17f,0.65f);
					m_Renderer->DrawLine(sx-3,sy+2,sx+6,sy-1,0.8f,0.17f,0.19f,0.17f,0.65f);
				}
                if(x>=-kWorldExtent && x<=kWorldExtent &&
                   y>=-kWorldExtent && y<=kWorldExtent &&
                   m_RailTiles[(y+kWorldExtent)*kWorldSide+
                       x+kWorldExtent] && (x+y)%3==0)
                    m_Renderer->DrawLine(sx-10,sy-5,sx+10,sy+5,1.8f,
                        0.57f,0.53f,0.36f,0.45f);
                const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
                const float edges[][4]={{0,16,32,0},{-32,0,0,16},
                    {0,-16,-32,0},{32,0,0,-16}};
                for(int edge=0;edge<4;++edge)
                {
                    const Terrain adjacent=GetTerrain(x+dx[edge],y+dy[edge]);
                    if(adjacent==Terrain::Road || adjacent==Terrain::Bridge)
                        continue;
                    const float* e=edges[edge];
                    if(!m_Renderer->HasPhotoAssets())
                    {
                        m_Renderer->DrawLine(sx+e[0],sy+e[1],
                            sx+e[2],sy+e[3],2.5f,0.40f,0.44f,0.44f);
                        continue;
                    }
                    if(Noise(x+dx[edge],y+dy[edge],312)<0.82f) continue;
                    const float ax=sx+e[0]*0.65f+e[2]*0.35f;
                    const float ay=sy+e[1]*0.65f+e[3]*0.35f;
                    const float bx=sx+e[0]*0.25f+e[2]*0.75f;
                    const float by=sy+e[1]*0.25f+e[3]*0.75f;
                    m_Renderer->DrawLine(ax,ay,bx,by,1.0f,
                        0.43f,0.43f,0.40f,0.24f);
                }
			}
			else
			{
				if (terrain==Terrain::Chasm && !m_Renderer->HasPhotoAssets())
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
				else if(n>0.40f && !m_Renderer->HasPhotoAssets())
					LandscapePatch(m_Renderer,sx-5,sy,34,14,n*20,0.23f,0.26f,0.28f,0.35f);
			}
		}
    if(m_Renderer->HasPhotoAssets())
    {
        // World-space paint uses the measured asphalt centre and both road edges.
        auto paint=[&](const RoadPaintSegment& road,float a0,float a1,
                       float b0,float b1,bool yellow,float opacity) {
            const float local[8]={a0,b0,a1,b0,a1,b1,a0,b1};
            float points[8];
            for(int i=0;i<4;++i) {
                const float wx=road.x+(road.alongX?local[i*2]:local[i*2+1]);
                const float wy=road.y+(road.alongX?local[i*2+1]:local[i*2]);
                const int tx=int(floorf(wx+0.5f)),ty=int(floorf(wy+0.5f));
                const Terrain ground=GetTerrain(tx,ty);
                if((ground!=Terrain::Road && ground!=Terrain::Bridge) ||
                    m_RoadClasses[(ty+kWorldExtent)*kWorldSide+tx+kWorldExtent]==0) return;
                WorldToScreen(wx,wy,&points[i*2],&points[i*2+1]);
            }
            m_Renderer->DrawPolygon(points,4,yellow?0.96f:0.92f,
                yellow?0.76f:0.92f,yellow?0.26f:0.86f,opacity);
        };
        for(const RoadPaintSegment& road:m_RoadPaintSegments) {
            if(fabsf(road.x-m_CameraX)>32.f || fabsf(road.y-m_CameraY)>32.f) continue;
            float sx,sy;WorldToScreen(road.x,road.y,&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+100 || fabsf(sy)>m_WindowHeight*0.5f+100) continue;
            const float wear=Noise(int(road.x),int(road.y),1201);
            const float alpha=0.73f+wear*0.16f;
            const float edge=road.halfWidth-0.30f;
            if(road.junctionGuide) {
                const float station=road.alongX?road.x:road.y;
                if(int(floorf(station))%2==0) continue;
                paint(road,-0.27f,0.27f,-0.028f,0.028f,false,0.58f);
                for(int sign : {-1,1}) for(int lane=1;lane<(std::min)(3,int(road.halfWidth));++lane) {
                    const float b=sign*lane*0.875f;
                    paint(road,-0.27f,0.27f,b-0.030f,b+0.030f,false,0.58f);
                }
                continue;
            }
            if(road.crossingDirection) {
                // Zebra bars run ALONG traffic, repeated ACROSS the road width.
                const int bars=int(floorf((2.f*edge)/0.25f));
                const float start=-float(bars-1)*0.125f;
                for(int bar=0;bar<bars;++bar) {
                    const float b=start+bar*0.25f;
                    paint(road,-0.50f,0.50f,b-0.065f,b+0.065f,false,alpha);
                }
                // Stop lines are outside the crossing, one per incoming half-road.
                paint(road,-0.92f,-0.85f,-edge,-0.13f,false,alpha);
                paint(road,0.85f,0.92f,0.13f,edge,false,alpha);
                paint(road,-1.35f,-1.00f,-0.115f,-0.055f,true,alpha);
                paint(road,-1.35f,-1.00f,0.055f,0.115f,true,alpha);
                paint(road,1.00f,1.35f,-0.115f,-0.055f,true,alpha);
                paint(road,1.00f,1.35f,0.055f,0.115f,true,alpha);
                continue;
            }
            if(road.nearJunction) continue;
            const float station=road.alongX?road.x:road.y;
            const int lanesPerDirection=(std::min)(3,int(road.halfWidth));
            for(int sign : {-1,1}) {
                const float offset=sign*0.085f;
                paint(road,-0.50f,0.50f,offset-0.030f,offset+0.030f,true,alpha);
                paint(road,-0.50f,0.50f,sign*edge-0.030f,sign*edge+0.030f,false,alpha*0.85f);
                for(int lane=1;lane<lanesPerDirection;++lane) {
                    if(int(floorf(station))%3==0) continue;
                    const float b=sign*lane*0.875f;
                    paint(road,-0.44f,0.44f,b-0.035f,b+0.035f,false,alpha);
                }
            }
        }
    }
    if(m_Renderer->HasPhotoAssets())
    {
        // Continuous fascia and guardrails follow the same smoothed band
        // as the deck. Posts are sparse and stop at shore approaches.
        int visibleSpan=0;
        for(const BridgeSpan& span:m_BridgeSpans)
        {
            float projected[8];
            for(int corner=0;corner<4;++corner)
                WorldToScreen(span.corners[corner*2],
                    span.corners[corner*2+1],
                    &projected[corner*2],&projected[corner*2+1]);
            const float mx=(projected[0]+projected[2]+
                projected[4]+projected[6])*0.25f;
            const float my=(projected[1]+projected[3]+
                projected[5]+projected[7])*0.25f;
            if(fabsf(mx)>m_WindowWidth*0.5f+190.f ||
               fabsf(my)>m_WindowHeight*0.5f+110.f) continue;
            const int sides[][2]={{0,6},{2,4}};
            for(const auto& edge:sides)
            {
                const int a=edge[0],b=edge[1];
                m_Renderer->DrawLine(projected[a],projected[a+1]-3.f,
                    projected[b],projected[b+1]-3.f,3.2f,
                    0.25f,0.28f,0.27f,0.55f);
                m_Renderer->DrawLine(projected[a],projected[a+1]+6.f,
                    projected[b],projected[b+1]+6.f,2.0f,
                    0.41f,0.44f,0.40f,0.74f);
                if(!span.approach && visibleSpan%3==0)
                    m_Renderer->DrawLine(projected[a],
                        projected[a+1]-3.f,projected[a],
                        projected[a+1]+16.f,1.6f,
                        0.38f,0.40f,0.35f,0.73f);
            }
            ++visibleSpan;
        }
    }
    if(m_Renderer->HasPhotoAssets()) {
        const float uv[]={0.008f,0.008f,0.492f,0.008f,0.492f,0.492f,0.008f,0.492f};
        auto paving=[&](float x0,float y0,float x1,float y1) {
            float corners[8];
            WorldToScreen(x0,y0,&corners[0],&corners[1]);
            WorldToScreen(x1,y0,&corners[2],&corners[3]);
            WorldToScreen(x1,y1,&corners[4],&corners[5]);
            WorldToScreen(x0,y1,&corners[6],&corners[7]);
            m_Renderer->DrawTexturedQuad(corners,uv,0,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,
                0.88f+(Noise(int(x0)/7,int(y0)/7,307)*.035f+Noise(int(x0),int(y0),308)*.018f)*1.5f,1.f);
        };
        for(int y=cy-30;y<=cy+30;++y) for(int x=cx-30;x<=cx+30;++x) {
            if(abs(x)>=kWorldExtent-1 || abs(y)>=kWorldExtent-1) continue;
            const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
            if(!m_FacilityAccess[cell] || GetTerrain(x,y)==Terrain::Road || GetTerrain(x,y)==Terrain::Bridge) continue;
            auto joins=[&](int nx,int ny) {
                return m_FacilityAccess[(ny+kWorldExtent)*kWorldSide+nx+kWorldExtent] || GetTerrain(nx,ny)==Terrain::Road;
            };
            paving(x-0.30f,y-0.30f,x+0.30f,y+0.30f);
            if(joins(x+1,y)) paving(x+0.30f,y-0.30f,x+0.53f,y+0.30f);
            if(joins(x-1,y)) paving(x-0.53f,y-0.30f,x-0.30f,y+0.30f);
            if(joins(x,y+1)) paving(x-0.30f,y+0.30f,x+0.30f,y+0.53f);
            if(joins(x,y-1)) paving(x-0.30f,y-0.53f,x+0.30f,y-0.30f);
        }
    }
    if(m_Renderer->HasPhotoAssets())
        for(const auto& site:m_Facilities) {
            if(std::abs(site.x-cx)>31 || std::abs(site.y-cy)>31) continue;
            DrawBuildingFootpath(site.x,site.y-WorldContent::FacilityParcelRadius(site.type)+1,0,-1,3);
        }
    if(m_Renderer->HasPhotoAssets())
        for(const BuildingParcel& parcel:m_Buildings)
        {
            if(std::abs(parcel.x-cx)>31 || std::abs(parcel.y-cy)>31)
                continue;
            float sx,sy;
            WorldToScreen(float(parcel.x),float(parcel.y),&sx,&sy);
            if(fabsf(sx)>m_WindowWidth*0.5f+95.f ||
               fabsf(sy)>m_WindowHeight*0.5f+90.f) continue;
            DrawBuildingFootpath(parcel.x,parcel.y,
                parcel.facingX,parcel.facingY,parcel.roadDistance);
        }

}

namespace
{
void DrawPhotoProp(Renderer* renderer,float sx,float sy,int quadrant,
    float width,float height,float alpha=1.f,int layer=5,
    bool mirror=false,float tint=0.88f)
{
    renderer->DrawGroundShadow(sx+4.f,sy-5.f,width*0.72f,13.f,0.48f*alpha);
    renderer->DrawSprite(layer,quadrant,sx,sy-6.f,width,height,
        tint,alpha,mirror);
}
}

void PrototypeWorld::DrawTerrainDecoration(int x, int y, float sx, float sy)
{
    const Terrain terrain=GetTerrain(x,y);
    const float n=Noise(x,y,310);
    if(m_Renderer->HasPhotoAssets())
    {
        if(terrain==Terrain::Forest && n>0.74f)
            DrawPhotoProp(m_Renderer,sx,sy,n>0.94f?3:int(Noise(x,y,812)*3.999f),92.f,135.f,1.f,n>0.94f?23:36);
        else if(terrain==Terrain::Mountain && n>0.60f)
            DrawPhotoProp(m_Renderer,sx,sy,0,75.f,54.f,1.f,23);
        else if(terrain==Terrain::Field && n>0.88f)
            DrawPhotoProp(m_Renderer,sx,sy,1,48.f,34.f,1.f,23);
        else if(terrain==Terrain::Field && n>0.78f &&
            fabsf(y-RiverCenterAt(x))<RiverHalfWidthAt(x)+5.f)
            DrawPhotoProp(m_Renderer,sx,sy,2,48.f,51.f,1.f,23);
        return;
    }
    if(terrain==Terrain::Forest && n>0.74f)
    {
        LandscapePatch(m_Renderer,sx+8,sy-7,23,8,n,0.025f,0.06f,0.05f,0.48f);
        m_Renderer->DrawLine(sx,sy,sx,sy+29,3.5f,0.30f,0.25f,0.18f);
        const float crown[]={sx-18,sy+23,sx,sy+65,sx+20,sy+19};
        m_Renderer->DrawPolygon(crown,3,0.12f+n*0.05f,0.31f,0.22f);
        m_Renderer->DrawLine(sx-9,sy+32,sx+3,sy+59,1,0.35f,0.47f,0.32f,0.54f);
    }
    else if(terrain==Terrain::Mountain && n>0.60f)
    {
        LandscapePatch(m_Renderer,sx+9,sy-7,30,8,n,0.07f,0.10f,0.11f,0.48f);
        const float ridge[]={sx-25,sy-2,sx-7,sy+14,sx+4,sy+33,sx+26,sy-3};
        m_Renderer->DrawPolygon(ridge,4,0.34f,0.38f,0.38f);
        m_Renderer->DrawLine(sx+4,sy+31,sx+9,sy+8,1.6f,0.55f,0.55f,0.49f,0.7f);
    }
}

void PrototypeWorld::DrawUrbanDebris(int x, int y, float sx, float sy, bool upright)
{
	const float n=Noise(x,y,333);
    if(m_Renderer->HasPhotoAssets())
    {
        int zone=255;
        if(x>=-kWorldExtent && x<=kWorldExtent &&
           y>=-kWorldExtent && y<=kWorldExtent &&
           !m_UrbanZones.empty())
            zone=m_UrbanZones[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
        const float threshold=zone==2?0.83f:
            zone==1?0.87f:zone==3?0.86f:0.90f;
        if(n<threshold) return;
        const float choice=Noise(x,y,335);
        int layer=5,prop=0;
        float width=102.f,height=77.f;
        if(zone==2 && choice>0.40f)
        {
            layer=13;prop=choice>0.77f?2:3;
            width=choice>0.77f?96.f:89.f;height=88.f;
        }
        else if(zone==1 && choice>0.69f)
        {
            layer=13;prop=choice>0.86f?1:2;
            width=choice>0.86f?112.f:96.f;height=86.f;
        }
        else if(zone==3 && choice>0.62f)
        {
            layer=13;prop=2;width=96.f;height=84.f;
        }
        else if(upright && n>0.985f)
            {prop=3;width=87.f;height=145.f;}
        else if(n>0.985f && choice>0.74f)
            {layer=13;prop=1;width=112.f;height=86.f;}
        else if(n>0.985f && choice>0.44f)
            {layer=13;prop=2;width=96.f;height=84.f;}
        else if(n>0.985f)
            {layer=13;prop=3;width=89.f;height=90.f;}
        const float size=0.79f+Noise(x,y,334)*0.30f;
        const bool mirror=Noise(x,y,337)>0.52f;
        DrawPhotoProp(m_Renderer,sx+(Noise(x,y,338)-0.5f)*9.f,
            sy,prop,width*size*0.42f,height*size*0.42f,1.f,layer,mirror,
            0.84f+0.10f*Noise(x,y,339));
        return;
    }
	sx+=(n-0.5f)*15;
	sy+=(Noise(x,y,334)-0.5f)*6;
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
int PrototypeWorld::BuildingAt(int x,int y) const
{
    if(x<-kWorldExtent || x>kWorldExtent ||
       y<-kWorldExtent || y>kWorldExtent ||
       m_BuildingCenters.empty()) return -1;
    return m_BuildingCenters[(y+kWorldExtent)*kWorldSide+x+kWorldExtent];
}

bool PrototypeWorld::FindBuildingFrontage(int x,int y,
    int* facingX,int* facingY,int* distance) const
{
    if(GetTerrain(x,y)!=Terrain::Ruin) return false;
    // A photo facade extends past its center tile. Reserve the entire
    // immediate parcel before looking for a street-facing entrance.
    for(int ox=-1;ox<=1;++ox)
        for(int oy=-1;oy<=1;++oy)
        {
            const int px=x+ox,py=y+oy;
            const Terrain ground=GetTerrain(px,py);
            if(ground==Terrain::Road || ground==Terrain::Bridge ||
               ground==Terrain::Water || ground==Terrain::Chasm ||
               ground==Terrain::Mountain) return false;
            if(px>=-kWorldExtent && px<=kWorldExtent &&
               py>=-kWorldExtent && py<=kWorldExtent &&
               (m_FacilityFootprints[(py+kWorldExtent)*kWorldSide+px+kWorldExtent] ||
                m_FacilityAccess[(py+kWorldExtent)*kWorldSide+px+kWorldExtent])) return false;
        }
    const int directions[][2]={{-1,0},{0,-1},{1,0},{0,1}};
    int best=100000;
    bool found=false;
    for(const auto& direction:directions)
        for(int step=2;step<=4;++step)
        {
            const int px=x+direction[0]*step;
            const int py=y+direction[1]*step;
            if(GetTerrain(px,py)!=Terrain::Road || m_RoadClasses[(py+kWorldExtent)*kWorldSide+px+kWorldExtent]==0) continue;
            bool open=true;
            for(int path=1;path<step;++path)
            {
                const int qx=x+direction[0]*path;
                const int qy=y+direction[1]*path;
                const Terrain ground=GetTerrain(qx,qy);
                if(ground==Terrain::Water || ground==Terrain::Bridge ||
                   ground==Terrain::Mountain || ground==Terrain::Chasm)
                    open=false;
                if(qx>=-kWorldExtent && qx<=kWorldExtent &&
                   qy>=-kWorldExtent && qy<=kWorldExtent &&
                   m_FacilityFootprints[(qy+kWorldExtent)*kWorldSide+
                       qx+kWorldExtent]) open=false;
            }
            if(!open) continue;
            const int perpX=-direction[1],perpY=direction[0];
            const int streetSpan=
                int(GetTerrain(px+perpX,py+perpY)==Terrain::Road)+
                int(GetTerrain(px-perpX,py-perpY)==Terrain::Road);
            const int score=step*10-streetSpan*2+
                (direction[0]+direction[1]>0?1:0);
            if(score>=best) continue;
            best=score;
            *facingX=direction[0];
            *facingY=direction[1];
            *distance=step;
            found=true;
        }
    return found;
}

void PrototypeWorld::DrawBuildingFootpath(int x,int y,
    int facingX,int facingY,int distance)
{
    // Ground projection happens before the depth-sorted actors and facades.
    const float pathEnd=float(distance)-0.35f;
    const float pathStart=0.85f;
    const float sideX=-float(facingY)*0.30f;
    const float sideY=float(facingX)*0.30f;
    float walk[8];
    const float fromX=float(x)+facingX*pathStart;
    const float fromY=float(y)+facingY*pathStart;
    const float toX=float(x)+facingX*pathEnd;
    const float toY=float(y)+facingY*pathEnd;
    WorldToScreen(fromX+sideX,fromY+sideY,&walk[0],&walk[1]);
    WorldToScreen(toX+sideX,toY+sideY,&walk[2],&walk[3]);
    WorldToScreen(toX-sideX,toY-sideY,&walk[4],&walk[5]);
    WorldToScreen(fromX-sideX,fromY-sideY,&walk[6],&walk[7]);
    const float pathUv[]={0.008f,0.008f,0.492f,0.008f,
        0.492f,0.492f,0.008f,0.492f};
    const float tint=.88f+(Noise(x/7,y/7,307)*.035f+Noise(x,y,308)*.018f)*1.5f;
    m_Renderer->DrawTexturedQuad(walk,pathUv,0,tint,tint,tint,1.f);
}

void PrototypeWorld::DrawBuilding(int x, int y, float sx, float sy)
{
	const float n=Noise(x,y,91);
	if(m_Renderer->HasPhotoAssets())
	{
        const int parcelIndex=BuildingAt(x,y);
        if(parcelIndex<0) return;
        const BuildingParcel& parcel=m_Buildings[parcelIndex];
        const int facingX=parcel.facingX,facingY=parcel.facingY;
        const int shape=parcel.appearance;
        bool directional=shape==7 || shape==8;
        int layer=shape==7?14:shape==8?15:
            shape>=9?18:shape>=3?6:shape==1?3:shape==2?4:2;
        int quadrant=directional?
            (facingY>0?0:facingX>0?1:facingX<0?2:3):
            shape>=9?shape-9:
            shape==3?1:shape==4?0:
            shape==5?2:shape==6?3:0;
        // Position-based cycling changes actual silhouettes, not only tint.
        const unsigned variation=unsigned(x*17+y*31)^m_WorldSeed;
        if(variation%5!=0) {
            layer=shape>=9?int(variation/5%3)==0?28:int(variation/5%3)==1?29:34:
                shape==1?28:shape==2?(variation/5%2?27:32):shape==8?26:
                shape==3 || shape==6?25:24;
            quadrant=int(variation%4);
            directional=false;
        }
        if(layer==24 && (facingX>0 || facingY>0)) {layer=14;directional=true;quadrant=facingY>0?0:1;}
        const float width=shape==9?118.f:shape==10?66.f:
            shape==11?121.f:shape==12?98.f:
            shape==7?128.f:shape==8?128.f:
            shape==1?112.f:shape==2?91.f:
            shape==3?144.f:shape==4?128.f:shape==5?110.f:
            shape==6?118.f:79.f;
        const float height=shape==9?84.f:shape==10?142.f:
            shape==11?96.f:shape==12?108.f:
            shape==7?105.f:shape==8?108.f:
            shape==1?86.f:shape==2?105.f:
            shape==3?280.f:shape==4?144.f:shape==5?83.f:
            shape==6?91.f:124.f;
        const float districtScale=parcel.zone==2?1.13f:
            parcel.zone==1?1.04f:parcel.zone==3?0.92f:0.96f;
        const float size=districtScale*
            (0.84f+Noise(x,y,93)*0.25f);
        const float w=width*size,h=height*size*WorldContent::kBackgroundBuildingHeightScale;
        float px,py;
        WorldToScreen(m_PlayerX,m_PlayerY,&px,&py);
        layer=WorldContent::AssetLayerForStage(layer,parcel.developmentStage);
        const bool facadeMirror=!directional && (layer==24?facingY<0:facingX-facingY>0);
        const float alpha=m_PlayerX+m_PlayerY>float(x+y)+.05f &&
            m_Renderer->SpriteCoversPlayer(layer,quadrant,sx,sy-7.f,w,h,facadeMirror,px,py-4.f)?.40f:1.f;
        // A mirrored silhouette places the facade toward either street side.
        const bool mirror=facadeMirror;
        // All facade variants share one upper-left key light: a long
        // shadow falls right/down and a tighter contact shadow anchors feet.
        m_Renderer->DrawGroundShadow(sx+w*0.12f,sy-11.f,
            w*0.86f,22.f,0.30f*alpha);
        m_Renderer->DrawGroundShadow(sx+4.f,sy-5.f,
            w*0.79f,16.f,0.59f*alpha);
        const float damageTint=parcel.damage==2?0.79f:
            parcel.damage==1?0.89f:0.97f;
        const float tint=damageTint*(0.89f+0.08f*n);
        m_Renderer->DrawSprite(layer,quadrant,sx,sy-7.f,w,h,
            tint,alpha,mirror);
        if(parcel.damage==2)
        {
            const float rubbleX=sx+(facingX-facingY>0?-w*0.37f:w*0.37f);
            m_Renderer->DrawSprite(5,0,rubbleX,sy-8.f,
                w*0.28f,19.f,0.78f,0.80f);
        }
		return;
	}
	// Broad, stable neighborhoods: reused domestic space near spawn, old industry farther out.
	const bool settlement=x>m_StartX-9 && x<m_StartX+8 && y>m_StartY-8 && y<m_StartY+9;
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
    // Mixed generations of architecture: older masonry, modular additions
    // and remnants of automated facade systems share the same ruined skyline.
    const int shape=(std::min)(5,int(Noise(x,y,96)*6.f));
    const bool tower=shape==0 || shape==3 || shape==5;
    const float width=shape==1?78.f:shape==2?61.f:shape==3?38.f:
        shape==4?48.f:shape==5?57.f:46.f;
    const float height=shape==1?48.f+Noise(x,y,93)*23.f:
        shape==2?89.f+Noise(x,y,93)*42.f:
        shape==3?166.f+Noise(x,y,92)*66.f:
        shape==4?69.f+Noise(x,y,93)*30.f:
        shape==5?117.f+Noise(x,y,92)*52.f:
        105.f+Noise(x,y,92)*35.f;
    const float roof=sy+height;
    float px,py;
    WorldToScreen(m_PlayerX,m_PlayerY,&px,&py);
    const float alpha=m_PlayerX+m_PlayerY>x+y+.05f && fabsf(sx-px)<45 && py>sy && py<roof?0.53f:1.f;
    LandscapePatch(m_Renderer,sx+7,sy-3,width*0.85f,12,n,0.035f,0.055f,0.055f,0.48f*alpha);
    const float warm=Noise(x,y,94);
    const float frontR=shape==1?0.32f:shape==4?0.41f:(warm>0.5f?0.36f:0.25f);
    const float frontG=shape==1?0.31f:shape==4?0.35f:(warm>0.5f?0.34f:0.32f);
    const float frontB=shape==1?0.26f:shape==4?0.28f:(warm>0.5f?0.29f:0.34f);
    const float front[]={sx-width*0.55f,sy,sx+width*0.12f,sy-12,
        sx+width*0.12f,roof-12,sx-width*0.55f,roof+2};
    const float side[]={sx+width*0.12f,sy-12,sx+width*0.52f,sy+2,
        sx+width*0.52f,roof+3,sx+width*0.12f,roof-12};
    const float cap[]={sx-width*0.55f,roof+2,sx+width*0.12f,roof-12,
        sx+width*0.52f,roof+3,sx-width*0.14f,roof+17};
    m_Renderer->DrawPolygon(front,4,frontR,frontG,frontB,alpha);
    m_Renderer->DrawPolygon(side,4,frontR*0.55f,frontG*0.64f,frontB*0.70f,alpha);
    m_Renderer->DrawPolygon(cap,4,frontR*1.15f,frontG*1.14f,frontB*1.12f,alpha);
    m_Renderer->DrawLine(sx-width*0.55f,sy,sx-width*0.55f,roof+2,2,
        0.49f,0.48f,0.40f,0.72f*alpha);
    m_Renderer->DrawLine(sx+width*0.12f,sy-12,sx+width*0.12f,roof-12,2,
        0.07f,0.13f,0.15f,alpha);
    // Floor and pane counts follow the silhouette, so street blocks do not
    // repeat the same tower facade at every coordinate.
    const int floors=shape==1?2:shape==3?8:shape==5?6:tower?5:3;
    for(int floor=0;floor<floors;++floor)
    {
        const float by=sy+15.f+floor*(height-25.f)/floors;
        m_Renderer->DrawLine(sx-width*0.50f,by+5,sx+width*0.09f,by-5,1.5f,
            0.47f,0.46f,0.40f,0.6f*alpha);
        for(int pane=0;pane<(shape==1?4:shape==2?3:2);++pane)
        {
            const float wx=sx-width*0.41f+pane*width*(shape==1?0.17f:shape==2?0.20f:0.27f);
            const float wy=by+3.f-pane*3.f;
            const float light=Noise(x+floor,y+pane,417);
            m_Renderer->DrawRect(wx,wy,7.f,10.f,
                light>0.90f?0.62f:0.07f,light>0.90f?0.53f:0.15f,
                light>0.90f?0.29f:0.18f,alpha);
            if(light<0.18f)
                m_Renderer->DrawLine(wx-4,wy+4,wx+4,wy-4,1.3f,0.64f,0.61f,0.51f,alpha);
        }
    }
    // Roof profiles identify buildings even when the windows are in shadow.
    if(shape==1)
    {
        for(int bay=0;bay<3;++bay)
        {
            const float bx=sx-width*0.43f+bay*width*0.28f;
            const float saw[]={bx,roof+3,bx+11,roof+20,bx+24,roof+3};
            m_Renderer->DrawPolygon(saw,3,0.39f,0.38f,0.31f,alpha);
        }
        m_Renderer->DrawRect(sx-width*0.21f,sy+8,width*0.28f,31,0.10f,0.15f,0.16f,alpha);
    }
    else if(shape==2)
    {
        m_Renderer->DrawRect(sx-width*0.25f,roof+24,width*0.37f,34,
            frontR*0.83f,frontG*0.85f,frontB*0.88f,alpha);
        m_Renderer->DrawLine(sx-width*0.45f,roof+11,sx+width*0.33f,roof+11,
            3,0.53f,0.46f,0.33f,alpha);
    }
    else if(shape==3)
    {
        m_Renderer->DrawLine(sx+width*0.08f,roof+17,sx+width*0.08f,roof+57,
            3,0.47f,0.49f,0.47f,alpha);
        m_Renderer->DrawLine(sx-width*0.30f,roof+35,sx+width*0.42f,roof+35,
            2,0.47f,0.49f,0.47f,alpha);
    }
    else if(shape==4)
    {
        const float gable[]={sx-width*0.55f,roof+2,sx-width*0.05f,roof+42,
            sx+width*0.52f,roof+3};
        m_Renderer->DrawPolygon(gable,3,0.31f,0.29f,0.26f,alpha);
        m_Renderer->DrawLine(sx-width*0.55f,roof+2,sx-width*0.05f,roof+42,
            3,0.59f,0.48f,0.34f,alpha);
        m_Renderer->DrawRect(sx-width*0.27f,sy+18,13,25,0.12f,0.17f,0.17f,alpha);
    }
    else if(shape==5)
    {
        m_Renderer->DrawRect(sx-width*0.38f,roof+19,16,33,0.37f,0.39f,0.38f,alpha);
        m_Renderer->DrawRect(sx+width*0.20f,roof+14,14,24,0.30f,0.36f,0.37f,alpha);
        m_Renderer->DrawLine(sx-width*0.38f,roof+35,sx+width*0.20f,roof+32,
            4,0.45f,0.42f,0.32f,alpha);
    }
    // Missing panels, rooftop service equipment and improvised repairs.
    if(n>0.85f)
    {
        const float breach[]={sx+width*0.13f,roof-12,sx+width*0.52f,roof+3,
            sx+width*0.37f,roof-22};
        m_Renderer->DrawPolygon(breach,3,0.07f,0.12f,0.13f,alpha);
        m_Renderer->DrawLine(sx+width*0.37f,roof-20,sx+width*0.49f,roof+15,
            2,0.55f,0.42f,0.28f,alpha);
    }
    if(tower)
    {
        m_Renderer->DrawLine(sx-width*0.14f,roof+14,sx-width*0.14f,roof+42,
            2,0.44f,0.46f,0.43f,alpha);
        m_Renderer->DrawCircle(sx-width*0.14f,roof+42,3.5f,8,
            0.19f,0.58f,0.64f,0.7f*alpha);
    }
    if(warm>0.62f)
        LandscapePatch(m_Renderer,sx-width*0.50f,sy+8,8,13,n,0.22f,0.31f,0.20f,0.75f*alpha);
}

bool PrototypeWorld::StreetPropAt(int x,int y,
    StreetPropSpec* result) const
{
    if(x>=-kWorldExtent && x<=kWorldExtent && y>=-kWorldExtent && y<=kWorldExtent && !m_FacilityAccess.empty() &&
       m_FacilityAccess[(y+kWorldExtent)*kWorldSide+x+kWorldExtent]) return false;

    if(GetTerrain(x,y)!=Terrain::Rubble ||
       Noise(x,y,101)<0.90f) return false;
    if(x>=-kWorldExtent && x<=kWorldExtent &&
       y>=-kWorldExtent && y<=kWorldExtent)
    {
        const int cell=(y+kWorldExtent)*kWorldSide+x+kWorldExtent;
        if((!m_SidewalkTiles.empty() && m_SidewalkTiles[cell]) ||
           (!m_BuildingFootprints.empty() &&
            m_BuildingFootprints[cell]) ||
           (!m_FacilityFootprints.empty() &&
            m_FacilityFootprints[cell]))
            return false;
    }
    if(x>=-kWorldExtent+1 && x<kWorldExtent &&
       y>=-kWorldExtent+1 && y<kWorldExtent &&
       !m_BuildingAccess.empty())
        for(int oy=-1;oy<=1;++oy)
            for(int ox=-1;ox<=1;++ox)
                if(m_BuildingAccess[(y+oy+kWorldExtent)*kWorldSide+x+ox+kWorldExtent] ||
                   m_FacilityAccess[(y+oy+kWorldExtent)*kWorldSide+x+ox+kWorldExtent]) return false;
    const bool curb=GetTerrain(x+1,y)==Terrain::Road ||
        GetTerrain(x-1,y)==Terrain::Road ||
        GetTerrain(x,y+1)==Terrain::Road ||
        GetTerrain(x,y-1)==Terrain::Road;
    const float choice=Noise(x,y,103);
    StreetPropSpec spec={5,0,94.f,70.f,
        0.76f+Noise(x,y,102)*0.32f,
        Noise(x,y,105)>0.5f,0.48f,0.37f};
    if(curb && choice>0.84f)
        {spec.layer=13;spec.quadrant=0;spec.width=140.f;
         spec.height=75.f;spec.lengthRadius=1.24f;
         spec.widthRadius=0.61f;}
    else if(curb && choice>0.67f)
        {spec.quadrant=2;spec.width=118.f;spec.height=86.f;
         spec.lengthRadius=0.92f;spec.widthRadius=0.51f;}
    else if(curb && choice>0.54f)
        {spec.quadrant=3;spec.width=84.f;spec.height=144.f;
         spec.lengthRadius=0.22f;spec.widthRadius=0.22f;}
    else if(choice>0.36f)
        {spec.layer=13;spec.quadrant=2;spec.width=91.f;
         spec.height=79.f;spec.lengthRadius=0.72f;
         spec.widthRadius=0.47f;}
    if(Noise(x,y,814)>0.45f) {
        if(curb && choice>0.67f) {spec.layer=35;spec.quadrant=0;}
        else if(curb && choice>0.54f) {spec.layer=35;spec.quadrant=1;}
        else if(choice>0.36f) {spec.layer=35;spec.quadrant=3;}
        else if(choice<0.20f) {
            spec.layer=35;spec.quadrant=2;spec.width=82.f;spec.height=49.f;
            spec.lengthRadius=0.72f;spec.widthRadius=0.24f;
        }
    }
    const float physicalScale=spec.quadrant==3 && spec.layer==5?0.46f:
        (spec.layer==35 && spec.quadrant==1)?0.46f:
        (spec.layer==35 && spec.quadrant==2)?0.34f:
        (spec.layer==35 && spec.quadrant==3)?0.30f:
        (spec.layer==5 && spec.quadrant==0)?0.30f:0.52f;
    spec.width*=physicalScale*WorldContent::kStreetPropDisplayScale;
    spec.height*=physicalScale*WorldContent::kStreetPropDisplayScale;
    spec.lengthRadius*=physicalScale; spec.widthRadius*=physicalScale;
    if(result) *result=spec;
    return true;
}

void PrototypeWorld::DrawStreetProp(int x, int y, float sx, float sy, float elapsedSeconds)
{
	const float n=Noise(x,y,101);
    if(m_Renderer->HasPhotoAssets())
    {
        StreetPropSpec prop;
        if(!StreetPropAt(x,y,&prop)) return;
        DrawPhotoProp(m_Renderer,sx+(Noise(x,y,104)-0.5f)*8.f,
            sy,prop.quadrant,prop.width*prop.size,
            prop.height*prop.size,1.f,prop.layer,prop.mirror,
            0.82f+0.12f*Noise(x,y,106));
        return;
    }
	const bool settlement=x>m_StartX-9 && x<m_StartX+8 && y>m_StartY-8 && y<m_StartY+9;
	if(settlement && n>0.52f && ((x>=m_StartX-5 && x<=m_StartX-1 && y>=m_StartY+3 && y<=m_StartY+6) ||
            (x>=m_StartX+1 && x<=m_StartX+5 && y>=m_StartY-6 && y<=m_StartY-3)))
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
void PrototypeWorld::DrawCharacter(float screenX, float screenY, bool legacy, bool moving, bool player)
{
    const float bob=moving?sinf((m_PlayerX+m_PlayerY)*4.f)*1.2f:0.f;
    if(m_Renderer->HasPhotoAssets())
    {
        m_Renderer->DrawGroundShadow(screenX+2.f,screenY-3.f,
            40.f,13.f,0.65f);
        if(player && m_Renderer->HasPlayerAnimation()) {
            m_Renderer->DrawPlayerSprite(screenX,screenY-4.f,WorldContent::kPlayerScreenHeight);
            return;
        }
        m_Renderer->DrawSprite(7,player?0:1,
            screenX,screenY-4.f+bob,
            WorldContent::kHumanSpriteWidth,player?WorldContent::kPlayerScreenHeight:WorldContent::kNpcScreenHeight,
            legacy?0.93f:1.f);
        return;
    }
    screenY+=29.f;
    const float coatR=legacy?0.50f:0.19f;
    const float coatG=legacy?0.28f:0.43f;
    const float coatB=legacy?0.49f:0.45f;
    LandscapePatch(m_Renderer,screenX+3,screenY-29,17,6,1.f,
        0.025f,0.045f,0.05f,0.56f);
    // Boots and legs sit behind the coat.
    m_Renderer->DrawLine(screenX-6,screenY-13+bob,screenX-8,screenY-29+bob,
        5,0.09f,0.12f,0.14f);
    m_Renderer->DrawLine(screenX+6,screenY-13+bob,screenX+9,screenY-29+bob,
        5,0.08f,0.11f,0.12f);
    m_Renderer->DrawLine(screenX-9,screenY-29+bob,screenX-14,screenY-31+bob,
        5,0.10f,0.10f,0.10f);
    m_Renderer->DrawLine(screenX+9,screenY-29+bob,screenX+14,screenY-31+bob,
        5,0.10f,0.10f,0.10f);
    m_Renderer->DrawRect(screenX+12,screenY+1+bob,13,26,
        0.16f,0.23f,0.24f);
    const float coat[]={screenX-12,screenY+17+bob,screenX+13,screenY+15+bob,
        screenX+14,screenY-17+bob,screenX-13,screenY-16+bob};
    m_Renderer->DrawPolygon(coat,4,coatR,coatG,coatB);
    const float side[]={screenX+4,screenY+15+bob,screenX+13,screenY+15+bob,
        screenX+14,screenY-17+bob,screenX+4,screenY-15+bob};
    m_Renderer->DrawPolygon(side,4,coatR*0.58f,coatG*0.65f,coatB*0.70f);
    m_Renderer->DrawLine(screenX-12,screenY+8+bob,screenX-17,screenY-7+bob,
        6,coatR*0.7f,coatG*0.7f,coatB*0.7f);
    m_Renderer->DrawLine(screenX+10,screenY+7+bob,screenX+16,screenY-8+bob,
        6,coatR*0.55f,coatG*0.58f,coatB*0.60f);
    m_Renderer->DrawLine(screenX-5,screenY+16+bob,screenX+4,screenY-13+bob,
        2,0.60f,0.54f,0.37f);
    m_Renderer->DrawCircle(screenX,screenY+27+bob,10.f,16,
        0.67f,0.57f,0.46f);
    const float hood[]={screenX-11,screenY+26+bob,screenX-7,screenY+40+bob,
        screenX+7,screenY+40+bob,screenX+11,screenY+25+bob};
    m_Renderer->DrawPolygon(hood,4,coatR*0.65f,coatG*0.65f,coatB*0.67f);
    m_Renderer->DrawLine(screenX-5,screenY+26+bob,screenX+4,screenY+24+bob,
        1.2f,0.20f,0.18f,0.17f);
    m_Renderer->DrawRect(screenX+13,screenY-1+bob,4,6,
        legacy?0.87f:0.20f,legacy?0.40f:0.70f,0.70f);
    m_Renderer->DrawCircle(screenX,screenY+40+bob,15,18,
        legacy?0.60f:0.18f,legacy?0.25f:0.52f,0.61f,0.09f);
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
	return text+L"\nG 채집  B 배낭  V 보관  T 도구\nQ 조사  E 대화  K 학습  I 마을\nY 지원  P 연구  U 공개  H 위치\nR 라디오  M 모스  J 기록  N 새 월드";
}

void PrototypeWorld::DismissDialogue()
{
	m_InspectionPanel=false;
	m_DialogueRemaining=0.f;
	m_DialogueText.clear();
	m_DialoguePages.clear();
	m_DialoguePage=0;
}
