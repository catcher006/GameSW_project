#pragma once
#include <cstdint>

struct GLFWwindow;
class Renderer;
class PrototypeWorld;
class Win32EventProfile;

namespace GameUi {
enum class Startup { Ready, Cancelled, Failed };
Startup Initialize(GLFWwindow* window, Renderer& renderer, bool title, bool audio,
                   bool useSeed, std::uint32_t seed);
void BindInput(GLFWwindow* window);
void ShowGame(GLFWwindow* window);
void AttachProfiler(GLFWwindow* window, Win32EventProfile& profile);
void Shutdown();

// The session may replace the world on load. Only borrow it for the current call.
PrototypeWorld& World();
bool Paused();
bool ExitRequested();
bool MovementEnabled();
bool DialogueVisible();
bool WorldPointer(GLFWwindow* window,double& u,double& v);
void FlushMapDrag();
void AutoSave(bool wake);
void UpdateSound();
void UpdateDialogueWindow();
void UpdateHudWindows();
}
