#include <gks/character_terminal.h>
#include <gks/tek402x.h>
#include <gks/tek402x_coordinates.h>
#include <gks/plotter_raster.h>

#include <array>
#include <charconv>
#include <string>

namespace
{
constexpr Gint maximumWorkspaceRows = 33;
constexpr std::size_t vectorLineBytes = 72;
constexpr Gint maximumStrokeWidth = 32;

char lineCode(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DOTTED: return '2';
    case GLN_DASHED: return '3';
    case GLN_DASHDOT: return '4';
    case GLN_LONG_DASHED: return '5';
    default: return '1';
    }
}


class Tek402xProtocol : public gks::TerminalProtocol
{
public:
    explicit Tek402xProtocol(Gint rows) : rows(rows) {}

    void open(std::string &output) override
    {
        output += "!WOR " + std::to_string(rows) + "\r";
        output += "!MON H K\r";
        output += "!GRA 1," + std::to_string(rows) + ",1,80\r";
        output += "!SHR N\r";
    }

    void clear(std::string &output) override
    {
        output += "!ERA G\r";
        beam.outputCompleted(false);
    }

    void close(std::string &output) override { output += "!MON H K\r"; }
    void resynchronize(std::string &output) override { output += "\r!MON H K\r!SHR N\r"; }

    void outputCompleted(bool written) override
    {
        line.outputCompleted(written);
        beam.outputCompleted(written);
    }

    bool supportsVectorFill() const override { return true; }
    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip,
            raster(), maximumStrokeWidth, [&](const gks::CellPixelRect &span) {
                const Gfloat y = static_cast<Gfloat>(raster().y - 1 - span.top);
                polyline({{static_cast<Gfloat>(span.left), y},
                    {static_cast<Gfloat>(span.right - 1), y}}, GLN_SOLID, color, output, 1);
            });
    }

    void polyline(const std::vector<Gpoint> &points, Gint type, Gint color, std::string &output,
        [[maybe_unused]] Gfloat width) override
    {
        std::vector<Gipoint> coordinates;
        coordinates.reserve(points.size());
        for (Gpoint point : points)
        {
            coordinates.push_back(wirePoint(point));
        }
        writeVectors(coordinates, color == 0 ? 'E' : lineCode(type), output);
    }

    bool drawMarker(const Gpoint &center, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }

        const Gipoint point = wirePoint(center);
        writeVectors({point, point}, color == 0 ? 'E' : 'P', output);
        return true;
    }

    bool supportsDotBatch() const override { return true; }

    void drawDots(const std::vector<Gpoint> &positions, Gint color, std::string &output) override
    {
        if (color == 0)
        {
            for (Gpoint point : positions)
            {
                drawMarker(point, GMK_DOT, color, output);
            }
            return;
        }
        std::vector<Gipoint> coordinates;
        coordinates.reserve(positions.size() + 1);
        coordinates.push_back(wirePoint(positions.front()));
        for (Gpoint point : positions)
        {
            coordinates.push_back(wirePoint(point));
        }
        writeVectors(coordinates, 'P', output);
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform, std::string &output) override
    {
        gks::plotIndexedCells(array, transform, raster(), 1,
            [&](const std::vector<Gpoint> &span, Gint index) {
                polyline(span, GLN_SOLID, index - 1, output, 1);
            },
            [&](Gpoint point, Gint index) { drawMarker(point, GMK_DOT, index - 1, output); },
            [](Gint index) { return index == 0 ? 1 : 2; });
    }

private:
    Gipoint raster() const { return {gks::tek402xWidth, rows * gks::tek402xCellHeight}; }

    Gipoint wirePoint(Gpoint point) const
    {
        const Gipoint dimensions = raster();
        return {static_cast<Gint>(std::round(std::clamp(point.x, 0.0f, dimensions.x - 1.0f))),
            static_cast<Gint>(std::round(std::clamp(point.y, 0.0f, dimensions.y - 1.0f)))};
    }

    void selectLine(char type, std::string &output)
    {
        if (line.select(type))
        {
            output += "!LIN ";
            output.push_back(type);
            output.push_back('\r');
        }
    }

    void writeVectors(const std::vector<Gipoint> &points, char lineType, std::string &output)
    {
        std::optional<Gipoint> previous;
        if (beam.current())
        {
            previous = Gipoint{(*beam.current())[0], (*beam.current())[1]};
        }
        const std::optional<std::string> command = gks::encodeTek402xVectors(
            points, '!', previous, vectorLineBytes);
        if (command)
        {
            selectLine(lineType, output);
            output += *command;
            beam.select({points.back().x, points.back().y});
        }
    }

    Gint rows;
    gks::TerminalAttribute<char> line;
    gks::TerminalAttribute<std::array<Gint, 2>> beam;
};

bool readOption(std::string_view &address, std::string_view prefix, Gint &value)
{
    address.remove_prefix(prefix.size());
    const std::size_t end = address.find(':');
    if (end == std::string_view::npos)
    {
        return false;
    }
    const char *const last = address.data() + end;
    const std::from_chars_result parsed = std::from_chars(address.data(), last, value);
    address.remove_prefix(end + 1);
    return parsed.ec == std::errc{} && parsed.ptr == last;
}
}

std::unique_ptr<gks::Workstation> gks::openTek4025(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }

    std::string_view address{connection};
    Gint rows = tek4025DefaultRows;
    // Graphics require installed memory option 23, 24, 25, or 26. These
    // options affect available glyph storage, not the size of a cell.
    if (address.substr(0, 7) == "memory=")
    {
        Gint option = 0;
        if (!readOption(address, "memory=", option) || option < 23 || option > 26)
        {
            return nullptr;
        }
    }
    if (address.substr(0, 5) == "rows=" && (!readOption(address, "rows=", rows) ||
        rows < 2 || rows > maximumWorkspaceRows))
    {
        return nullptr;
    }
    if (address.empty())
    {
        return nullptr;
    }

    return openCharacterTerminal(openTerminalByteStream(address.data()),
        std::make_unique<Tek402xProtocol>(rows), Gipoint{tek402xWidth, rows * tek402xCellHeight});
}
