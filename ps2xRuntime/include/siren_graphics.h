#pragma once
// Before the first window: raylib needs OpenGL 3.3 and stops the program without a word when the driver lacks it.
#include <cstdio>

extern "C"
{
    int glfwInit(void);
    void glfwDefaultWindowHints(void);
    void glfwWindowHint(int, int);
    void *glfwCreateWindow(int, int, const char *, void *, void *);
    void glfwDestroyWindow(void *);
#ifdef _WIN32
    __declspec(dllimport) int __stdcall MessageBoxA(void *, const char *, const char *, unsigned);
#endif
}

namespace siren
{
    inline bool graphicsReady()
    {
        void *window = nullptr;
        if (glfwInit())
        {
            glfwDefaultWindowHints();
            glfwWindowHint(0x00020004, 0);          // GLFW_VISIBLE
            glfwWindowHint(0x00022002, 3);          // GLFW_CONTEXT_VERSION_MAJOR
            glfwWindowHint(0x00022003, 3);          // GLFW_CONTEXT_VERSION_MINOR
            glfwWindowHint(0x00022008, 0x00032001); // core profile
            glfwWindowHint(0x00022006, 1);          // GLFW_OPENGL_FORWARD_COMPAT, which macOS asks for
            window = glfwCreateWindow(16, 16, "test", nullptr, nullptr);
            glfwDefaultWindowHints();
        }
        if (window)
        {
            glfwDestroyWindow(window);
            return true;
        }
        const char *const text = "This computer's graphics driver does not offer OpenGL 3.3, which the game needs.\n\n"
                                 "Install the latest driver from the maker of the graphics card (NVIDIA, AMD or Intel), then try again.";
        std::fprintf(stderr, "[gl] %s\n", text);
#ifdef _WIN32
        MessageBoxA(nullptr, text, "Re-Siren Forbidden", 0x10010); // error, in front
#endif
        return false;
    }
}
