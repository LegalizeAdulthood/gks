#include <gks/opengl_workstation.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GL/glcorearb.h>

#include <algorithm>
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

#define GKS_GL_FUNCTIONS(F) \
    F(PFNGLGETSTRINGPROC, GetString) \
    F(PFNGLGETINTEGERVPROC, GetIntegerv) \
    F(PFNGLGETERRORPROC, GetError) \
    F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) \
    F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
    F(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) \
    F(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) \
    F(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) \
    F(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) \
    F(PFNGLRENDERBUFFERSTORAGEPROC, RenderbufferStorage) \
    F(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
    F(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) \
    F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
    F(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
    F(PFNGLCLEARCOLORPROC, ClearColor) \
    F(PFNGLCLEARPROC, Clear) \
    F(PFNGLREADPIXELSPROC, ReadPixels)

struct OpenGlFunctions
{
#define GKS_GL_MEMBER(type, name) type name = nullptr;
    GKS_GL_FUNCTIONS(GKS_GL_MEMBER)
#undef GKS_GL_MEMBER

    bool load()
    {
#define GKS_GL_LOAD(type, name) name = reinterpret_cast<type>(glfwGetProcAddress("gl" #name));
        GKS_GL_FUNCTIONS(GKS_GL_LOAD)
#undef GKS_GL_LOAD
#define GKS_GL_CHECK(type, name) name &&
        return GKS_GL_FUNCTIONS(GKS_GL_CHECK) true;
#undef GKS_GL_CHECK
    }
};

#undef GKS_GL_FUNCTIONS

struct RenderTarget
{
    GLuint framebuffer = 0;
    GLuint color = 0;
};

class OpenGlWorkstation : public gks::Workstation
{
public:
    explicit OpenGlWorkstation(Window window) : window(std::move(window))
    {
        colors.fill(gks::openGlColors[1]);
        std::copy(gks::openGlColors.begin(), gks::openGlColors.end(), colors.begin());
    }

    ~OpenGlWorkstation() override
    {
        const ScopedContext context{window.get()};
        if (context && gl.DeleteFramebuffers)
        {
            release(multisampled);
            release(resolved);
        }
    }

    bool initialize()
    {
        const ScopedContext context{window.get()};
        if (!context || !gl.load() || !gl.GetString(GL_VERSION))
        {
            return false;
        }
        glfwSwapInterval(0);
        Gipoint framebuffer{};
        glfwGetFramebufferSize(window.get(), &framebuffer.x, &framebuffer.y);
        if (framebuffer.x <= 0 || framebuffer.y <= 0)
        {
            framebuffer = {gks::openGlWidth, gks::openGlHeight};
        }
        if (!resize(framebuffer) || !clear(GALWAYS))
        {
            return false;
        }
        glfwSetWindowUserPointer(window.get(), this);
        glfwSetWindowRefreshCallback(window.get(), [](GLFWwindow *refreshed) {
            OpenGlWorkstation *target = static_cast<OpenGlWorkstation *>(glfwGetWindowUserPointer(refreshed));
            target->present();
        });
        return true;
    }

    GLFWwindow *handle() const { return window.get(); }
    std::optional<Gipoint> rasterSize() const override { return size; }

    void setColor(Gint index, const Gcobundl &color) override
    {
        if (index >= 0 && index < gks::openGlColorCount)
        {
            colors[index] = color;
        }
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        const ScopedContext context{window.get()};
        if (!context)
        {
            return false;
        }
        const Gcobundl &color = colors[0];
        gl.BindFramebuffer(GL_FRAMEBUFFER, drawingTarget());
        gl.ClearColor(color.red, color.green, color.blue, 1);
        gl.Clear(GL_COLOR_BUFFER_BIT);
        return gl.GetError() == GL_NO_ERROR;
    }

    bool prepareRegeneration(Gipoint &newSize) override
    {
        glfwPollEvents();
        Gipoint requested{};
        glfwGetFramebufferSize(window.get(), &requested.x, &requested.y);
        if (requested.x <= 0 || requested.y <= 0 || (requested.x == size.x && requested.y == size.y))
        {
            return true;
        }
        const ScopedContext context{window.get()};
        if (!context || !resize(requested))
        {
            return false;
        }
        newSize = size;
        return true;
    }

    bool update() override
    {
        glfwPollEvents();
        return present();
    }

    bool present()
    {
        const ScopedContext context{window.get()};
        if (!context)
        {
            return false;
        }

        resolve();
        Gipoint display{};
        glfwGetFramebufferSize(window.get(), &display.x, &display.y);
        if (display.x > 0 && display.y > 0)
        {
            gl.BindFramebuffer(GL_READ_FRAMEBUFFER, resolved.framebuffer);
            gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            gl.BlitFramebuffer(0, 0, size.x, size.y, 0, 0, display.x, display.y,
                GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glfwSwapBuffers(window.get());
        }
        return gl.GetError() == GL_NO_ERROR;
    }

    std::optional<std::array<unsigned char, 4>> pixel(Gipoint position) const
    {
        const ScopedContext context{window.get()};
        if (!context || position.x < 0 || position.y < 0 ||
            position.x >= size.x || position.y >= size.y)
        {
            return std::nullopt;
        }
        resolve();
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, resolved.framebuffer);
        std::array<unsigned char, 4> result{};
        gl.ReadPixels(position.x, position.y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return gl.GetError() == GL_NO_ERROR
            ? std::optional<std::array<unsigned char, 4>>(result) : std::nullopt;
    }

private:
    bool resize(Gipoint dimensions)
    {
        RenderTarget replacement;
        if (!createTarget(replacement, dimensions, 1))
        {
            return false;
        }

        RenderTarget multisampleReplacement;
        GLint samples = 0;
        gl.GetIntegerv(GL_MAX_SAMPLES, &samples);
        if (samples > 1 && !createTarget(multisampleReplacement, dimensions, std::min(4, samples)))
        {
            gl.GetError();
        }
        release(multisampled);
        release(resolved);
        resolved = replacement;
        multisampled = multisampleReplacement;
        size = dimensions;
        return true;
    }

    bool createTarget(RenderTarget &target, Gipoint dimensions, GLint samples)
    {
        gl.GenFramebuffers(1, &target.framebuffer);
        gl.GenRenderbuffers(1, &target.color);
        gl.BindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
        gl.BindRenderbuffer(GL_RENDERBUFFER, target.color);
        if (samples > 1)
        {
            gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8,
                dimensions.x, dimensions.y);
        }
        else
        {
            gl.RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, dimensions.x, dimensions.y);
        }
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
            target.color);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            release(target);
            return false;
        }
        return true;
    }

    void release(RenderTarget &target)
    {
        if (target.framebuffer)
        {
            gl.DeleteFramebuffers(1, &target.framebuffer);
        }
        if (target.color)
        {
            gl.DeleteRenderbuffers(1, &target.color);
        }
        target = {};
    }

    GLuint drawingTarget() const
    {
        return multisampled.framebuffer ? multisampled.framebuffer : resolved.framebuffer;
    }

    void resolve() const
    {
        if (multisampled.framebuffer)
        {
            gl.BindFramebuffer(GL_READ_FRAMEBUFFER, multisampled.framebuffer);
            gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved.framebuffer);
            gl.BlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y,
                GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
    }

    Window window;
    OpenGlFunctions gl;
    Gipoint size{};
    RenderTarget resolved;
    RenderTarget multisampled;
    std::array<Gcobundl, gks::openGlColorCount> colors;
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

    std::unique_ptr<OpenGlWorkstation> result = std::make_unique<OpenGlWorkstation>(std::move(window));
    if (!result->initialize())
    {
        return nullptr;
    }
    if (!hidden)
    {
        glfwShowWindow(result->handle());
    }
    return result;
}

GLFWwindow *gks::openGlWindow(const Workstation &workstation)
{
    const OpenGlWorkstation *target = dynamic_cast<const OpenGlWorkstation *>(&workstation);
    return target ? target->handle() : nullptr;
}

std::optional<std::array<unsigned char, 4>> gks::openGlPixel(const Workstation &workstation,
    Gipoint position)
{
    const OpenGlWorkstation *target = dynamic_cast<const OpenGlWorkstation *>(&workstation);
    return target ? target->pixel(position) : std::nullopt;
}
