#include <gks/calcomp81.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>

#include <array>
#include <utility>

namespace
{
class Calcomp81Protocol : public gks::TerminalProtocol
{
public:
    explicit Calcomp81Protocol(Gipoint grid) : grid(grid) {}

    void open(std::string &output) override
    {
        output.append("L0,5 H F0 0/0K ");
        pattern.select(0);
        pen.select(0);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat width) override
    {
        if (devicePoints.size() < 2 || !selectPen(color, output))
        {
            return;
        }
        if (lineType == GLN_LONG_DASHED)
        {
            gks::forEachDashedPolyline(devicePoints, lineType,
                [&](const std::vector<Gpoint> &run) { polyline(run, GLN_SOLID, color, output, 1); },
                static_cast<Gfloat>(gks::calcomp81NibUnits));
            return;
        }
        selectPattern(lineType, output);
        move(devicePoints.front(), output);
        output.append("I ");
        for (std::size_t index = 1; index < devicePoints.size(); ++index)
        {
            move(devicePoints[index], output);
        }
        output.append("H ");
    }

    bool drawMarker(const Gpoint &point, Gint marker, Gint color, std::string &output) override
    {
        if (marker != GMK_DOT)
        {
            return false;
        }
        if (selectPen(color, output))
        {
            selectPattern(GLN_SOLID, output);
            move(point, output);
            output.append("I H ");
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            grid, gks::calcomp81NibUnits, gks::calcomp81MaxWidth, [&](const std::vector<Gpoint> &span) {
                polyline(span, GLN_SOLID, color, output, 1);
            });
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index > 0 && index < static_cast<Gint>(slots.size()))
        {
            slots[index] = gks::nearestPlotterInk(color, gks::calcomp81Colors);
        }
    }

    void outputCompleted(bool written) override
    {
        position.reset();
        pen.outputCompleted(written);
        pattern.outputCompleted(written);
    }

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("H F0 "); }
    void resynchronize(std::string &output) override { open(output); }

private:
    void selectPattern(Gint lineType, std::string &output)
    {
        Gint code = 0;
        switch (lineType)
        {
        case GLN_DASHED: code = 2; break;
        case GLN_DOTTED: code = 1; break;
        case GLN_DASHDOT: code = 4; break;
        }
        if (pattern.select(code))
        {
            output.append("L").append(std::to_string(code)).append(",5 ");
        }
    }

    const Gipoint grid;
    gks::TerminalAttribute<Gint> pattern;

    bool selectPen(Gint color, std::string &output) const
    {
        if (color <= 0 || color >= static_cast<Gint>(slots.size()))
        {
            return false;
        }
        if (pen.select(slots[color]))
        {
            output.append("F").append(std::to_string(slots[color])).push_back(' ');
        }
        return true;
    }

    std::array<Gint, gks::calcomp81Colors.size()> slots{0, 1, 2, 3, 4, 5, 6, 7};
    mutable gks::TerminalAttribute<Gint> pen;

    void move(Gpoint point, std::string &output) const
    {
        const std::array<Gint, 2> address{static_cast<Gint>(point.x), static_cast<Gint>(point.y)};
        if (position == address)
        {
            return;
        }
        if (!position || (*position)[0] != address[0])
        {
            output.append(std::to_string(address[0]));
        }
        output.push_back('/');
        if (!position || (*position)[1] != address[1])
        {
            output.append(std::to_string(address[1]));
        }
        output.append("K ");
        position = address;
    }

    mutable std::optional<std::array<Gint, 2>> position;
};
} // namespace

Gcobundl gks::realizeCalcomp81Ink(const Gcobundl &color)
{
    return calcomp81Colors[nearestPlotterInk(color, calcomp81Colors)];
}

std::unique_ptr<gks::Workstation> gks::openCalcomp81(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    constexpr std::string_view prefix = "paper=";
    const std::string_view address(connection);
    Calcomp81Media media = Calcomp81Media::SheetA4;
    if (address.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = address.find(':');
        if (separator == std::string_view::npos)
        {
            return nullptr;
        }
        const std::string_view paper = address.substr(prefix.size(), separator - prefix.size());
        if (paper == "A3") { media = Calcomp81Media::SheetA3; }
        else if (paper == "roll-A4") { media = Calcomp81Media::RollA4; }
        else if (paper == "roll-A3") { media = Calcomp81Media::RollA3; }
        else if (paper == "roll-viewport") { media = Calcomp81Media::RollViewport; }
        else if (paper != "A4") { return nullptr; }
        connection += separator + 1;
    }
    return openCalcomp81WithSink(openTerminalByteStream(connection), media);
}

std::unique_ptr<gks::Workstation> gks::openCalcomp81WithSink(
    std::unique_ptr<TerminalByteSink> sink, Calcomp81Media media)
{
    const Gipoint grid = calcomp81Grid(media);
    return openCharacterTerminal(std::move(sink), std::make_unique<Calcomp81Protocol>(grid), grid);
}
