#include "stdafx.h"
#include "FrameProfile.h"
#include "GameInput.h"
#include "Dependencies/GLFW/include/GLFW/glfw3.h"
#include "PrototypeWorld.h"

void UpdateMovement(GLFWwindow* window,PrototypeWorld& world,bool allowArrowKeys)
{
    const int keys[][2] = {
        {GLFW_KEY_A, GLFW_KEY_LEFT}, {GLFW_KEY_D, GLFW_KEY_RIGHT},
        {GLFW_KEY_W, GLFW_KEY_UP}, {GLFW_KEY_S, GLFW_KEY_DOWN}
    };
    for (int direction = 0; direction < 4; ++direction)
        world.SetMoveKey(direction, glfwGetKey(window, keys[direction][0]) == GLFW_PRESS ||
            (allowArrowKeys && glfwGetKey(window, keys[direction][1]) == GLFW_PRESS));

    world.SetRunKey(glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS);
}

static bool IsMovementKeydown(const MSG& message, HWND gameWindow)
{
    return message.hwnd == gameWindow && message.message == WM_KEYDOWN &&
        (message.wParam == 'W' || message.wParam == 'A' ||
         message.wParam == 'S' || message.wParam == 'D');
}

void PollGameEvents(HWND gameWindow, double& nextIdlePoll, MovementPollSample* sample)
{
    const double started = glfwGetTime();
    const DWORD pending = HIWORD(GetQueueStatus(QS_ALLINPUT));
    // GLFW also maintains modifier and cursor state. Service that work on a
    // short deadline when idle, and process all pending Windows input immediately.
    if (!pending && started < nextIdlePoll) {
        if (sample) sample->queueMs = (glfwGetTime() - started) * 1000.0;
        return;
    }
    nextIdlePoll = started + 0.004;
    // The game window accepts physical keys only. Movement keydowns do not
    // need TranslateMessage to post an extra WM_CHAR back to this thread.
    // Process only a contiguous prefix, leaving other windows, shortcuts,
    // IME and quit messages, as well as platform housekeeping, to GLFW.
    if (pending & (QS_KEY | QS_POSTMESSAGE)) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE) &&
               IsMovementKeydown(message, gameWindow)) {
            if (GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0) break;
            if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) break;
            // Peeking may deliver sent messages reentrantly. If one posted
            // quit, hand it back to the GLFW quit handler.
            if (message.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(message.wParam));
                break;
            }
            const double dispatchStarted = sample ? glfwGetTime() : 0.0;
            if (IsMovementKeydown(message, gameWindow)) {
                if (sample) ++sample->movementKeydowns;
            } else {
                TranslateMessage(&message);
            }
            DispatchMessageW(&message);
            if (sample) sample->dispatchMs += (glfwGetTime() - dispatchStarted) * 1000.0;
        }
    }
    const double beforeGlfw = sample ? glfwGetTime() : 0.0;
    glfwPollEvents();
    if (sample) {
        sample->queueMs = (beforeGlfw - started) * 1000.0 - sample->dispatchMs;
        sample->glfwMs = (glfwGetTime() - beforeGlfw) * 1000.0;
    }
}

