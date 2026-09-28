#include "stdafx.h"
#include "Actor.h"

Actor::Actor(ActorId id, ActorType type, float worldX, float worldY, int renderLayer)
	: m_Id(id), m_Type(type), m_WorldX(worldX), m_WorldY(worldY), m_RenderLayer(renderLayer)
{
}

void Actor::Update(float deltaTime)
{
	(void)deltaTime;
}

ActorId Actor::GetId() const
{
	return m_Id;
}

ActorType Actor::GetType() const
{
	return m_Type;
}

float Actor::GetWorldX() const
{
	return m_WorldX;
}

float Actor::GetWorldY() const
{
	return m_WorldY;
}

int Actor::GetRenderLayer() const
{
	return m_RenderLayer;
}

bool Actor::IsEnabled() const
{
	return m_Enabled;
}

bool Actor::IsActive() const
{
	return m_Active;
}

void Actor::SetPosition(float worldX, float worldY)
{
	m_WorldX = worldX;
	m_WorldY = worldY;
}

void Actor::SetEnabled(bool enabled)
{
	m_Enabled = enabled;

	if (!m_Enabled)
	{
		m_Active = false;
	}
}

void Actor::SetActive(bool active)
{
	m_Active = m_Enabled && active;
}
