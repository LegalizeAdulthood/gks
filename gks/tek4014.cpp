#include <gks/character_terminal.h>
#include <gks/stroke_text.h>
#include <gks/tek4014.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr char graphMode = '\x1d';
constexpr char pointPlotMode = '\x1c';
constexpr char alphaMode = '\x1f';
constexpr char storageMode[] = "\x1b`";
constexpr char writeThroughMode[] = "\x1bp";

void appendAddress(const Gpoint &point, std::string &output)
{
    const int x = static_cast<int>(std::lround(
        std::clamp(point.x, 0.0f, static_cast<Gfloat>(gks::tek4014Width - 1))));
    const int y = static_cast<int>(std::lround(
        std::clamp(point.y, 0.0f, static_cast<Gfloat>(gks::tek4014Height - 1))));

    // Send high Y, low Y, high X, then low X in baseline address mode.
    output.push_back(static_cast<char>(0x20 | (y >> 5)));
    output.push_back(static_cast<char>(0x60 | (y & 0x1f)));
    output.push_back(static_cast<char>(0x20 | (x >> 5)));
    output.push_back(static_cast<char>(0x40 | (x & 0x1f)));
}

class Tek4014Protocol : public gks::TerminalProtocol
{
public:
    explicit Tek4014Protocol(bool enhanced) : enhanced(enhanced) {}

    void open(std::string &output) override
    {
        output.push_back(alphaMode);
    }

    void resynchronize(std::string &output) override
    {
        // Allow for an interrupted escape sequence before selecting alpha mode.
        output.append(2, alphaMode);
        if (usedWriteThrough)
        {
            output.append(storageMode);
        }
    }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        [[maybe_unused]] Gint colorIndex, std::string &output) override
    {
        // The first address after GS moves the beam with the beam dark.
        output.push_back(graphMode);
        for (const Gpoint &point : devicePoints)
        {
            appendAddress(point, output);
        }
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT || colorIndex != 1)
        {
            return false;
        }

        if (enhanced)
        {
            output.push_back(pointPlotMode);
            appendAddress(deviceCenter, output);
            output.push_back(alphaMode);
        }
        else
        {
            // The first address moves the dark beam. The second writes the dot.
            output.push_back(graphMode);
            appendAddress(deviceCenter, output);
            appendAddress(deviceCenter, output);
        }
        return true;
    }

    Gint realizeFillColor(Gint colorIndex) const override { return colorIndex <= 1 ? colorIndex : 1; }

    bool supportsVectorFill() const override { return true; }

    bool supportsStrokeText() const override { return true; }

    void beginVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0)
        {
            output.append(writeThroughMode);
            usedWriteThrough = true;
        }
    }

    void endVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0)
        {
            output.append(storageMode);
        }
    }

    void clear(std::string &output) override
    {
        output.append("\x1b\x0c");
    }

    void close(std::string &output) override
    {
        output.push_back(alphaMode);
    }

private:
    bool enhanced;
    bool usedWriteThrough = false;
};
} // namespace

gks::FillFacilities gks::tek4014FillFacilities()
{
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12};
    return {3, interiors, {12, hatches}, 5};
}

Gtxfac gks::tek4014TextFacilities()
{
    return terminalTextFacilities();
}

std::unique_ptr<gks::Workstation> gks::openTek4014(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4014Enhanced(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<Tek4014Protocol>(true));
}

std::unique_ptr<gks::Workstation> gks::openTek4014WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4014Protocol>(false));
}
