#pragma once

#include "Actor.h"

#include <memory>
#include <vector>

class SceneGraph
{
public:
	ActorId AddActor(ActorType type, float worldX, float worldY);
	void Clear();
	void Cull(float cameraX, float cameraY, int chunkTileSize, int activeChunkRadius);

	Actor* FindActor(ActorId id);
	const Actor* FindActor(ActorId id) const;
	bool IsActorActive(ActorId id) const;

private:
	// Actor IDs are one-based indexes. Actors are appended until Clear().
	std::vector<std::unique_ptr<Actor>> m_Actors;
};
