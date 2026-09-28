#include "stdafx.h"
#include "SceneGraph.h"

#include <algorithm>
#include <cmath>

ActorId SceneGraph::AddActor(ActorType type, float worldX, float worldY, int renderLayer)
{
	const ActorId id = m_NextActorId++;
	m_Actors.emplace_back(new Actor(id, type, worldX, worldY, renderLayer));
	return id;
}

void SceneGraph::Clear()
{
	m_Actors.clear();
	m_ActiveActors.clear();
	m_NextActorId = 1;
}

void SceneGraph::Update(float deltaTime)
{
	for (const std::unique_ptr<Actor>& actor : m_Actors)
	{
		actor->Update(deltaTime);
	}
}

void SceneGraph::Cull(float cameraX, float cameraY, int chunkTileSize, int activeChunkRadius)
{
	m_ActiveActors.clear();

	for (const std::unique_ptr<Actor>& actor : m_Actors)
	{
		const bool active = IsInActiveChunk(actor->GetWorldX(), actor->GetWorldY(), cameraX, cameraY,
			chunkTileSize, activeChunkRadius);
		actor->SetActive(active);

		if (actor->IsActive())
		{
			m_ActiveActors.push_back(actor.get());
		}
	}

	std::stable_sort(m_ActiveActors.begin(), m_ActiveActors.end(), [](const Actor* left, const Actor* right)
	{
		return left->GetRenderLayer() < right->GetRenderLayer();
	});
}

Actor* SceneGraph::FindActor(ActorId id)
{
	for (const std::unique_ptr<Actor>& actor : m_Actors)
	{
		if (actor->GetId() == id)
		{
			return actor.get();
		}
	}

	return nullptr;
}

const Actor* SceneGraph::FindActor(ActorId id) const
{
	for (const std::unique_ptr<Actor>& actor : m_Actors)
	{
		if (actor->GetId() == id)
		{
			return actor.get();
		}
	}

	return nullptr;
}

bool SceneGraph::IsActorActive(ActorId id) const
{
	const Actor* actor = FindActor(id);
	return actor != nullptr && actor->IsActive();
}

const std::vector<Actor*>& SceneGraph::GetActiveActors() const
{
	return m_ActiveActors;
}

bool SceneGraph::IsInActiveChunk(float worldX, float worldY, float cameraX, float cameraY,
	int chunkTileSize, int activeChunkRadius)
{
	const float chunkSize = static_cast<float>(chunkTileSize);
	const int cameraChunkX = static_cast<int>(floorf(cameraX / chunkSize));
	const int cameraChunkY = static_cast<int>(floorf(cameraY / chunkSize));
	const int actorChunkX = static_cast<int>(floorf(worldX / chunkSize));
	const int actorChunkY = static_cast<int>(floorf(worldY / chunkSize));

	return std::abs(actorChunkX - cameraChunkX) <= activeChunkRadius &&
		std::abs(actorChunkY - cameraChunkY) <= activeChunkRadius;
}
