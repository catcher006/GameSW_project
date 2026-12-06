#include "stdafx.h"
#include "SceneGraph.h"

#include <cmath>

ActorId SceneGraph::AddActor(ActorType type, float worldX, float worldY)
{
	const ActorId id = static_cast<ActorId>(m_Actors.size()) + 1;
	m_Actors.emplace_back(new Actor(type, worldX, worldY));
	return id;
}

void SceneGraph::Clear()
{
	m_Actors.clear();
}

void SceneGraph::Cull(float cameraX, float cameraY, int chunkTileSize, int activeChunkRadius)
{
	const float chunkSize = static_cast<float>(chunkTileSize);
	const int cameraChunkX = static_cast<int>(floorf(cameraX / chunkSize));
	const int cameraChunkY = static_cast<int>(floorf(cameraY / chunkSize));

	for (const std::unique_ptr<Actor>& actor : m_Actors)
	{
		const int actorChunkX = static_cast<int>(floorf(actor->GetWorldX() / chunkSize));
		const int actorChunkY = static_cast<int>(floorf(actor->GetWorldY() / chunkSize));
		const bool active = std::abs(actorChunkX - cameraChunkX) <= activeChunkRadius &&
			std::abs(actorChunkY - cameraChunkY) <= activeChunkRadius;
		actor->SetActive(active);
	}
}

Actor* SceneGraph::FindActor(ActorId id)
{
	return id > 0 && id <= m_Actors.size() ? m_Actors[static_cast<size_t>(id - 1)].get() : nullptr;
}

const Actor* SceneGraph::FindActor(ActorId id) const
{
	return id > 0 && id <= m_Actors.size() ? m_Actors[static_cast<size_t>(id - 1)].get() : nullptr;
}

bool SceneGraph::IsActorActive(ActorId id) const
{
	const Actor* actor = FindActor(id);
	return actor != nullptr && actor->IsActive();
}
