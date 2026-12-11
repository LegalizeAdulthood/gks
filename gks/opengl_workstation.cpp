#include <gks/opengl_workstation.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GL/glcorearb.h>

#include <string_view>
#include <utility>

namespace
{
class ScopedContext
{
public:
    explicit ScopedContext(GLFWwindow *window)
        : previous(glfwGetCurrentContext()), target(window)
    {
        if (previous != target)
        {
            glfwMakeContextCurrent(target);
        }
    }

    ~ScopedContext()
    {
        if (previous != target)
        {
            glfwMakeContextCurrent(previous);
        }
    }

    explicit operator bool() const { return glfwGetCurrentContext() == target; }
    ScopedContext(const ScopedContext &) = delete;
    ScopedContext &operator=(const ScopedContext &) = delete;

private:
    GLFWwindow *previous;
    GLFWwindow *target;
};

using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;

class OpenGlWorkstation : public gks::Workstation
{
public:
    explicit OpenGlWorkstation(Window window) : window(std::move(window)) {}

    GLFWwindow *handle() const { return window.get(); }

    std::optional<Gipoint> rasterSize() const override
    {
        Gipoint result{};
        glfwGetFramebufferSize(window.get(), &result.x, &result.y);
        return result;
    }

private:
    Window window;
};
}

std::unique_ptr<gks::Workstation> gks::openGl(const Gconn *connection)
{
    if (!glfwInit())
    {
        return nullptr;
    }

    // The application may own other GLFW windows. Each workstation
    // destroys its own window and shares the process GLFW runtime.
    const bool hidden = connection && std::string_view{connection} == "hidden";
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    Window window{glfwCreateWindow(openGlWidth, openGlHeight, "GKS OpenGL", nullptr, nullptr),
        glfwDestroyWindow};
    glfwDefaultWindowHints();
    if (!window)
    {
        return nullptr;
    }

    {
        const ScopedContext context{window.get()};
        const PFNGLGETSTRINGPROC getString =
            reinterpret_cast<PFNGLGETSTRINGPROC>(glfwGetProcAddress("glGetString"));
        if (!context || !getString || !getString(GL_VERSION))
        {
            return nullptr;
        }
        glfwSwapInterval(0);
    }
    if (!hidden)
    {
        glfwShowWindow(window.get());
    }
    return std::make_unique<OpenGlWorkstation>(std::move(window));
}

GLFWwindow *gks::openGlWindow(const Workstation &workstation)
{
    const OpenGlWorkstation *target = dynamic_cast<const OpenGlWorkstation *>(&workstation);
    return target ? target->handle() : nullptr;
}
