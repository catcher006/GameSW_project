#pragma once
#include <Windows.h>

struct GLFWwindow;
class PrototypeWorld;

struct MovementPollSample {
    double queueMs = 0.0;
    double dispatchMs = 0.0;
    double glfwMs = 0.0;
    unsigned movementKeydowns = 0;
};

void UpdateMovement(GLFWwindow* window,PrototypeWorld& world);
void PollGameEvents(HWND gameWindow,double& nextIdlePoll,MovementPollSample* sample);
