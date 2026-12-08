#pragma once
#include <Windows.h>

struct GLFWwindow;
struct MovementPollSample;
class PrototypeWorld;

void UpdateMovement(GLFWwindow* window,PrototypeWorld& world,bool allowArrowKeys=true);
void PollGameEvents(HWND gameWindow,double& nextIdlePoll,MovementPollSample* sample);
