#pragma once

#include <cstdint>

using ActorId = std::uint64_t;

enum class ActorType
{
	Player,
	Resident,
	Loot,
	EquipmentCache,
	Facility,
    MachineEnemy,
};

class Actor
{
public:
	Actor(ActorType type, float worldX, float worldY);

	ActorType GetType() const;
	float GetWorldX() const;
	float GetWorldY() const;
	bool IsEnabled() const;
	bool IsActive() const;

	void SetPosition(float worldX, float worldY);
	void SetEnabled(bool enabled);
	void SetActive(bool active);

private:
	ActorType m_Type;
	float m_WorldX;
	float m_WorldY;
	bool m_Enabled = true;
	bool m_Active = false;
};
