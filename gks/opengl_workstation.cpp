#include <gks/opengl_workstation.h>
#include <gks/contour_fill.h>
#include <gks/polyline.h>
#include <gks/raster_pattern.h>
#include <gks/outline_path.h>
#include <gks/stroke_text.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GL/glcorearb.h>

#include <algorithm>
#include <cmath>
#include <limits>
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
    F(PFNGLREADPIXELSPROC, ReadPixels) \
    F(PFNGLCREATESHADERPROC, CreateShader) \
    F(PFNGLSHADERSOURCEPROC, ShaderSource) \
    F(PFNGLCOMPILESHADERPROC, CompileShader) \
    F(PFNGLGETSHADERIVPROC, GetShaderiv) \
    F(PFNGLDELETESHADERPROC, DeleteShader) \
    F(PFNGLCREATEPROGRAMPROC, CreateProgram) \
    F(PFNGLATTACHSHADERPROC, AttachShader) \
    F(PFNGLLINKPROGRAMPROC, LinkProgram) \
    F(PFNGLGETPROGRAMIVPROC, GetProgramiv) \
    F(PFNGLDELETEPROGRAMPROC, DeleteProgram) \
    F(PFNGLUSEPROGRAMPROC, UseProgram) \
    F(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) \
    F(PFNGLUNIFORM2FPROC, Uniform2f) \
    F(PFNGLUNIFORM3FPROC, Uniform3f) \
    F(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) \
    F(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
    F(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) \
    F(PFNGLGENBUFFERSPROC, GenBuffers) \
    F(PFNGLDELETEBUFFERSPROC, DeleteBuffers) \
    F(PFNGLBINDBUFFERPROC, BindBuffer) \
    F(PFNGLBUFFERDATAPROC, BufferData) \
    F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) \
    F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
    F(PFNGLDRAWARRAYSPROC, DrawArrays) \
    F(PFNGLENABLEPROC, Enable) \
    F(PFNGLDISABLEPROC, Disable) \
    F(PFNGLSCISSORPROC, Scissor) \
    F(PFNGLVIEWPORTPROC, Viewport)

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
            if (program)
            {
                gl.DeleteProgram(program);
            }
            if (vertexBuffer)
            {
                gl.DeleteBuffers(1, &vertexBuffer);
            }
            if (vertexArray)
            {
                gl.DeleteVertexArrays(1, &vertexArray);
            }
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
        if (!resize(framebuffer) || !initializeGeometry() || !clear(GALWAYS))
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

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (points.size() < 2 || !(scale > 0) || !std::isfinite(scale) || !std::isfinite(widthScale))
        {
            return;
        }
        const Glimit clipPixels = deviceClip(transform, clip, scale);
        const Gfloat width = std::clamp(widthScale, 1.0f, 1024.0f);
        const Gfloat radius = width / 2;
        const Glimit centerClip{clipPixels.xmin - radius, clipPixels.xmax + radius,
            clipPixels.ymin - radius, clipPixels.ymax + radius};
        std::vector<Gpoint> vertices;
        Gpoint previous = gks::mapWorkstationPoint(points.front(), transform, scale);
        double phase = 0;
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            const Gpoint current = gks::mapWorkstationPoint(points[index], transform, scale);
            const double length = distance(previous, current);
            if (std::isfinite(length) && length > 0)
            {
                appendStroke({previous, current}, centerClip, lineType, width, phase, vertices);
                phase += length;
            }
            previous = current;
        }
        drawTriangles(vertices, colorAt(colorIndex), clipPixels);
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat markerSize, Gint colorIndex,
        [[maybe_unused]] Gfloat deviceRadius) override
    {
        return type == GMK_DOT && drawDotBatch(&center, 1, transform, clip, colorIndex) == 1;
    }

    std::size_t drawDotBatch(const Gpoint *centers, std::size_t count, const Gtran &transform,
        const Glimit *clip, Gint colorIndex) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return count;
        }
        const Glimit bounds = deviceClip(transform, clip, scale);
        std::vector<Gpoint> pixels;
        for (std::size_t index = 0; index < count; ++index)
        {
            const Gpoint position = gks::mapWorkstationPoint(centers[index], transform, scale);
            if (position.x >= bounds.xmin && position.x <= bounds.xmax &&
                position.y >= bounds.ymin && position.y <= bounds.ymax)
            {
                const Gfloat x = std::round(position.x);
                const Gfloat y = std::round(position.y);
                appendQuad(pixels, {x - 0.5f, y - 0.5f}, {x + 0.5f, y - 0.5f},
                    {x + 0.5f, y + 0.5f}, {x - 0.5f, y + 0.5f});
            }
        }
        drawTriangles(pixels, colorAt(colorIndex), bounds);
        return count;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        if (area.points.size() < 3)
        {
            return;
        }
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (area.interior == GHOLLOW)
        {
            std::vector<Gpoint> outline = area.points;
            outline.push_back(outline.front());
            polyline(outline, transform, GLN_SOLID, area.colorIndex, 1, clip);
            return;
        }
        if (area.interior == GHATCH)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &span) {
                    polyline(span, transform, GLN_SOLID, area.colorIndex, 1, clip);
                });
            return;
        }

        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }
        const Glimit bounds = deviceClip(transform, clip, scale);
        if (area.interior == GPATTERN && area.indexedPattern)
        {
            drawPattern(area, transform, scale, bounds);
            return;
        }
        drawContours({gks::clipFillContour(area.points, transform.w)}, transform, scale,
            true, area.colorIndex, bounds);
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        if (gks::drawOutlineText(*this, text, transform))
        {
            return;
        }
        const bool filled = gks::usesGliFilledFont(text);
        gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &path) {
            if (filled && path.size() > 2)
            {
                fillArea({path, text.clip, GSOLID, 1, text.colorIndex}, transform);
            }
            polyline(path, transform, GLN_SOLID, text.colorIndex, 1, text.clip ? &*text.clip : nullptr);
        }, filled);
    }

    bool textExtent(const gks::Text &text, [[maybe_unused]] const Gtran &transform,
        Gextent &extent) const override
    {
        extent = gks::strokeTextExtent(text, gks::usesGliFilledFont(text));
        return true;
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
    static double distance(Gpoint first, Gpoint last)
    {
        return std::hypot(static_cast<double>(last.x) - first.x, static_cast<double>(last.y) - first.y);
    }

    static void appendQuad(std::vector<Gpoint> &vertices, Gpoint a, Gpoint b, Gpoint c, Gpoint d)
    {
        vertices.insert(vertices.end(), {a, b, c, a, c, d});
    }

    static void appendStroke(const std::vector<Gpoint> &segment, const Glimit &clip, Gint lineType,
        Gfloat width, double phase, std::vector<Gpoint> &vertices)
    {
        gks::forEachClippedPolyline(segment, clip, [&](const std::vector<Gpoint> &clipped) {
            const double offset = phase + distance(segment.front(), clipped.front());
            gks::forEachDashedPolyline(clipped, lineType, [&](const std::vector<Gpoint> &run) {
                const Gpoint a = run.front();
                const Gpoint b = run.back();
                const double length = distance(a, b);
                if (length > 0)
                {
                    const Gfloat x = static_cast<Gfloat>((b.y - a.y) * width / (2 * length));
                    const Gfloat y = static_cast<Gfloat>((a.x - b.x) * width / (2 * length));
                    appendQuad(vertices, {a.x + x, a.y + y}, {b.x + x, b.y + y},
                        {b.x - x, b.y - y}, {a.x - x, a.y - y});
                }
            }, 1, offset);
        });
    }

    Glimit deviceClip(const Gtran &transform, const Glimit *clip, Gfloat scale) const
    {
        Glimit bounds = transform.w;
        if (clip)
        {
            bounds = {std::max(bounds.xmin, clip->xmin), std::min(bounds.xmax, clip->xmax),
                std::max(bounds.ymin, clip->ymin), std::min(bounds.ymax, clip->ymax)};
        }
        const Gpoint minimum = gks::mapWorkstationPoint({bounds.xmin, bounds.ymin}, transform, scale);
        const Gpoint maximum = gks::mapWorkstationPoint({bounds.xmax, bounds.ymax}, transform, scale);
        return {std::max(minimum.x, 0.0f), std::min(maximum.x, size.x - 1.0f),
            std::max(minimum.y, 0.0f), std::min(maximum.y, size.y - 1.0f)};
    }

    GLuint compileShader(GLenum kind, const char *source)
    {
        const GLuint shader = gl.CreateShader(kind);
        gl.ShaderSource(shader, 1, &source, nullptr);
        gl.CompileShader(shader);
        GLint compiled = GL_FALSE;
        gl.GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (!compiled)
        {
            gl.DeleteShader(shader);
            return 0;
        }
        return shader;
    }

    bool initializeGeometry()
    {
        const GLuint vertex = compileShader(GL_VERTEX_SHADER, R"GLSL(#version 330 core
layout(location = 0) in vec2 position;
uniform vec2 extent;
void main()
{
    gl_Position = vec4(2.0 * (position + vec2(0.5)) / extent - 1.0, 0.0, 1.0);
}
)GLSL");
        const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, R"GLSL(#version 330 core
out vec4 color;
uniform vec3 ink;
void main()
{
    color = vec4(ink, 1.0);
}
)GLSL");
        if (vertex && fragment)
        {
            program = gl.CreateProgram();
            gl.AttachShader(program, vertex);
            gl.AttachShader(program, fragment);
            gl.LinkProgram(program);
        }
        if (vertex)
        {
            gl.DeleteShader(vertex);
        }
        if (fragment)
        {
            gl.DeleteShader(fragment);
        }
        GLint linked = GL_FALSE;
        if (program)
        {
            gl.GetProgramiv(program, GL_LINK_STATUS, &linked);
        }
        if (!linked)
        {
            return false;
        }
        extentUniform = gl.GetUniformLocation(program, "extent");
        inkUniform = gl.GetUniformLocation(program, "ink");
        gl.GenVertexArrays(1, &vertexArray);
        gl.GenBuffers(1, &vertexBuffer);
        gl.BindVertexArray(vertexArray);
        gl.BindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
        gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Gpoint), nullptr);
        gl.EnableVertexAttribArray(0);
        return gl.GetError() == GL_NO_ERROR;
    }

    void drawTriangles(const std::vector<Gpoint> &vertices, const Gcobundl &color, const Glimit &clip)
    {
        if (vertices.empty() || vertices.size() > std::numeric_limits<GLsizei>::max() ||
            !(clip.xmin <= clip.xmax && clip.ymin <= clip.ymax))
        {
            return;
        }
        const ScopedContext context{window.get()};
        if (!context)
        {
            return;
        }
        const GLint left = static_cast<GLint>(std::ceil(clip.xmin));
        const GLint right = static_cast<GLint>(std::floor(clip.xmax));
        const GLint bottom = static_cast<GLint>(std::ceil(clip.ymin));
        const GLint top = static_cast<GLint>(std::floor(clip.ymax));
        if (left > right || bottom > top)
        {
            return;
        }
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, drawingTarget());
        gl.Viewport(0, 0, size.x, size.y);
        gl.Enable(GL_SCISSOR_TEST);
        gl.Scissor(left, bottom, right - left + 1, top - bottom + 1);
        gl.UseProgram(program);
        gl.Uniform2f(extentUniform, static_cast<GLfloat>(size.x), static_cast<GLfloat>(size.y));
        gl.Uniform3f(inkUniform, color.red, color.green, color.blue);
        gl.BindVertexArray(vertexArray);
        gl.BindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
        gl.BufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Gpoint), vertices.data(), GL_STREAM_DRAW);
        gl.DrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
        gl.Disable(GL_SCISSOR_TEST);
    }

    const Gcobundl &colorAt(Gint index) const
    {
        return colors[index < 0 || index >= gks::openGlColorCount ? 1 : index];
    }

    void drawContours(const std::vector<std::vector<Gpoint>> &contours, const Gtran &transform,
        Gfloat scale, bool evenOdd, Gint colorIndex, const Glimit &clip)
    {
        std::vector<Gpoint> vertices;
        if (gks::tessellateContours(contours, evenOdd, [&](const std::vector<Gpoint> &triangle) {
            for (const Gpoint &point : triangle)
            {
                vertices.push_back(gks::mapWorkstationPoint(point, transform, scale));
            }
        }) == GERROR_NONE)
        {
            drawTriangles(vertices, colorAt(colorIndex), clip);
        }
    }

    void drawPattern(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        const Glimit &clip)
    {
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(transform,
            area.clip ? &*area.clip : nullptr, scale, size.x, size.y);
        std::array<std::vector<Gpoint>, gks::openGlColorCount> runs;
        gks::drawAffinePattern(area, *area.indexedPattern, transform, scale, size.y - 1, bounds,
            [&](int x, int row, int count, Gint color) {
                const Gfloat left = x - 0.5f;
                const Gfloat right = left + count;
                const Gfloat y = size.y - 1 - row;
                std::vector<Gpoint> &vertices = runs[color < 0 || color >= gks::openGlColorCount ? 1 : color];
                appendQuad(vertices, {left, y - 0.5f}, {right, y - 0.5f},
                    {right, y + 0.5f}, {left, y + 0.5f});
            });
        for (std::size_t color = 0; color < runs.size(); ++color)
        {
            drawTriangles(runs[color], colors[color], clip);
        }
    }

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
    GLuint program = 0;
    GLuint vertexArray = 0;
    GLuint vertexBuffer = 0;
    GLint extentUniform = -1;
    GLint inkUniform = -1;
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
