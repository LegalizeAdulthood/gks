#include <gks/character_terminal.h>
#include <gks/hardcopy.h>
#include <gks/terminal_control.h>
#include <gks/polyline.h>
#include <gks/raster_pattern.h>
#include <gks/segment_motion.h>
#include <gks/stroke_text.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace
{
class StreamByteSink : public gks::TerminalByteSink
{
public:
    explicit StreamByteSink(const Gconn *connection)
        : stream(std::fopen(connection, "wb"), std::fclose)
    {
        // Counts must describe bytes accepted by the stream, not buffered data.
        if (stream && std::setvbuf(stream.get(), nullptr, _IONBF, 0) != 0)
        {
            stream.reset();
        }
    }

    bool isOpen() const
    {
        return stream != nullptr;
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        std::clearerr(stream.get());
        const std::size_t written = std::fwrite(bytes.data(), 1, bytes.size(), stream.get());
        return {written, std::ferror(stream.get()) != 0};
    }

private:
    std::unique_ptr<std::FILE, decltype(&std::fclose)> stream;
};

using gks::TerminalReadResult;
using gks::TerminalReadStatus;
constexpr int inputPollMilliseconds = 100;

template<typename Read>
TerminalReadResult waitForTerminalInput(int timeoutMilliseconds, const Read &read)
{
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
    const TerminalReadResult result = read(timeoutMilliseconds);
    if (result.status == TerminalReadStatus::Timeout && std::chrono::steady_clock::now() < deadline)
    {
        // An interrupted poll or an immediate device read can return early.
        std::this_thread::sleep_until(deadline);
        return read(0);
    }
    return result;
}

#ifdef _WIN32
class DuplexByteStream : public gks::TerminalByteSink
{
public:
    explicit DuplexByteStream(const char *path)
        : handle(CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
            OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr))
    {
    }

    ~DuplexByteStream() override
    {
        if (isOpen())
        {
            CloseHandle(handle);
        }
    }

    bool isOpen() const { return handle != INVALID_HANDLE_VALUE; }
    bool supportsRead() const override { return true; }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        OVERLAPPED operation{};
        operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        const std::unique_ptr<void, decltype(&CloseHandle)> event(operation.hEvent, CloseHandle);
        if (!event)
        {
            return {0, true};
        }
        DWORD written = 0;
        const DWORD count = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), MAXDWORD));
        const bool success = WriteFile(handle, bytes.data(), count, &written, &operation)
            || (GetLastError() == ERROR_IO_PENDING
                && GetOverlappedResult(handle, &operation, &written, TRUE));
        return {written, !success};
    }

    TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return timedRead(bytes, capacity, inputPollMilliseconds);
    }

    TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return timedRead(bytes, capacity, 0);
    }

    TerminalReadResult readSomeFor(char *bytes, std::size_t capacity,
        int timeoutMilliseconds) override
    {
        return waitForTerminalInput(timeoutMilliseconds,
            [&](int timeout) { return timedRead(bytes, capacity, timeout); });
    }

private:
    TerminalReadResult timedRead(char *bytes, std::size_t capacity, int timeout)
    {
        OVERLAPPED operation{};
        operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        const std::unique_ptr<void, decltype(&CloseHandle)> event(operation.hEvent, CloseHandle);
        if (!event)
        {
            return {TerminalReadStatus::Failed, 0};
        }
        DWORD received = 0;
        const DWORD count = static_cast<DWORD>(std::min<std::size_t>(capacity, MAXDWORD));
        if (ReadFile(handle, bytes, count, &received, &operation))
        {
            return complete(received);
        }
        const DWORD error = GetLastError();
        if (error != ERROR_IO_PENDING)
        {
            return readError(error);
        }
        const DWORD wait = WaitForSingleObject(event.get(), static_cast<DWORD>(timeout));
        if (wait != WAIT_OBJECT_0)
        {
            CancelIoEx(handle, &operation);
        }
        if (GetOverlappedResult(handle, &operation, &received, TRUE))
        {
            return complete(received);
        }
        const DWORD completionError = GetLastError();
        if (completionError == ERROR_OPERATION_ABORTED && wait == WAIT_TIMEOUT)
        {
            return {TerminalReadStatus::Timeout, 0};
        }
        return readError(completionError);
    }

private:
    static TerminalReadResult complete(DWORD count)
    {
        return {count ? TerminalReadStatus::Data : TerminalReadStatus::Timeout, count};
    }

    static TerminalReadResult readError(DWORD error)
    {
        return {error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED
            || error == ERROR_DEVICE_NOT_CONNECTED ? TerminalReadStatus::Closed
            : TerminalReadStatus::Failed, 0};
    }

    HANDLE handle;
};
#else
class DuplexByteStream : public gks::TerminalByteSink
{
public:
    explicit DuplexByteStream(const char *path) : descriptor(::open(path, O_RDWR | O_NOCTTY)) {}

    ~DuplexByteStream() override
    {
        if (isOpen())
        {
            ::close(descriptor);
        }
    }

    bool isOpen() const { return descriptor >= 0; }
    bool supportsRead() const override { return true; }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        ssize_t count = 0;
        do
        {
            count = ::write(descriptor, bytes.data(), bytes.size());
        } while (count < 0 && errno == EINTR);
        return {count < 0 ? 0 : static_cast<std::size_t>(count), count < 0};
    }

    TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return timedRead(bytes, capacity, inputPollMilliseconds);
    }

    TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return timedRead(bytes, capacity, 0);
    }

    TerminalReadResult readSomeFor(char *bytes, std::size_t capacity,
        int timeoutMilliseconds) override
    {
        return waitForTerminalInput(timeoutMilliseconds,
            [&](int timeout) { return timedRead(bytes, capacity, timeout); });
    }

private:
    TerminalReadResult timedRead(char *bytes, std::size_t capacity, int timeout)
    {
        pollfd source{descriptor, POLLIN, 0};
        const int ready = ::poll(&source, 1, timeout);
        if (ready == 0 || (ready < 0 && errno == EINTR))
        {
            return {TerminalReadStatus::Timeout, 0};
        }
        if (ready < 0 || (source.revents & (POLLERR | POLLNVAL)))
        {
            return {TerminalReadStatus::Failed, 0};
        }
        if ((source.revents & POLLIN) == 0)
        {
            return {TerminalReadStatus::Closed, 0};
        }
        const ssize_t count = ::read(descriptor, bytes, capacity);
        if (count > 0)
        {
            return {TerminalReadStatus::Data, static_cast<std::size_t>(count)};
        }
        if (count < 0 && (errno == EINTR || errno == EAGAIN))
        {
            return {TerminalReadStatus::Timeout, 0};
        }
        return {count < 0 ? TerminalReadStatus::Failed : TerminalReadStatus::Closed, 0};
    }

private:
    int descriptor;
};
#endif

bool containsExtent(const Glimit &limit, const Gpoint &center, Gfloat radius)
{
    return center.x - radius >= limit.xmin && center.x + radius <= limit.xmax
        && center.y - radius >= limit.ymin && center.y + radius <= limit.ymax;
}

bool containsContour(const std::vector<Gpoint> &points, const Glimit &window, const Glimit *clip)
{
    return points.size() >= 3 && std::all_of(points.begin(), points.end(),
        [&](const Gpoint &point)
        {
            return containsExtent(window, point, 0.0f)
                && (!clip || containsExtent(*clip, point, 0.0f));
        });
}

void forEachFillVector(const gks::FillArea &area, const Gtran &transform, Gflinter interior,
    Gint color, const gks::PolylineVisitor &draw)
{
    const Glimit *clip = area.clip ? &*area.clip : nullptr;
    if (area.colorIndex == color && interior == GSOLID)
    {
        gks::forEachFillSpan(area.points, transform, clip, draw);
    }
    else if (area.colorIndex == color && interior == GHATCH)
    {
        gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex, draw);
    }
    else
    {
        // GLI outlines patterns and fills requested in unsupported colors.
        std::vector<Gpoint> outline = area.points;
        outline.push_back(outline.front());
        draw(outline);
    }
}

void drawClippedVectors(const std::vector<Gpoint> &points, const Glimit *clip,
    const Gtran &transform, const gks::PolylineVisitor &encode)
{
    if (clip)
    {
        gks::forEachClippedPolyline(points, *clip, [&](const std::vector<Gpoint> &path)
        {
            gks::forEachDevicePolyline(path, transform, encode);
        });
    }
    else
    {
        gks::forEachDevicePolyline(points, transform, encode);
    }
}

class MotionProbe : public gks::Workstation
{
public:
    explicit MotionProbe(const gks::SegmentMotionDevice &device) : device(device) {}

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip) override
    {
        if (lineType != GLN_SOLID || !(width > 0.0f && width < 1.5f))
        {
            valid = false;
            return;
        }
        drawClippedVectors(points, clip, transform, [&](const std::vector<Gpoint> &mapped)
        {
            std::vector<Gpoint> addresses;
            addresses.reserve(mapped.size());
            for (const Gpoint &point : mapped)
            {
                const std::optional<Gpoint> address = device.motionAddress(point);
                if (!address)
                {
                    valid = false;
                    return;
                }
                addresses.push_back(*address);
            }
            if (addresses.empty() || std::all_of(addresses.begin(), addresses.end(),
                    [&](const Gpoint &point) {
                        return point.x == addresses.front().x && point.y == addresses.front().y;
                    }))
            {
                valid = false;
                return;
            }
            const std::optional<Glimit> footprint = gks::motionStrokeFootprint(
                addresses, device.motionPadding());
            if (!footprint)
            {
                valid = false;
                return;
            }
            include(addresses.front(), addresses.back(), *footprint, color);
        });
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint color, Gfloat deviceRadius) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat radius = type == GMK_DOT ? 0.0f : deviceRadius;
        if (!containsExtent(transform.w, center, radius / scale)
            || (clip && !containsExtent(*clip, center, radius / scale)))
        {
            return false;
        }

        const gks::MotionMarker marker = device.motionMarker(type);
        if (marker == gks::MotionMarker::Strokes)
        {
            return false;
        }
        if (marker == gks::MotionMarker::Unknown)
        {
            valid = false;
            return true;
        }
        const Gpoint mapped = gks::mapWorkstationPoint(center, transform, scale);
        const std::array<Gpoint, 2> endpoints = marker == gks::MotionMarker::Dot
            ? device.motionDot(mapped) : std::array<Gpoint, 2>{mapped, mapped};
        const std::optional<Gpoint> first = device.motionAddress(endpoints.front());
        const std::optional<Gpoint> last = device.motionAddress(endpoints.back());
        if (!first || !last)
        {
            valid = false;
            return true;
        }
        const std::optional<Glimit> footprint = marker == gks::MotionMarker::Dot
            ? gks::motionStrokeFootprint({*first, *last}, device.motionPadding())
            : gks::motionMarkerFootprint(*first, radius, device.motionPadding());
        if (!footprint)
        {
            valid = false;
            return true;
        }
        include(*first, *last, *footprint, color);
        return true;
    }

    std::optional<gks::MotionPath> result() const { return valid ? path : std::nullopt; }

private:
    void include(const Gpoint &first, const Gpoint &last, const Glimit &bounds, Gint color)
    {
        const std::optional<Gint> pen = device.motionPen(color);
        if (!pen || (path && path->pen != *pen))
        {
            valid = false;
            return;
        }
        if (!path)
        {
            path = gks::MotionPath{first, last, bounds, *pen};
            return;
        }
        // Positioning between separate ink strokes still deflects the
        // beam on a storage display, even when it leaves no mark.
        path->nonDrawingTravel += device.repositionDistance(path->last, first);
        path->last = last;
        Glimit &ink = path->footprint;
        ink = {std::min(ink.xmin, bounds.xmin), std::max(ink.xmax, bounds.xmax),
            std::min(ink.ymin, bounds.ymin), std::max(ink.ymax, bounds.ymax)};
    }

    const gks::SegmentMotionDevice &device;
    std::optional<gks::MotionPath> path;
    bool valid = true;
};

class CharacterTerminal : public gks::Workstation, public gks::RequestInput,
    public gks::PhysicalHardcopy
{
public:
    CharacterTerminal(std::unique_ptr<gks::TerminalByteSink> sink,
        std::unique_ptr<gks::TerminalProtocol> protocol, std::optional<Gipoint> raster)
        : sink(std::move(sink)), protocol(std::move(protocol)), raster(raster),
          nativePolyline(dynamic_cast<gks::TerminalNativePolyline *>(this->protocol.get()))
    {
    }

    gks::TerminalProtocol &terminalProtocol() { return *protocol; }

    GError setDisplayView(const Gdisplayview &view)
    {
        gks::TerminalDisplayView *native = dynamic_cast<gks::TerminalDisplayView *>(protocol.get());
        if (!native)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        return writeControl([&](std::string &output) { return native->setDisplayView(view, output); });
    }

    GError writeControl(const std::function<GError(std::string &output)> &control)
    {
        const std::size_t before = pending.size();
        prepareOutput();
        const GError error = control(pending);
        if (error != GERROR_NONE)
        {
            return error;
        }
        return before == pending.size() || update()
            ? GERROR_NONE : GERROR_IO_ERROR_WHILE_WRITING_WS;
    }

    GError exchangeControl(
        const std::function<GError(gks::TerminalByteSink &sink, std::string &queuedInput)> &exchange)
    {
        if (inputActive || !sink->supportsRead())
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const GError status = exchange(*sink, deferredInput);
        if (status == GERROR_IO_ERROR_WHILE_WRITING_WS)
        {
            needsRecovery = true;
        }
        return status;
    }

    bool open(gks::TerminalOpenMode mode)
    {
        if (mode == gks::TerminalOpenMode::PreservePicture)
        {
            if (!protocol->openPreserving(pending))
            {
                return false;
            }
            hasDrawing = true;
        }
        else
        {
            protocol->open(pending);
        }
        return update();
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        if (!needsRecovery && widthScale < 1.5f && nativePolyline
            && nativePolyline->tryNativePolyline(points, transform, lineType, colorIndex, clip, pending))
        {
            hasDrawing = true;
            return;
        }
        if (widthScale >= 1.5f && protocol->usesSoftwareLineWidths())
        {
            prepareOutput();
            const std::size_t previousSize = pending.size();
            if (protocol->strokePolyline(points, transform, lineType, colorIndex, widthScale,
                    clip, pending))
            {
                hasDrawing = hasDrawing || pending.size() > previousSize;
                return;
            }
        }
        drawClippedVectors(points, clip, transform,
            [&](const std::vector<Gpoint> &devicePoints)
            {
                prepareOutput();
                protocol->polyline(devicePoints, lineType, colorIndex, pending, widthScale);
                hasDrawing = true;
            });
    }

    bool schedulesSegmentMotion() const override
    {
        const gks::SegmentMotionDevice *device =
            dynamic_cast<const gks::SegmentMotionDevice *>(protocol.get());
        return device && !inputActive && !needsRecovery && device->motionAvailable();
    }

    void drawSegmentMotion(const std::vector<gks::SegmentMotionDraw> &draws) override
    {
        if (draws.size() < 4 || !schedulesSegmentMotion())
        {
            Workstation::drawSegmentMotion(draws);
            return;
        }
        const gks::SegmentMotionDevice &device =
            dynamic_cast<const gks::SegmentMotionDevice &>(*protocol);
        std::vector<gks::MotionPath> run;
        run.reserve(std::min(motionBatchSize, draws.size()));
        std::size_t start = 0;
        for (std::size_t index = 0; index < draws.size(); ++index)
        {
            MotionProbe probe(device);
            draws[index](probe);
            const std::optional<gks::MotionPath> path = probe.result();
            if (!path || run.size() == motionBatchSize)
            {
                drawMotionRun(draws, start, run, device);
                run.clear();
                start = index;
            }
            if (path)
            {
                run.push_back(*path);
            }
            else
            {
                draws[index](*this);
                start = index + 1;
            }
        }
        drawMotionRun(draws, start, run, device);
    }

    bool queueSegmentMotion(gks::SegmentMotionDraw draw)
    {
        if (!schedulesSegmentMotion())
        {
            return false;
        }
        if (deferredMotion.size() == motionBatchSize)
        {
            flushSegmentMotion();
        }
        deferredMotion.push_back(std::move(draw));
        return true;
    }

    void flushSegmentMotion()
    {
        if (!deferredMotion.empty())
        {
            std::vector<gks::SegmentMotionDraw> draws;
            draws.swap(deferredMotion);
            drawSegmentMotion(draws);
        }
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, Gfloat size, Gint colorIndex, Gfloat deviceRadius) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const bool dot = type == GMK_DOT;
        const Gfloat radius = dot ? 0.0f : deviceRadius / scale;
        if (!containsExtent(transform.w, center, radius)
            || (clip && !containsExtent(*clip, center, radius)))
        {
            return false;
        }

        prepareOutput();
        const Gpoint position = gks::mapWorkstationPoint(center, transform, scale);
        const bool drawn = dot || size == 1.0f
            ? protocol->drawMarker(position, type, colorIndex, pending)
            : protocol->drawScaledMarker(position, type, colorIndex, deviceRadius, pending);
        if (!drawn)
        {
            return false;
        }
        hasDrawing = true;
        return true;
    }

    std::size_t drawDotBatch(const Gpoint *centers, std::size_t count, const Gtran &transform,
        const Glimit *clip, Gint colorIndex) override
    {
        if (!protocol->supportsDotBatch() || !raster || count < 2)
        {
            return 0;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Glimit deviceBounds{0, raster->x - 1.0f, 0, raster->y - 1.0f};
        std::vector<Gpoint> positions;
        positions.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            const Gpoint &center = centers[i];
            const Gpoint mapped = gks::mapWorkstationPoint(center, transform, scale);
            if (!containsExtent(transform.w, center, 0) || (clip && !containsExtent(*clip, center, 0))
                || !containsExtent(deviceBounds, mapped, 0))
            {
                break;
            }
            positions.push_back(mapped);
        }
        if (positions.size() < 2)
        {
            return 0;
        }
        prepareOutput();
        protocol->drawDots(positions, colorIndex, pending);
        hasDrawing = true;
        return positions.size();
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        if (!protocol->supportsVectorFill())
        {
            return;
        }

        prepareOutput();
        const std::size_t initialSize = pending.size();
        if (protocol->nativeFillArea(area, transform, pending))
        {
            hasDrawing = hasDrawing || pending.size() > initialSize;
            return;
        }
        if (area.indexedPattern)
        {
            encodeIndexedPattern(area, transform);
            hasDrawing = hasDrawing || pending.size() > initialSize;
            return;
        }

        const Gint color = protocol->realizeFillColor(area.colorIndex);
        bool began = false;
        const gks::PolylineVisitor encode = [&](const std::vector<Gpoint> &devicePoints)
        {
            if (!began)
            {
                protocol->beginVectors(color, pending);
                began = true;
            }
            protocol->polyline(devicePoints, GLN_SOLID, color, pending);
        };
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const Gflinter interior = protocol->realizeFillInterior(area.interior);
        forEachFillVector(area, transform, interior, color, [&](const std::vector<Gpoint> &points)
        {
            drawClippedVectors(points, clip, transform, encode);
        });
        if (began)
        {
            protocol->endVectors(color, pending);
            hasDrawing = true;
        }
    }

    void encodeIndexedPattern(const gks::FillArea &area, const Gtran &transform)
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0.0f) || !std::isfinite(scale))
        {
            return;
        }
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
        const auto wrap = [](int offset, int period) { return (offset % period + period) % period; };
        const Gfloat left = clip ? std::max(clip->xmin, transform.w.xmin) : transform.w.xmin;
        const Gfloat right = clip ? std::min(clip->xmax, transform.w.xmax) : transform.w.xmax;
        gks::forEachFillSpan(area.points, transform, clip, [&](const std::vector<Gpoint> &span) {
            const Gfloat start = std::max(span.front().x, left);
            const Gfloat end = std::min(span.back().x, right);
            if (start > end)
            {
                return;
            }
            const Gpoint a = gks::mapWorkstationPoint({start, span.front().y}, transform, scale);
            const Gpoint b = gks::mapWorkstationPoint({end, span.front().y}, transform, scale);
            const int first = static_cast<int>(std::ceil(a.x));
            const int last = static_cast<int>(std::floor(b.x));
            const int y = static_cast<int>(std::lround(a.y));
            const int tileY = wrap(-y - grid.yOrigin, grid.height);
            const auto colorAt = [&](int x) {
                return gks::indexedPatternColor(*area.indexedPattern, grid,
                    wrap(x - grid.xOrigin, grid.width), tileY);
            };
            for (int begin = first; begin <= last;)
            {
                const Gint color = colorAt(begin);
                int finish = begin;
                while (finish < last && colorAt(finish + 1) == color)
                {
                    ++finish;
                }
                protocol->beginVectors(color, pending);
                const Gpoint origin{static_cast<Gfloat>(begin), static_cast<Gfloat>(y)};
                const Gpoint final{static_cast<Gfloat>(finish), static_cast<Gfloat>(y)};
                if (begin != finish || !protocol->drawMarker(origin, GMK_DOT, color, pending))
                {
                    protocol->polyline({origin, final}, GLN_SOLID, color, pending);
                }
                protocol->endVectors(color, pending);
                begin = finish + 1;
            }
        });
    }

    bool drawGdp(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip) override
    {
        prepareOutput();
        const bool drawn = protocol->nativeGdpStroke(curve, transform, stroke, clip, pending);
        hasDrawing = hasDrawing || drawn;
        return drawn;
    }

    bool fillGdp(const gks::GdpPath &curve, const Gtran &transform, const gks::FillArea &area) override
    {
        prepareOutput();
        const bool drawn = protocol->nativeGdpFill(curve, transform, area, pending);
        hasDrawing = hasDrawing || drawn;
        return drawn;
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        prepareOutput();
        const std::size_t initialSize = pending.size();
        protocol->drawCellArray(array, transform, pending);
        hasDrawing = hasDrawing || pending.size() > initialSize;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        prepareOutput();
        std::string nativeCommands;
        Gextent extent{};
        if (protocol->graphicText(text, transform, extent, &nativeCommands))
        {
            pending.append(nativeCommands);
            hasDrawing = true;
            return;
        }
        if (!protocol->supportsStrokeText())
        {
            return;
        }

        bool began = false;
        const auto begin = [&]
        {
            if (!began)
            {
                prepareOutput();
                protocol->beginVectors(text.colorIndex, pending);
                began = true;
            }
        };
        const gks::PolylineVisitor encode = [&](const std::vector<Gpoint> &devicePoints)
        {
            begin();
            protocol->polyline(devicePoints, GLN_SOLID, text.colorIndex, pending);
        };
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const gks::PolylineVisitor draw = [&](const std::vector<Gpoint> &points)
        {
            drawClippedVectors(points, clip, transform, encode);
        };
        const bool filled = gks::usesGliFilledFont(text);
        gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &points)
        {
            if (filled)
            {
                bool native = false;
                if (containsContour(points, transform.w, clip))
                {
                    begin();
                    const Gfloat scale = gks::workstationScale(transform);
                    std::vector<Gpoint> devicePoints;
                    devicePoints.reserve(points.size());
                    for (const Gpoint &point : points)
                    {
                        devicePoints.push_back(gks::mapWorkstationPoint(point, transform, scale));
                    }
                    native = protocol->fillTextContour(devicePoints, text.colorIndex, pending);
                }
                if (!native)
                {
                    gks::forEachFillSpan(points, transform, clip, draw);
                }
            }
            draw(points);
        }, filled);
        if (began)
        {
            protocol->endVectors(text.colorIndex, pending);
            hasDrawing = true;
        }
    }

    bool textExtent(const gks::Text &text, const Gtran &transform,
        Gextent &extent) const override
    {
        if (protocol->graphicText(text, transform, extent, nullptr))
        {
            return true;
        }
        if (!protocol->supportsStrokeText())
        {
            return false;
        }
        extent = gks::strokeTextExtent(text, gks::usesGliFilledFont(text));
        return true;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        prepareOutput();
        protocol->setColor(index, color, pending);
    }

    bool supportsResidentSegments() const override
    {
        return protocol->residentSegmentIds().has_value();
    }

    gks::ResidentSegmentIdRange residentSegmentIdRange() const override
    {
        return protocol->residentSegmentIds().value_or(Workstation::residentSegmentIdRange());
    }

    void selectResidentPickId(Gint id)
    {
        protocol->selectResidentPickId(id, pending);
    }

    bool beginResidentSegment(const Gsegattr &attributes) override
    {
        if (inputActive)
        {
            return false;
        }
        prepareOutput();
        return protocol->beginResidentSegment(attributes, pending);
    }

    bool endResidentSegment() override
    {
        return protocol->endResidentSegment(pending);
    }

    bool redisplayResidentSegments() override
    {
        return !inputActive && !needsRecovery && protocol->redisplayResidentSegments(pending);
    }

    bool editResidentSegment(const gks::ResidentSegmentEdit &edit) override
    {
        return !inputActive && !needsRecovery && protocol->editResidentSegment(edit, pending);
    }

    void setViewport(const Glimit &viewport) override
    {
        flushSegmentMotion();
        protocol->setViewport(viewport);
    }

    bool clear(Gclrflag flag) override
    {
        flushSegmentMotion();
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
        }
        if (!protocol->canClear())
        {
            return false;
        }
        prepareOutput();
        protocol->clear(pending);
        if (!update())
        {
            return false;
        }
        hasDrawing = false;
        return true;
    }

    bool message(const Gchar *text) override
    {
        std::string bytes;
        protocol->message(text, bytes);
        if (bytes.empty())
        {
            return true;
        }
        prepareOutput();
        pending.append(bytes);
        return update();
    }

    bool update() override
    {
        flushSegmentMotion();
        if (!protocol->canWrite())
        {
            pending.clear();
            return false;
        }
        prepareOutput();
        protocol->prepareUpdate(pending);
        const bool written = protocol->writeOutput(*sink, pending);
        protocol->outputCompleted(written);
        pending.clear();
        if (!written)
        {
            // A prefix may already be visible. Discard the batch and resync
            // before encoding more commands.
            needsRecovery = true;
            hasDrawing = true;
        }
        return written;
    }

    GError validateHardcopy(const Ghardcopy &request) const override
    {
        const gks::TerminalHardcopy *copier = dynamic_cast<const gks::TerminalHardcopy *>(protocol.get());
        return copier && !inputActive ? copier->validateCopy(*sink, request) : GERROR_ESCAPE_NOT_SUPPORTED;
    }

    GError hardcopy(const Ghardcopy &request, Ghardcopyresult &result) override
    {
        gks::TerminalHardcopy *copier = dynamic_cast<gks::TerminalHardcopy *>(protocol.get());
        const GError status = copier->copyPicture(*sink, request, result, deferredInput);
        if (status == GERROR_IO_ERROR_WHILE_WRITING_WS)
        {
            needsRecovery = true;
        }
        return status;
    }

    GError exchangePlotterPen(const Gcobundl &ink,
        Gibm7371penhandler handler, void *context) override
    {
        if (!protocol->supportsPenExchange() || inputActive || !sink->supportsRead())
        {
            return GERROR_INVALID_CONNID;
        }
        if (!update())
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        return protocol->exchangePen(*sink, ink, handler, context);
    }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        const gks::ColorRead realized = protocol->realizedColors(first, count, colors);
        if (realized != gks::ColorRead::Unavailable)
        {
            return realized;
        }
        if (inputActive || needsRecovery || !pending.empty() || !sink->supportsRead())
        {
            return gks::ColorRead::Unavailable;
        }
        return protocol->readColors(*sink, first, count, colors);
    }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return sink->supportsRead() && protocol->supportsDevicePixelReadback(format)
            && protocol->canReadPixelsFromStream(inputActive, false);
    }

    bool readDevicePixels(const Gpixelread &request, Gint *pixels) override
    {
        return !needsRecovery && supportsDevicePixelReadback(request.format)
            && protocol->canReadPixelsFromStream(inputActive, !pending.empty())
            && protocol->readDevicePixelsFromStream(*sink, request, pixels, deferredInput);
    }

    bool supportsPixelReadback() const override
    {
        return protocol->supportsPixelReadback();
    }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        if (!needsRecovery && sink->supportsRead()
            && protocol->canReadPixelsFromStream(inputActive, !pending.empty()))
        {
            return protocol->readPixelsFromStream(*sink, upperLeft, dimensions, colors, stride);
        }
        return protocol->readPixels(upperLeft, dimensions, colors, stride);
    }

    std::optional<Gint> realizableColorCount() const override { return protocol->realizableColorCount(); }
    std::optional<Gipoint> rasterSize() const override { return raster; }

    bool supportsInteractiveInput() const override
    {
        return sink->supportsRead() && protocol->supportsRequests();
    }

    gks::RequestInput *requestInput() override
    {
        return supportsInteractiveInput() ? this : nullptr;
    }

    GError changeMode(GFunction function, [[maybe_unused]] Gint device,
        Gimode mode, Gesw echo) override
    {
        const std::size_t index = static_cast<std::size_t>(function - GFN_SET_LOCATOR_MODE);
        if (index >= gks::inputRequests.size() || !supportsInteractiveInput()
            || !protocol->supportsContinuousRequest(gks::inputRequests[index])
            || (mode == GEVENT && !protocol->supportsEventInput()))
        {
            return GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE;
        }
        if (activeDevice == index && !finishContinuousSession())
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        subscriptions[index] = mode == GREQUEST ? std::nullopt
            : std::optional<Subscription>{
                Subscription{mode, {echo, {}, {}, gks::inputRequests[index], true, mode}}};
        prepareOutput();
        protocol->changeContinuousInput(gks::inputRequests[index], mode, echo, pending);
        if (!pending.empty() && !update())
        {
            subscriptions[index].reset();
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        return GERROR_NONE;
    }

    void selectPollDevice(std::optional<GFunction> request, Gint device) override
    {
        pollRequested = true;
        if (request == GFN_REQUEST_VALUATOR && device != 1)
        {
            preferredDevice.reset();
            return;
        }
        const auto found = std::find(gks::inputRequests.begin(), gks::inputRequests.end(), request);
        preferredDevice = found == gks::inputRequests.end() ? std::nullopt
            : std::optional<std::size_t>(found - gks::inputRequests.begin());
    }

    void setContinuousPrompt(const gks::InputPrompt &prompt) override
    {
        const auto found = std::find(gks::inputRequests.begin(), gks::inputRequests.end(), prompt.function);
        if (found != gks::inputRequests.end())
        {
            std::optional<Subscription> &entry = subscriptions[found - gks::inputRequests.begin()];
            if (entry)
            {
                entry->prompt = prompt;
            }
        }
    }

    void stopContinuousInput() override
    {
        finishContinuousSession();
        subscriptions = {};
        preferredDevice.reset();
        prepareOutput();
        protocol->stopContinuousInput(pending);
        if (!pending.empty())
        {
            update();
        }
    }

    bool begin(const gks::InputPrompt &prompt) override
    {
        if (!finishContinuousSession())
        {
            return false;
        }
        return startInput(prompt);
    }

    bool startInput(const gks::InputPrompt &prompt)
    {
        received = std::exchange(deferredInput, {});
        inputFailed = false;
        inputActive = true;
        inputUsesResidentPick = prompt.residentPick;
        prepareOutput();
        protocol->beginInput(prompt, pending);
        return update();
    }

    gks::InputEvent read() override { return nextInput(true); }

    gks::InputEvent poll() override
    {
        using gks::InputEventKind;
        if (activeDevice && shouldSwitchDevice() && !finishContinuousSession())
        {
            return {InputEventKind::Failed, {}};
        }
        if (!activeDevice)
        {
            const std::optional<std::size_t> selected = nextSubscription();
            if (!selected)
            {
                return {InputEventKind::Idle, {}};
            }
            activeDevice = selected;
            if (!startInput(subscriptions[*selected]->prompt))
            {
                return {InputEventKind::Failed, {}};
            }
        }
        if (std::exchange(pollRequested, false)
            || (subscriptions[*activeDevice]->mode == GEVENT && protocol->pollsNativeEvents()))
        {
            protocol->pollInput(pending);
            if (!pending.empty() && !update())
            {
                return {InputEventKind::Failed, {}};
            }
        }
        gks::InputEvent event = nextInput(false);
        if (!event.target && !event.targets)
        {
            event.target = gks::inputRequests[*activeDevice];
        }
        if ((event.kind == InputEventKind::Break
                || (event.kind == InputEventKind::Trigger && !keepEventSession()))
            && !finishContinuousSession())
        {
            return {InputEventKind::Failed, {}};
        }
        return event;
    }

    gks::InputEvent nextInput(bool blocking)
    {
        using gks::InputEventKind;
        while (!inputFailed)
        {
            if (const std::optional<gks::InputEvent> event = protocol->decodeInput(received, pending))
            {
                if (!update())
                {
                    return {InputEventKind::Failed, {}};
                }
                if (event->kind != InputEventKind::Idle)
                {
                    return *event;
                }
                continue;
            }
            char chunk[64]{};
            const std::optional<int> timeout = protocol->inputReadTimeoutMilliseconds();
            const TerminalReadResult result = !blocking ? sink->pollSome(chunk, sizeof(chunk))
                : timeout ? sink->readSomeFor(chunk, sizeof(chunk), *timeout)
                : sink->readSome(chunk, sizeof(chunk));
            switch (result.status)
            {
            case TerminalReadStatus::Timeout:
                if (!blocking)
                {
                    return {InputEventKind::Idle, {}};
                }
                protocol->pollInputOnTimeout(pending);
                if (!pending.empty() && !update())
                {
                    return {InputEventKind::Failed, {}};
                }
                break;
            case TerminalReadStatus::Closed:
                return {InputEventKind::Closed, {}};
            case TerminalReadStatus::Failed:
                return {InputEventKind::Failed, {}};
            case TerminalReadStatus::Data:
                if (!result.count || result.count > sizeof(chunk) || received.size() > 4096)
                {
                    return {InputEventKind::Failed, {}};
                }
                received.append(chunk, result.count);
                break;
            }
        }
        return {InputEventKind::Failed, {}};
    }

    void echoText(std::string_view text, std::size_t cursor) override
    {
        protocol->echoInput(text, cursor, pending);
        inputFailed = !update();
    }

    void setEcho(GFunction request, std::optional<gks::InputEcho> echo) override
    {
        const std::size_t previousSize = pending.size();
        protocol->setInputEcho(request, echo, pending);
        if (pending.size() != previousSize && !update())
        {
            inputFailed = true;
        }
    }

    void end() override { finishInput(); }

    bool close() override
    {
        prepareOutput();
        protocol->close(pending);
        return update();
    }

private:
    struct Subscription
    {
        Gimode mode;
        gks::InputPrompt prompt;
    };

    bool hasEventSubscription() const
    {
        return std::any_of(subscriptions.begin(), subscriptions.end(),
            [](const std::optional<Subscription> &subscription) {
                return subscription && subscription->mode == GEVENT;
            });
    }

    bool shouldSwitchDevice() const
    {
        if (inputUsesResidentPick != subscriptions[*activeDevice]->prompt.residentPick)
        {
            return true;
        }
        if (preferredDevice)
        {
            return activeDevice != preferredDevice;
        }
        return subscriptions[*activeDevice]->mode == GSAMPLE && hasEventSubscription();
    }

    std::optional<std::size_t> nextSubscription() const
    {
        if (preferredDevice && subscriptions[*preferredDevice])
        {
            return preferredDevice;
        }
        const bool preferEvents = hasEventSubscription();
        for (std::size_t i = 0; i < subscriptions.size(); ++i)
        {
            const std::size_t index = (nextDevice + i) % subscriptions.size();
            if (subscriptions[index] && (!preferEvents || subscriptions[index]->mode == GEVENT))
            {
                return index;
            }
        }
        return std::nullopt;
    }

    bool keepEventSession() const
    {
        return protocol->staysArmedAfterTrigger() && subscriptions[*activeDevice]->mode == GEVENT
            && (!received.empty() || std::count_if(subscriptions.begin(), subscriptions.end(),
                   [](const std::optional<Subscription> &entry) { return entry.has_value(); }) == 1);
    }

    bool finishContinuousSession()
    {
        if (!activeDevice)
        {
            return true;
        }
        nextDevice = (*activeDevice + 1) % subscriptions.size();
        activeDevice.reset();
        return finishInput();
    }

    bool finishInput()
    {
        received.clear();
        if (!std::exchange(inputActive, false))
        {
            return true;
        }
        prepareOutput();
        protocol->endInput(pending);
        return update();
    }

    void drawMotionRun(const std::vector<gks::SegmentMotionDraw> &draws, std::size_t begin,
        const std::vector<gks::MotionPath> &run, const gks::SegmentMotionDevice &device)
    {
        for (std::size_t index : gks::shorterMotionOrder(run, &device))
        {
            draws[begin + index](*this);
        }
    }

    void prepareOutput()
    {
        flushSegmentMotion();
        if (needsRecovery)
        {
            protocol->resynchronize(pending);
            needsRecovery = false;
        }
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    std::unique_ptr<gks::TerminalProtocol> protocol;
    const std::optional<Gipoint> raster;
    gks::TerminalNativePolyline *const nativePolyline;
    static constexpr std::size_t motionBatchSize = 128;
    std::vector<gks::SegmentMotionDraw> deferredMotion;
    std::string pending;
    bool hasDrawing = false;
    bool needsRecovery = false;
    std::string received;
    std::string deferredInput;
    std::array<std::optional<Subscription>, gks::inputRequests.size()> subscriptions{};
    std::optional<std::size_t> activeDevice;
    std::optional<std::size_t> preferredDevice;
    std::size_t nextDevice = 0;
    bool pollRequested = false;
    bool inputActive = false;
    bool inputUsesResidentPick = false;
    bool inputFailed = false;
};
} // namespace

bool gks::queueTerminalSegmentMotion(Workstation &workstation, SegmentMotionDraw draw)
{
    CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation);
    return terminal && terminal->queueSegmentMotion(std::move(draw));
}

void gks::flushTerminalSegmentMotion(Workstation &workstation)
{
    if (CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation))
    {
        terminal->flushSegmentMotion();
    }
}

bool gks::writeTerminalBytes(TerminalByteSink &sink, std::string_view remaining)
{
    while (!remaining.empty())
    {
        const gks::TerminalWriteResult result = sink.writeSome(remaining);
        if (result.failed || result.count == 0 || result.count > remaining.size())
        {
            return false;
        }
        remaining.remove_prefix(result.count);
    }
    return true;
}

std::optional<gks::InputEvent> gks::decodeTerminalKey(std::string &bytes)
{
    if (bytes.empty())
    {
        return std::nullopt;
    }
    const char key = bytes.front();
    bytes.erase(0, 1);
    switch (key)
    {
    case '\x03':
    case '\x1b':
        return InputEvent{InputEventKind::Break, {}};
    case '\r':
    case '\n':
        return InputEvent{InputEventKind::Trigger, {}};
    case '\x7f':
        return InputEvent{InputEventKind::Key, {}, '\b'};
    default:
        return InputEvent{InputEventKind::Key, {}, key};
    }
}

std::unique_ptr<gks::TerminalByteSink> gks::openTerminalByteStream(const Gconn *connection)
{
    if (!connection || !*connection)
    {
        return nullptr;
    }

    constexpr std::string_view duplexPrefix = "duplex:";
    if (std::string_view(connection).substr(0, duplexPrefix.size()) == duplexPrefix)
    {
        std::unique_ptr<DuplexByteStream> stream =
            std::make_unique<DuplexByteStream>(connection + duplexPrefix.size());
        return stream->isOpen() ? std::move(stream) : nullptr;
    }

    std::unique_ptr<StreamByteSink> sink = std::make_unique<StreamByteSink>(connection);
    if (!sink->isOpen())
    {
        return nullptr;
    }
    return sink;
}

gks::TerminalProtocol *gks::characterTerminalProtocol(Workstation &workstation)
{
    CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation);
    return terminal ? &terminal->terminalProtocol() : nullptr;
}

void gks::selectTerminalResidentPickId(Workstation &workstation, Gint id)
{
    if (CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation))
    {
        terminal->selectResidentPickId(id);
    }
}

Gint gks::terminalResidentPickIdLimit(Workstation &workstation)
{
    const TerminalProtocol *protocol = characterTerminalProtocol(workstation);
    return protocol ? protocol->residentPickIdLimit() : 0;
}

GError gks::writeCharacterTerminalControl(Workstation &workstation,
    const std::function<GError(std::string &output)> &control)
{
    CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation);
    return terminal ? terminal->writeControl(control) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::exchangeCharacterTerminalControl(Workstation &workstation,
    const std::function<GError(TerminalByteSink &sink, std::string &queuedInput)> &exchange)
{
    CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation);
    return terminal ? terminal->exchangeControl(exchange) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::setCharacterTerminalDisplayView(Workstation &workstation, const Gdisplayview &view)
{
    CharacterTerminal *terminal = dynamic_cast<CharacterTerminal *>(&workstation);
    return terminal ? terminal->setDisplayView(view) : GERROR_ESCAPE_NOT_SUPPORTED;
}

std::unique_ptr<gks::Workstation> gks::openCharacterTerminal(
    std::unique_ptr<TerminalByteSink> sink, std::unique_ptr<TerminalProtocol> protocol,
    std::optional<Gipoint> raster, TerminalOpenMode mode)
{
    if (!sink)
    {
        return nullptr;
    }

    std::unique_ptr<CharacterTerminal> workstation =
        std::make_unique<CharacterTerminal>(std::move(sink), std::move(protocol), raster);
    if (!workstation->open(mode))
    {
        return nullptr;
    }
    return workstation;
}
