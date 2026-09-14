#pragma once

#include <array>
#include <string>

class Renderer;

class PrototypeWorld
{
public:
	PrototypeWorld(Renderer* renderer, int windowWidth, int windowHeight);

	void Update(float deltaTime);
	void Render(float elapsedSeconds);
	void SetMoveKey(int direction, bool pressed);
	void Interact();
	void BroadcastSignal();
	const std::wstring& GetDialogueText() const;

private:
	struct ResidentNpc
	{
		float worldX;
		float worldY;
		bool isLegacy;
	};

	float Noise(int x, int y, int salt) const;
	bool IsChunkActive(int tileX, int tileY) const;
	int FindNearbyResident() const;
	void WorldToScreen(float worldX, float worldY, float* screenX, float* screenY) const;
	void DrawGround();
	void DrawBuilding(int tileX, int tileY, float screenX, float screenY);
	void DrawStreetProp(int tileX, int tileY, float screenX, float screenY, float elapsedSeconds);
	void DrawCharacter(float screenX, float screenY, bool legacy, bool moving);
	void PrintGeneratedNpcDialogue();
	void SetDialogue(const std::string& utf8Text);
	void DrawHud(float elapsedSeconds);

	Renderer* m_Renderer = nullptr;
	int m_WindowWidth = 0;
	int m_WindowHeight = 0;
	float m_PlayerX = 0.f;
	float m_PlayerY = 0.f;
	float m_CameraX = 0.f;
	float m_CameraY = 0.f;
	float m_Health = 82.f;
	float m_Stamina = 71.f;
	float m_Thirst = 58.f;
	float m_Contamination = 12.f;
	bool m_MoveLeft = false;
	bool m_MoveRight = false;
	bool m_MoveUp = false;
	bool m_MoveDown = false;
	bool m_PlayerMoving = false;
	float m_InteractionPulse = 0.f;
	int m_NpcConversationCount = 0;
	std::wstring m_DialogueText;
	float m_DialogueRemaining = 0.f;
	std::array<ResidentNpc, 4> m_Residents =
	{{
		{ -1.25f, 1.25f, true },
		{ 11.0f, -8.0f, false },
		{ 20.0f, 9.0f, false },
		{ -17.0f, -13.0f, false },
	}};
};
