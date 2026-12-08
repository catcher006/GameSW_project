#pragma once

#define GLFW_INCLUDE_NONE
#define GLFW_DLL
#include "Dependencies/GLFW/include/GLFW/glfw3.h"
#include <cstdio>

class GlfwWindow
{
public:
    GlfwWindow(int width, int height, const char* title, bool visible = true,
        int x = GLFW_ANY_POSITION, int y = GLFW_ANY_POSITION, bool maximized = false)
    {
        glfwSetErrorCallback([](int code, const char* message) {
            std::fprintf(stderr, "GLFW error %d: %s\n", code, message);
        });
        if (!glfwInit()) return;

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_COMPAT_PROFILE);
        glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);
        glfwWindowHint(GLFW_MAXIMIZED, maximized ? GLFW_TRUE : GLFW_FALSE);
        glfwWindowHint(GLFW_POSITION_X, x);
        glfwWindowHint(GLFW_POSITION_Y, y);
        window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
        if (window_)
        {
            glfwMakeContextCurrent(window_);
            glfwSwapInterval(0);
        }
    }

    ~GlfwWindow() { glfwTerminate(); }
    GlfwWindow(const GlfwWindow&) = delete;
    GlfwWindow& operator=(const GlfwWindow&) = delete;

    GLFWwindow* Get() const { return window_; }

private:
    GLFWwindow* window_ = nullptr;
};
