#include <gks/character_terminal.h>
#include <gks/polyline.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>

#include <algorithm>
#include <cstdio>
#include <utility>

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

bool writeAll(gks::TerminalByteSink &sink, std::string_view remaining)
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

class CharacterTerminal : public gks::Workstation
{
public:
    CharacterTerminal(std::unique_ptr<gks::TerminalByteSink> sink,
        std::unique_ptr<gks::TerminalProtocol> protocol)
        : sink(std::move(sink)), protocol(std::move(protocol))
    {
    }

    bool open()
    {
        protocol->open(pending);
        return update();
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, [[maybe_unused]] Gfloat widthScale,
        [[maybe_unused]] const Glimit *clip) override
    {
        gks::forEachDevicePolyline(points, transform,
            [&](const std::vector<Gpoint> &devicePoints)
            {
                prepareOutput();
                protocol->polyline(devicePoints, lineType, colorIndex, pending);
                hasDrawing = true;
            });
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, Gfloat size, Gint colorIndex, Gfloat deviceRadius) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const bool dot = type == GMK_DOT;
        const Gfloat radius = dot ? 0.0f : deviceRadius / scale;
        if ((!dot && size != 1.0f) || !containsExtent(transform.w, center, radius)
            || (clip && !containsExtent(*clip, center, radius)))
        {
            return false;
        }

        prepareOutput();
        if (!protocol->drawMarker(gks::mapWorkstationPoint(center, transform,
                scale), type, colorIndex, pending))
        {
            return false;
        }
        hasDrawing = true;
        return true;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        if (!protocol->supportsVectorFill())
        {
            return;
        }

        prepareOutput();
        const std::size_t initialSize = pending.size();
        if (area.indexedPattern)
        {
            encodeIndexedPattern(area, transform);
            hasDrawing = hasDrawing || pending.size() > initialSize;
            return;
        }
        if (protocol->nativeFillArea(area, transform, pending))
        {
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

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        prepareOutput();
        const std::size_t initialSize = pending.size();
        protocol->drawCellArray(array, transform, pending);
        hasDrawing = hasDrawing || pending.size() > initialSize;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        std::string nativeCommands;
        Gextent extent{};
        if (protocol->graphicText(text, transform, extent, &nativeCommands))
        {
            prepareOutput();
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

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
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

    bool update() override
    {
        prepareOutput();
        const bool written = writeAll(*sink, pending);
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

    bool close() override
    {
        prepareOutput();
        protocol->close(pending);
        return update();
    }

private:
    void prepareOutput()
    {
        if (needsRecovery)
        {
            protocol->resynchronize(pending);
            needsRecovery = false;
        }
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    std::unique_ptr<gks::TerminalProtocol> protocol;
    std::string pending;
    bool hasDrawing = false;
    bool needsRecovery = false;
};
} // namespace

std::unique_ptr<gks::TerminalByteSink> gks::openTerminalByteStream(const Gconn *connection)
{
    if (!connection || !*connection)
    {
        return nullptr;
    }

    std::unique_ptr<StreamByteSink> sink = std::make_unique<StreamByteSink>(connection);
    if (!sink->isOpen())
    {
        return nullptr;
    }
    return sink;
}

std::unique_ptr<gks::Workstation> gks::openCharacterTerminal(
    std::unique_ptr<TerminalByteSink> sink, std::unique_ptr<TerminalProtocol> protocol)
{
    if (!sink)
    {
        return nullptr;
    }

    std::unique_ptr<CharacterTerminal> workstation =
        std::make_unique<CharacterTerminal>(std::move(sink), std::move(protocol));
    if (!workstation->open())
    {
        return nullptr;
    }
    return workstation;
}
