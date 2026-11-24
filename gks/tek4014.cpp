#include <gks/character_terminal.h>
#include <gks/polyline.h>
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

void appendAddress(const Gpoint &point, Gint height, std::string &output)
{
    const int x = static_cast<int>(std::lround(
        std::clamp(point.x, 0.0f, static_cast<Gfloat>(gks::tek4014Width - 1))));
    const int y = static_cast<int>(std::lround(
        std::clamp(point.y, 0.0f, static_cast<Gfloat>(height - 1))));

    // Send high Y, low Y, high X, then low X in baseline address mode.
    output.push_back(static_cast<char>(0x20 | (y >> 5)));
    output.push_back(static_cast<char>(0x60 | (y & 0x1f)));
    output.push_back(static_cast<char>(0x20 | (x >> 5)));
    output.push_back(static_cast<char>(0x40 | (x & 0x1f)));
}

enum class TekStorageModel { tek4010, tek4014, enhanced4014 };

class TekStorageProtocol : public gks::TerminalProtocol
{
public:
    explicit TekStorageProtocol(TekStorageModel model) : model(model) {}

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

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output) override
    {
        if (model == TekStorageModel::tek4010)
        {
            // A stock 4010 cannot erase a vector or draw it in write-through.
            if (colorIndex != 0)
            {
                gks::forEachDashedPolyline(devicePoints, lineType,
                    [&](const std::vector<Gpoint> &run) { appendGraph(run, output); });
            }
            return;
        }
        appendGraph(devicePoints, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT || colorIndex != 1)
        {
            return false;
        }

        if (model == TekStorageModel::enhanced4014)
        {
            output.push_back(pointPlotMode);
            appendAddress(deviceCenter, height(), output);
            output.push_back(alphaMode);
        }
        else
        {
            // The first address moves the dark beam. The second writes the dot.
            beginGraph(deviceCenter, output);
            appendAddress(deviceCenter, height(), output);
        }
        return true;
    }

    Gint realizeFillColor(Gint colorIndex) const override { return colorIndex <= 1 ? colorIndex : 1; }

    bool supportsVectorFill() const override { return true; }

    bool supportsStrokeText() const override { return true; }

    void beginVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0 && model != TekStorageModel::tek4010)
        {
            output.append(writeThroughMode);
            usedWriteThrough = true;
        }
    }

    void endVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0 && model != TekStorageModel::tek4010)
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
    Gint height() const
    {
        return model == TekStorageModel::tek4010 ? gks::tek4010Height : gks::tek4014Height;
    }

    void beginGraph(const Gpoint &point, std::string &output) const
    {
        // The first address after GS moves the beam with the beam dark.
        output.push_back(graphMode);
        appendAddress(point, height(), output);
    }

    void appendGraph(const std::vector<Gpoint> &points, std::string &output) const
    {
        beginGraph(points.front(), output);
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendAddress(points[i], height(), output);
        }
    }

    TekStorageModel model;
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

std::unique_ptr<gks::Workstation> gks::openTek4010(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<TekStorageProtocol>(TekStorageModel::tek4010));
}

std::unique_ptr<gks::Workstation> gks::openTek4014(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4014Enhanced(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<TekStorageProtocol>(TekStorageModel::enhanced4014));
}

std::unique_ptr<gks::Workstation> gks::openTek4014WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<TekStorageProtocol>(TekStorageModel::tek4014));
}
