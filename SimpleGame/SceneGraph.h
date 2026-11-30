#pragma once

#include "Actor.h"

#include <memory>
#include <vector>

class SceneGraph
{
public:
	ActorId AddActor(ActorType type, float worldX, float worldY, int renderLayer);
	void Clear();
	void Update(float deltaTime);
	void Cull(float cameraX, float cameraY, int chunkTileSize, int activeChunkRadius);

	Actor* FindActor(ActorId id);
	const Actor* FindActor(ActorId id) const;
	bool IsActorActive(ActorId id) const;
	const std::vector<Actor*>& GetActiveActors() const;

	static bool IsInActiveChunk(float worldX, float worldY, float cameraX, float cameraY,
		int chunkTileSize, int activeChunkRadius);

private:
	// Actor IDs are one-based indexes. Actors are appended until Clear().
	std::vector<std::unique_ptr<Actor>> m_Actors;
	std::vector<Actor*> m_ActiveActors;
};
