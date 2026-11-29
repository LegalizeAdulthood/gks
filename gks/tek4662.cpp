#include <gks/plotter_capture.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>
#include <gks/polyline.h>
#include <gks/tek_coordinates.h>
#include <gks/tek4662.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace
{
bool consumePrefix(std::string_view &value, std::string_view prefix)
{
    if (value.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    value.remove_prefix(prefix.size());
    return true;
}

bool parseSetup(std::string_view &path, gks::Tek4662Setup &setup)
{
    if (consumePrefix(path, "address="))
    {
        if (path.size() < 2 || path[1] != ':')
        {
            return false;
        }
        setup.address = path.front();
        path.remove_prefix(2);
    }
    if (consumePrefix(path, "ink="))
    {
        const std::optional<Gcobundl> ink = gks::consumePlotterInk(path, ':');
        if (!ink)
        {
            return false;
        }
        setup.ink = *ink;
    }
    return setup.address >= 'A' && setup.address <= 'D';
}

class Tek4662Protocol : public gks::TerminalProtocol
{
public:
    explicit Tek4662Protocol(gks::Tek4662Setup setup) : setup(setup) {}

    void open(std::string &output) override { control("E", output); }

    void polyline(const std::vector<Gpoint> &points, Gint lineType, Gint color,
        std::string &output, [[maybe_unused]] Gfloat width) override
    {
        gks::forEachClippedPolyline(points, bounds(), [&](const std::vector<Gpoint> &path) {
            gks::forEachDashedPolyline(path, lineType,
                [&](const std::vector<Gpoint> &run) { drawPath(run, color, output); },
                static_cast<Gfloat>(nib()));
        });
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        const Glimit page = bounds();
        if (color != 1 || !contains(page, point))
        {
            return true;
        }
        if (setup.stationaryDot)
        {
            const Position target = quantize(point);
            moveTo(target, output);
            output.append("\x1d\x07");
            address(target, output);
        }
        else
        {
            const Gfloat x = std::clamp(point.x - 1.0f, 0.0f, page.xmax - 2.0f);
            drawPath({{x, point.y}, {x + 2.0f, point.y}}, color, output);
        }
        return true;
    }

    gks::ColorRead realizedColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        const std::array<Gcobundl, 2> inks{gks::tek4662StandardInks[0], setup.ink};
        if (first < 0 || static_cast<std::size_t>(first) > inks.size()
            || count > inks.size() - static_cast<std::size_t>(first))
        {
            return gks::ColorRead::Unavailable;
        }
        std::copy_n(inks.begin() + first, count, colors);
        return gks::ColorRead::Complete;
    }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat height = text.up.y * scale;
        if (!(scale > 0) || !(height >= 2 && height <= 512)
            || text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
            || text.alignment.ver != GAV_BOTTOM || text.expansion != 1 || text.spacing != 0
            || text.base.x <= 0 || text.base.y != 0 || text.up.x != 0
            || text.string.empty() || text.string.size() > 96
            || !std::all_of(text.string.begin(), text.string.end(),
                [](char value) { return value >= ' ' && value <= '~'; }))
        {
            return false;
        }
        const Gint characters = static_cast<Gint>(std::lround(height * 0.9f));
        const Gint lines = static_cast<Gint>(std::lround(height * 18.0f / 11.0f));
        const Gfloat advance = static_cast<Gfloat>(text.string.size() * characters);
        const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
        const Gfloat offset = text.alignment.hor == GAH_CENTER ? advance / 2
            : (text.alignment.hor == GAH_RIGHT ? advance : 0.0f);
        if (!std::isfinite(anchor.x) || !std::isfinite(anchor.y))
        {
            return false;
        }
        const Gpoint origin{std::round(anchor.x - offset), std::round(anchor.y)};
        const Gpoint end{origin.x + advance, origin.y};
        const Gfloat glyphHeight = lines * (11.0f / 18.0f);
        const Gpoint upper{end.x, end.y + glyphHeight};
        const Glimit page = bounds();
        const auto world = [&](Gpoint point) -> Gpoint {
            return {transform.w.xmin + (point.x - transform.v.xmin) / scale,
                transform.w.ymin + (point.y - transform.v.ymin) / scale};
        };
        const Gpoint first = world(origin);
        const Gpoint last = world(upper);
        if (!contains(page, origin) || !contains(page, upper)
            || !contains(transform.w, first) || !contains(transform.w, last)
            || (text.clip && (!contains(*text.clip, first) || !contains(*text.clip, last))))
        {
            return false;
        }
        extent = {world(end), first, world(end), last, {first.x, last.y}};
        if (output && text.colorIndex == 1)
        {
            writeLabel(text, quantize(origin), characters, lines, *output);
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint type, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, type, width, clip,
            raster(), nib(), gks::tek4662MaxLineWidth,
            [&](const std::vector<Gpoint> &span) { drawPath(span, color, output); });
    }

    void outputCompleted(bool written) override { position.outputCompleted(written); }

    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    using Position = std::array<Gint, 2>;

    static Gipoint raster() { return gks::tek4662Raster; }
    static Gint nib() { return gks::tek4662Nib; }

    static Glimit bounds()
    {
        return {0, gks::tek4662Raster.x - 1.0f, 0, gks::tek4662Raster.y - 1.0f};
    }

    static bool contains(const Glimit &clip, Gpoint point)
    {
        return point.x >= clip.xmin && point.x <= clip.xmax
            && point.y >= clip.ymin && point.y <= clip.ymax;
    }

    static Position quantize(Gpoint point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    void address(const Position &point, std::string &output) const
    {
        gks::appendTekCoordinate(point[0], point[1], true, false, output);
    }

    void moveTo(const Position &point, std::string &output) const
    {
        if (position.select(point))
        {
            output.push_back('\x1d');
            address(point, output);
        }
    }

    void drawPath(const std::vector<Gpoint> &path, Gint color, std::string &output)
    {
        if (path.size() < 2 || color != 1)
        {
            return;
        }
        const Position start = quantize(path.front());
        const auto firstDraw = std::find_if(path.begin() + 1, path.end(),
            [&](Gpoint point) { return quantize(point) != start; });
        if (firstDraw == path.end())
        {
            return;
        }
        moveTo(start, output);
        for (auto point = firstDraw; point != path.end(); ++point)
        {
            const Position next = quantize(*point);
            if (position.select(next))
            {
                address(next, output);
            }
        }
    }

    void writeLabel(const gks::Text &text, const Position &point, Gint characters, Gint lines,
        std::string &output) const
    {
        output.push_back('\x1d');
        address(point, output);
        output.push_back('\x1f');
        control("I" + std::to_string(characters) + "," + std::to_string(lines) + "\r", output);
        control("J0\r", output);
        control("T0\r", output);
        output.append(text.string);
        position = {};
    }

    void control(std::string_view command, std::string &output) const
    {
        output.push_back('\x1b');
        output.push_back(setup.address);
        output.append(command);
    }

    const gks::Tek4662Setup setup;
    mutable gks::TerminalAttribute<Position> position;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4662(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    Tek4662Setup setup;
    if (!parseSetup(path, setup) || !isPlotterCapturePath(path))
    {
        return nullptr;
    }
    return openTek4662WithSink(openTerminalByteStream(path.data()), setup);
}

std::unique_ptr<gks::Workstation> gks::openTek4662WithSink(
    std::unique_ptr<TerminalByteSink> sink, Tek4662Setup setup)
{
    if (setup.address < 'A' || setup.address > 'D')
    {
        return nullptr;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4662Protocol>(setup),
        tek4662Raster);
}
