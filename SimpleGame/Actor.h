#pragma once

#include <cstdint>

using ActorId = std::uint64_t;

enum class ActorType
{
	Player,
	Resident,
	Loot,
	WeaponShop,
	Boss,
	Facility,
    MachineEnemy,
};

class Actor
{
public:
	Actor(ActorId id, ActorType type, float worldX, float worldY, int renderLayer);
	virtual ~Actor() = default;

	virtual void Update(float deltaTime);

	ActorId GetId() const;
	ActorType GetType() const;
	float GetWorldX() const;
	float GetWorldY() const;
	int GetRenderLayer() const;
	bool IsEnabled() const;
	bool IsActive() const;

	void SetPosition(float worldX, float worldY);
	void SetEnabled(bool enabled);
	void SetActive(bool active);

private:
	ActorId m_Id;
	ActorType m_Type;
	float m_WorldX;
	float m_WorldY;
	int m_RenderLayer;
	bool m_Enabled = true;
	bool m_Active = false;
};
