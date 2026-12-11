#include <gks/opengl_workstation.h>
#include <gks/contour_fill.h>
#include <gks/gdp.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/raster_pattern.h>
#include <gks/outline_path.h>
#include <gks/request_input.h>
#include <gks/stroke_text.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GL/glcorearb.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <limits>
#include <string_view>
#include <unordered_map>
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
    F(PFNGLVIEWPORTPROC, Viewport) \
    F(PFNGLGENTEXTURESPROC, GenTextures) \
    F(PFNGLDELETETEXTURESPROC, DeleteTextures) \
    F(PFNGLBINDTEXTUREPROC, BindTexture) \
    F(PFNGLTEXPARAMETERIPROC, TexParameteri) \
    F(PFNGLTEXIMAGE1DPROC, TexImage1D) \
    F(PFNGLTEXIMAGE2DPROC, TexImage2D) \
    F(PFNGLACTIVETEXTUREPROC, ActiveTexture) \
    F(PFNGLPIXELSTOREIPROC, PixelStorei) \
    F(PFNGLUNIFORM1IPROC, Uniform1i) \
    F(PFNGLUNIFORM2IPROC, Uniform2i)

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

class OpenGlWorkstation : public gks::Workstation, public gks::RequestInput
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
            if (cellProgram)
            {
                gl.DeleteProgram(cellProgram);
                gl.DeleteTextures(static_cast<GLsizei>(cellTextures.size()), cellTextures.data());
            }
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
        if (!resize(framebuffer) || !initializeGeometry() || !initializeCells() || !clear(GALWAYS))
        {
            return false;
        }
        glfwSetWindowUserPointer(window.get(), this);
        bindInputCallbacks();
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
        std::optional<Gpoint> previousNormal;
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            const Gpoint current = gks::mapWorkstationPoint(points[index], transform, scale);
            const double length = distance(previous, current);
            if (std::isfinite(length) && length > 0)
            {
                appendStroke({previous, current}, centerClip, lineType, width, phase, vertices);
                if (lineType == GLN_SOLID)
                {
                    const Gpoint normal = strokeNormal(previous, current, width, length);
                    if (previousNormal && previous.x >= centerClip.xmin && previous.x <= centerClip.xmax
                        && previous.y >= centerClip.ymin && previous.y <= centerClip.ymax)
                    {
                        appendStrokeJoin(previous, *previousNormal, normal, vertices);
                    }
                    previousNormal = normal;
                }
                phase += length;
            }
            else if (!std::isfinite(length))
            {
                previousNormal.reset();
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

    bool drawGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale) || !gks::finiteGdp(curve))
        {
            return false;
        }
        polyline(gks::flattenGdp(curve, scale), transform, stroke.type, stroke.color, stroke.width, clip);
        return true;
    }

    bool fillGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale) || !gks::finiteGdp(curve) ||
            curve.identifier == GGDP_RING || curve.identifier == GGDP_AED_BOUNDARY_FILL)
        {
            return false;
        }
        gks::FillArea polygon = area;
        polygon.points = gks::flattenGdp(curve, scale);
        polygon.curve.reset();
        fillArea(polygon, transform);
        return true;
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

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        struct IndexedCell
        {
            gks::CellPixelRect rectangle;
            std::uint16_t index;
        };
        std::vector<IndexedCell> cells;
        gks::CellPixelRect bounds{size.x, size.y, 0, 0};
        gks::forEachRasterCell(array, transform, size, [&](gks::CellPixelRect cell, Gint index) {
            cells.push_back({cell, static_cast<std::uint16_t>(validIndex(index))});
            bounds = {std::min(bounds.left, cell.left), std::min(bounds.top, cell.top),
                std::max(bounds.right, cell.right), std::max(bounds.bottom, cell.bottom)};
        });
        if (cells.empty())
        {
            return;
        }

        std::vector<std::uint16_t> indices(static_cast<std::size_t>(bounds.width()) * bounds.height(),
            std::numeric_limits<std::uint16_t>::max());
        for (const IndexedCell &cell : cells)
        {
            for (Gint row = cell.rectangle.top; row < cell.rectangle.bottom; ++row)
            {
                const std::size_t offset = static_cast<std::size_t>(bounds.bottom - 1 - row)
                    * bounds.width() + cell.rectangle.left - bounds.left;
                std::fill_n(indices.data() + offset, cell.rectangle.width(), cell.index);
            }
        }
        uploadCells(bounds, indices);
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
            if (display.x == size.x && display.y == size.y)
            {
                drawEchoes();
            }
            glfwSwapBuffers(window.get());
        }
        return gl.GetError() == GL_NO_ERROR;
    }

    bool supportsInteractiveInput() const override { return true; }
    gks::RequestInput *requestInput() override { return this; }

    bool begin(const gks::InputPrompt &prompt) override
    {
        if (glfwWindowShouldClose(window.get()))
        {
            return false;
        }
        request = prompt.function;
        requestEcho = prompt.echo == GECHO;
        previousPointer.reset();
        inputEvents.clear();
        if (requestEcho)
        {
            echoText(prompt.initialText, prompt.initialText.size());
        }
        return true;
    }

    gks::InputEvent read() override
    {
        while (inputEvents.empty() && !glfwWindowShouldClose(window.get()))
        {
            glfwWaitEvents();
        }
        return readQueuedInput();
    }

    gks::InputEvent poll() override
    {
        glfwPollEvents();
        return readQueuedInput();
    }

    GError changeMode(GFunction function, [[maybe_unused]] Gint device,
        Gimode mode, Gesw echo) override
    {
        const int index = function - GFN_SET_LOCATOR_MODE;
        if (index < 0 || index >= static_cast<int>(subscriptions.size()))
        {
            return GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE;
        }
        const unsigned bit = 1u << index;
        if (mode != subscriptions[index].mode)
        {
            // Keep portions of shared input events addressed to other devices.
            for (gks::InputEvent &event : inputEvents)
            {
                event.targets &= ~bit;
            }
            inputEvents.erase(std::remove_if(inputEvents.begin(), inputEvents.end(),
                [](const gks::InputEvent &event) { return !event.targets && !event.target; }),
                inputEvents.end());
        }
        subscriptions[index] = {mode, echo};
        if (mode == GREQUEST || echo == GNOECHO)
        {
            setEcho(gks::inputRequests[index], std::nullopt);
            if (!request && !echoedKeyboardDevice())
            {
                glfwSetWindowTitle(window.get(), "GKS OpenGL");
            }
        }
        return GERROR_NONE;
    }

    void stopContinuousInput() override
    {
        subscriptions = {};
        bool changed = false;
        for (GFunction function : gks::inputRequests)
        {
            changed = echoFrames.set(function, std::nullopt) || changed;
        }
        if (!request)
        {
            inputEvents.clear();
            glfwSetWindowTitle(window.get(), "GKS OpenGL");
        }
        if (changed)
        {
            present();
        }
    }

    void end() override
    {
        if (request)
        {
            const GFunction function = *request;
            request.reset();
            inputEvents.clear();
            setEcho(function, std::nullopt);
        }
        requestEcho = false;
        glfwSetWindowTitle(window.get(), "GKS OpenGL");
    }

    void setEcho(GFunction function, std::optional<gks::InputEcho> echo) override
    {
        if (echoFrames.set(function, std::move(echo)))
        {
            present();
        }
    }

    void echoText(std::string_view text, std::size_t cursor) override
    {
        const std::optional<GFunction> function = request ? request : echoedKeyboardDevice();
        if (!function || (request && !requestEcho))
        {
            return;
        }
        const char *label = "GKS OpenGL";
        switch (*function)
        {
        case GFN_REQUEST_STRING: label = "String"; break;
        case GFN_REQUEST_CHOICE: label = "Choice"; break;
        case GFN_REQUEST_VALUATOR: label = "Value"; break;
        case GFN_REQUEST_LOCATOR: label = "Locator"; break;
        case GFN_REQUEST_STROKE: label = "Stroke"; break;
        case GFN_REQUEST_PICK: label = "Pick"; break;
        default: break;
        }
        std::string title = label;
        if (!text.empty() || *function == GFN_REQUEST_STRING)
        {
            const std::size_t position = std::min(cursor, text.size());
            title += "  ";
            title.append(text.substr(0, position)).push_back('|');
            title.append(text.substr(position));
        }
        glfwSetWindowTitle(window.get(), title.c_str());
    }

    bool supportsPixelReadback() const override { return true; }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return format == GPIXEL_RGB;
    }

    bool readDevicePixels(const Gpixelread &request, Gint *pixels) override
    {
        return request.format == GPIXEL_RGB &&
            readBacking(request.upperLeft, request.dimensions, pixels, request.dimensions.x, true);
    }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *pixels, std::size_t stride) const override
    {
        return readBacking(upperLeft, dimensions, pixels, stride, false);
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

    static Gpoint strokeNormal(Gpoint a, Gpoint b, Gfloat width, double length)
    {
        const double scale = width / (2 * length);
        return {static_cast<Gfloat>((static_cast<double>(b.y) - a.y) * scale),
            static_cast<Gfloat>((static_cast<double>(a.x) - b.x) * scale)};
    }

    static void appendStrokeJoin(Gpoint center, Gpoint a, Gpoint b, std::vector<Gpoint> &vertices)
    {
        vertices.insert(vertices.end(), {center, {center.x + a.x, center.y + a.y},
            {center.x + b.x, center.y + b.y}, center, {center.x - a.x, center.y - a.y},
            {center.x - b.x, center.y - b.y}});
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
                    const Gpoint offset = strokeNormal(a, b, width, length);
                    appendQuad(vertices, {a.x + offset.x, a.y + offset.y}, {b.x + offset.x, b.y + offset.y},
                        {b.x - offset.x, b.y - offset.y}, {a.x - offset.x, a.y - offset.y});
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

    GLuint linkProgram(const char *fragmentSource)
    {
        const GLuint vertex = compileShader(GL_VERTEX_SHADER, R"GLSL(#version 330 core
layout(location = 0) in vec2 position;
uniform vec2 extent;
void main()
{
    gl_Position = vec4(2.0 * (position + vec2(0.5)) / extent - 1.0, 0.0, 1.0);
}
)GLSL");
        const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
        const GLuint linkedProgram = vertex && fragment ? gl.CreateProgram() : 0;
        if (linkedProgram)
        {
            gl.AttachShader(linkedProgram, vertex);
            gl.AttachShader(linkedProgram, fragment);
            gl.LinkProgram(linkedProgram);
        }
        if (vertex)
        {
            gl.DeleteShader(vertex);
        }
        if (fragment)
        {
            gl.DeleteShader(fragment);
        }
        if (!linkedProgram)
        {
            return 0;
        }
        GLint linked = GL_FALSE;
        gl.GetProgramiv(linkedProgram, GL_LINK_STATUS, &linked);
        if (!linked)
        {
            gl.DeleteProgram(linkedProgram);
            return 0;
        }
        return linkedProgram;
    }

    bool initializeGeometry()
    {
        program = linkProgram(R"GLSL(#version 330 core
out vec4 color;
uniform vec3 ink;
void main()
{
    color = vec4(ink, 1.0);
}
)GLSL");
        if (!program)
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

    bool beginTriangles(std::size_t count, const Glimit &clip, GLuint shader, GLint extent)
    {
        if (count == 0 || count > std::numeric_limits<GLsizei>::max() ||
            !(clip.xmin <= clip.xmax && clip.ymin <= clip.ymax))
        {
            return false;
        }
        const GLint left = static_cast<GLint>(std::ceil(clip.xmin));
        const GLint right = static_cast<GLint>(std::floor(clip.xmax));
        const GLint bottom = static_cast<GLint>(std::ceil(clip.ymin));
        const GLint top = static_cast<GLint>(std::floor(clip.ymax));
        if (left > right || bottom > top)
        {
            return false;
        }
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, paintingEcho ? 0 : drawingTarget());
        gl.Viewport(0, 0, size.x, size.y);
        gl.Enable(GL_SCISSOR_TEST);
        gl.Scissor(left, bottom, right - left + 1, top - bottom + 1);
        gl.UseProgram(shader);
        gl.Uniform2f(extent, static_cast<GLfloat>(size.x), static_cast<GLfloat>(size.y));
        gl.BindVertexArray(vertexArray);
        gl.BindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
        return true;
    }

    void submitTriangles(const std::vector<Gpoint> &vertices)
    {
        gl.BufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Gpoint), vertices.data(), GL_STREAM_DRAW);
        gl.DrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
        gl.Disable(GL_SCISSOR_TEST);
    }

    void drawTriangles(const std::vector<Gpoint> &vertices, const Gcobundl &color, const Glimit &clip)
    {
        const ScopedContext context{window.get()};
        if (context && beginTriangles(vertices.size(), clip, program, extentUniform))
        {
            gl.Uniform3f(inkUniform, color.red, color.green, color.blue);
            submitTriangles(vertices);
        }
    }

    static Gint validIndex(Gint index)
    {
        return index < 0 || index >= gks::openGlColorCount ? 1 : index;
    }

    const Gcobundl &colorAt(Gint index) const { return colors[validIndex(index)]; }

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

    bool initializeCells()
    {
        cellProgram = linkProgram(R"GLSL(#version 330 core
out vec4 color;
uniform usampler2D indexedCells;
uniform sampler1D colors;
uniform ivec2 origin;
void main()
{
    uint index = texelFetch(indexedCells, ivec2(gl_FragCoord.xy) - origin, 0).r;
    if (index >= 256u)
        discard;
    color = vec4(texelFetch(colors, int(index), 0).rgb, 1.0);
}
)GLSL");
        if (!cellProgram)
        {
            return false;
        }

        gl.GenTextures(static_cast<GLsizei>(cellTextures.size()), cellTextures.data());
        gl.UseProgram(cellProgram);
        gl.Uniform1i(gl.GetUniformLocation(cellProgram, "indexedCells"), 0);
        gl.Uniform1i(gl.GetUniformLocation(cellProgram, "colors"), 1);
        cellOrigin = gl.GetUniformLocation(cellProgram, "origin");
        cellExtent = gl.GetUniformLocation(cellProgram, "extent");
        configureCellTexture(GL_TEXTURE0, GL_TEXTURE_2D, cellTextures[0]);
        configureCellTexture(GL_TEXTURE1, GL_TEXTURE_1D, cellTextures[1]);
        return gl.GetError() == GL_NO_ERROR;
    }

    void configureCellTexture(GLenum unit, GLenum target, GLuint texture)
    {
        gl.ActiveTexture(unit);
        gl.BindTexture(target, texture);
        gl.TexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.TexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    void uploadCells(const gks::CellPixelRect &bounds, const std::vector<std::uint16_t> &indices)
    {
        const Gint bottom = size.y - bounds.bottom;
        const Gint top = size.y - bounds.top - 1;
        const Glimit clip{static_cast<Gfloat>(bounds.left), bounds.right - 1.0f,
            static_cast<Gfloat>(bottom), static_cast<Gfloat>(top)};
        std::vector<Gpoint> quad;
        appendQuad(quad, {clip.xmin - 0.5f, clip.ymin - 0.5f}, {clip.xmax + 0.5f, clip.ymin - 0.5f},
            {clip.xmax + 0.5f, clip.ymax + 0.5f}, {clip.xmin - 0.5f, clip.ymax + 0.5f});
        const ScopedContext context{window.get()};
        if (!context || !beginTriangles(quad.size(), clip, cellProgram, cellExtent))
        {
            return;
        }

        gl.ActiveTexture(GL_TEXTURE0);
        gl.BindTexture(GL_TEXTURE_2D, cellTextures[0]);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, bounds.width(), bounds.height(),
            0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, indices.data());
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);

        static_assert(sizeof(Gcobundl) == 3 * sizeof(GLfloat), "Packed RGB palette required");
        gl.ActiveTexture(GL_TEXTURE1);
        gl.BindTexture(GL_TEXTURE_1D, cellTextures[1]);
        gl.TexImage1D(GL_TEXTURE_1D, 0, GL_RGB8, static_cast<GLsizei>(colors.size()),
            0, GL_RGB, GL_FLOAT, colors.data());
        gl.Uniform2i(cellOrigin, bounds.left, bottom);
        submitTriangles(quad);
    }

    static OpenGlWorkstation &fromWindow(GLFWwindow *window)
    {
        return *static_cast<OpenGlWorkstation *>(glfwGetWindowUserPointer(window));
    }

    void bindInputCallbacks()
    {
        glfwSetCursorPosCallback(window.get(), [](GLFWwindow *source, double x, double y) {
            fromWindow(source).pointerMoved(x, y);
        });
        glfwSetMouseButtonCallback(window.get(), [](GLFWwindow *source, int button, int action, int modifiers) {
            if (action == GLFW_PRESS)
            {
                fromWindow(source).pointerButton(button, modifiers);
            }
        });
        glfwSetKeyCallback(window.get(), [](GLFWwindow *source, int key, [[maybe_unused]] int scanCode, int action, int modifiers) {
            if (action == GLFW_PRESS || action == GLFW_REPEAT)
            {
                fromWindow(source).keyPressed(key, modifiers);
            }
        });
        glfwSetCharCallback(window.get(), [](GLFWwindow *source, unsigned int codepoint) {
            gks::InputEvent event{gks::InputEventKind::Key, {}};
            if (codepoint < 128)
            {
                event.key = static_cast<Gchar>(codepoint);
            }
            else
            {
                event.unicode = codepoint;
            }
            fromWindow(source).queueInput(event);
        });
    }

    void pointerMoved(double x, double y)
    {
        int width = 0;
        int height = 0;
        glfwGetWindowSize(window.get(), &width, &height);
        if (width > 0 && height > 0)
        {
            previousPointer = Gpoint{static_cast<Gfloat>(x * size.x / width),
                static_cast<Gfloat>(size.y - 1 - y * size.y / height)};
            queueInput({gks::InputEventKind::Position, *previousPointer});
        }
    }

    void pointerButton(int button, int modifiers)
    {
        using gks::InputEventKind;
        if (button == GLFW_MOUSE_BUTTON_LEFT)
        {
            if (!previousPointer)
            {
                double x = 0;
                double y = 0;
                glfwGetCursorPos(window.get(), &x, &y);
                pointerMoved(x, y);
            }
            queueInput({InputEventKind::Trigger, {}}, true);
        }
        else if (button == GLFW_MOUSE_BUTTON_RIGHT || (modifiers & GLFW_MOD_CONTROL))
        {
            queueInput({InputEventKind::Break, {}});
        }
    }

    void keyPressed(int key, int modifiers)
    {
        using gks::InputEventKind;
        if (key == GLFW_KEY_C && (modifiers & GLFW_MOD_CONTROL))
        {
            queueInput({InputEventKind::Break, {}});
            return;
        }
        switch (key)
        {
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER: queueInput({InputEventKind::Trigger, {}}); break;
        case GLFW_KEY_ESCAPE: queueInput({InputEventKind::Break, {}}); break;
        case GLFW_KEY_BACKSPACE: queueInput({InputEventKind::Key, {}, '\b'}); break;
        case GLFW_KEY_LEFT: queueInput({InputEventKind::CursorLeft, {}}); break;
        case GLFW_KEY_RIGHT: queueInput({InputEventKind::CursorRight, {}}); break;
        default: break;
        }
    }

    struct Subscription
    {
        Gimode mode = GREQUEST;
        Gesw echo = GNOECHO;
    };

    static bool keyboardDevice(GFunction function)
    {
        return function == GFN_REQUEST_VALUATOR || function == GFN_REQUEST_CHOICE
            || function == GFN_REQUEST_STRING;
    }

    std::optional<GFunction> echoedKeyboardDevice() const
    {
        for (std::size_t index = 0; index < subscriptions.size(); ++index)
        {
            if (subscriptions[index].mode != GREQUEST && subscriptions[index].echo == GECHO
                && keyboardDevice(gks::inputRequests[index]))
            {
                return gks::inputRequests[index];
            }
        }
        return std::nullopt;
    }

    void queueInput(gks::InputEvent event, bool pointerTrigger = false)
    {
        using gks::InputEventKind;
        if (request)
        {
            event.target = request;
            inputEvents.push_back(event);
            return;
        }
        for (std::size_t index = 0; index < subscriptions.size(); ++index)
        {
            const GFunction function = gks::inputRequests[index];
            if (subscriptions[index].mode == GREQUEST ||
                ((pointerTrigger || event.kind == InputEventKind::Position) && function == GFN_REQUEST_STRING) ||
                (event.kind == InputEventKind::Key && !keyboardDevice(function) &&
                    (function != GFN_REQUEST_STROKE || event.key != '\b')))
            {
                continue;
            }
            event.targets |= 1u << index;
        }
        if (event.targets)
        {
            inputEvents.push_back(event);
        }
    }

    gks::InputEvent readQueuedInput()
    {
        using gks::InputEventKind;
        if (glfwWindowShouldClose(window.get()))
        {
            return {InputEventKind::Closed, {}};
        }
        if (inputEvents.empty())
        {
            return {InputEventKind::Idle, {}};
        }
        const gks::InputEvent event = inputEvents.front();
        inputEvents.pop_front();
        return event;
    }

    void drawEchoes()
    {
        paintingEcho = true;
        const Glimit viewport{0, size.x - 1.0f, 0, size.y - 1.0f};
        const Gtran projection{viewport, viewport};
        for (const std::optional<gks::InputEcho> &frame : echoFrames.values())
        {
            if (frame)
            {
                drawEchoFrame(*frame, projection);
            }
        }
        paintingEcho = false;
    }

    void drawEchoFrame(const gks::InputEcho &frame, const Gtran &projection)
    {
        for (const gks::EchoPath &path : frame.paths)
        {
            if (path.filled)
            {
                fillArea({path.points, frame.area, GSOLID, 1, path.line.color}, projection);
            }
            else
            {
                polyline(path.points, projection, path.line.type, path.line.color, path.line.width, &frame.area);
            }
        }
        for (const gks::EchoRectangle &rectangle : frame.rectangles)
        {
            const Gpoint upper = rectangle.rectangle.ul;
            const Gpoint lower = rectangle.rectangle.lr;
            gks::FillArea area{{upper, {lower.x, upper.y}, lower, {upper.x, lower.y}},
                frame.area, rectangle.fill.interior, rectangle.fill.style, rectangle.fill.color};
            area.indexedPattern = rectangle.pattern;
            if (area.indexedPattern)
            {
                area.patternWidth = {static_cast<Gfloat>(area.indexedPattern->dimensions.x_dim), 0};
                area.patternHeight = {0, static_cast<Gfloat>(area.indexedPattern->dimensions.y_dim)};
            }
            fillArea(area, projection);
        }
        for (const gks::EchoLabel &label : frame.labels)
        {
            const gks::Text text{label.anchor, {7, 0}, {0, 11}, label.text, frame.area,
                {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STROKE}, 1, 1, 0};
            drawText(text, projection);
        }
    }

    Gint nearestIndex(unsigned char red, unsigned char green, unsigned char blue) const
    {
        Gfloat bestDistance = std::numeric_limits<Gfloat>::max();
        Gint result = 0;
        for (Gint index = 0; index < gks::openGlColorCount; ++index)
        {
            const Gcobundl &color = colors[index];
            const Gfloat dr = red / 255.0f - color.red;
            const Gfloat dg = green / 255.0f - color.green;
            const Gfloat db = blue / 255.0f - color.blue;
            const Gfloat distance = dr * dr + dg * dg + db * db;
            if (distance < bestDistance)
            {
                bestDistance = distance;
                result = index;
            }
        }
        return result;
    }

    bool readBacking(Gipoint upperLeft, Gipoint dimensions, Gint *output, std::size_t stride,
        bool packedRgb) const
    {
        if (!output || upperLeft.x < 0 || upperLeft.x >= size.x || upperLeft.y >= size.y ||
            dimensions.x <= 0 || dimensions.y <= 0 || dimensions.x > size.x - upperLeft.x ||
            upperLeft.y < dimensions.y - 1 || stride < static_cast<std::size_t>(dimensions.x))
        {
            return false;
        }
        const ScopedContext context{window.get()};
        if (!context)
        {
            return false;
        }

        resolve();
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, resolved.framebuffer);
        using Sample = std::array<unsigned char, 4>;
        std::vector<Sample> pixels(static_cast<std::size_t>(dimensions.x) * dimensions.y);
        gl.ReadPixels(upperLeft.x, upperLeft.y - dimensions.y + 1, dimensions.x, dimensions.y,
            GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        if (gl.GetError() != GL_NO_ERROR)
        {
            return false;
        }

        std::unordered_map<Gint, Gint> indices;
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            const Sample *line = pixels.data() +
                static_cast<std::size_t>(dimensions.y - 1 - row) * dimensions.x;
            for (Gint column = 0; column < dimensions.x; ++column)
            {
                const Sample &sample = line[column];
                const Gint rgb = sample[0] << 16 | sample[1] << 8 | sample[2];
                if (packedRgb)
                {
                    output[row * stride + column] = rgb;
                }
                else
                {
                    std::pair<std::unordered_map<Gint, Gint>::iterator, bool> index = indices.try_emplace(rgb, 0);
                    if (index.second)
                    {
                        index.first->second = nearestIndex(sample[0], sample[1], sample[2]);
                    }
                    output[row * stride + column] = index.first->second;
                }
            }
        }
        return true;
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
    gks::InputEchoes echoFrames;
    std::optional<GFunction> request;
    std::optional<Gpoint> previousPointer;
    std::deque<gks::InputEvent> inputEvents;
    std::array<Subscription, gks::inputRequests.size()> subscriptions{};
    bool requestEcho = false;
    bool paintingEcho = false;
    OpenGlFunctions gl;
    GLuint program = 0;
    GLuint cellProgram = 0;
    std::array<GLuint, 2> cellTextures{};
    GLint cellOrigin = -1;
    GLint cellExtent = -1;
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
