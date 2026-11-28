#include <gks/character_terminal.h>
#include <gks/whizzard.h>
#include <gks/whizzard_wire.h>

#include <array>
#include <cmath>
#include <initializer_list>

namespace
{
using namespace gks::whizzard;

void command(std::string &output, std::initializer_list<unsigned> groups)
{
    std::string payload;
    for (unsigned group : groups)
    {
        appendGroup(payload, group);
    }
    appendCommand(output, payload);
}

void appendGroups(std::string &payload, std::initializer_list<unsigned> groups)
{
    for (unsigned group : groups)
    {
        appendGroup(payload, group);
    }
}

std::uint16_t dashPattern(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DASHED: return 0xf0f0;
    case GLN_DOTTED: return 0x8888;
    case GLN_DASHDOT: return 0xe8e8;
    default: return 0xffff;
    }
}

class WhizzardProtocol : public gks::TerminalProtocol
{
public:
    explicit WhizzardProtocol(gks::WhizzardGeometry geometry) : geometry(geometry) {}

    void open(std::string &output) override
    {
        resynchronize(output);
        clear(output);
    }

    void resynchronize(std::string &output) override
    {
        output += terminalMode;
        command(output, {4, 0x3e, 0x1f, 2, 0x3e, 1, 1, 0x3e, 0x1d, 0});
    }

    void clear(std::string &output) override
    {
        // Deleting the display list also discards inserted drawing attributes.
        drawColor = {};
        dashEnabled = {};
        pattern = {};
        markerGlyph = {};
        std::string payload;
        appendGroup(payload, 7);
        if (background.select(colors[0]))
        {
            appendGroups(payload, {0x3e, 0x1a, static_cast<unsigned>(colors[0])});
        }
        appendGroups(payload, {0x3e, 0x18});
        appendCommand(output, payload);
    }

    void close(std::string &output) override
    {
        command(output, {4});
    }

    void outputCompleted(bool written) override
    {
        drawColor.outputCompleted(written);
        dashEnabled.outputCompleted(written);
        pattern.outputCompleted(written);
        background.outputCompleted(written);
        markerGlyph.outputCompleted(written);
    }

    void setColor(Gint index, const Gcobundl &color, [[maybe_unused]] std::string &output) override
    {
        colors[index] = static_cast<Gint>(gks::realizeWhizzardColor(color).green);
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType, Gint colorIndex,
        std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        std::string payload;
        selectAttributes(payload, lineType, colorIndex);
        appendVectorPoint(payload, 0x10, points.front());
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendVectorPoint(payload, 0x11, points[i]);
        }
        appendCommand(output, payload);
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint colorIndex, std::string &output) override
    {
        char glyph;
        switch (type)
        {
        case GMK_PLUS: glyph = '+'; break;
        case GMK_STAR: glyph = '*'; break;
        default: return false;
        }

        std::string payload;
        selectAttributes(payload, GLN_SOLID, colorIndex);
        if (markerGlyph.select(glyph))
        {
            // Set Marker carries the glyph as seven-bit ASCII.
            appendGroups(payload, {0x3e, 0x0a, 0});
            payload += glyph;
        }
        // Absolute marker position with the connecting vector disabled.
        appendGroups(payload, {0x1c, 0});
        appendPosition(payload, point);
        appendCommand(output, payload);
        return true;
    }

private:
    void appendVectorPoint(std::string &payload, unsigned opcode, Gpoint point) const
    {
        appendGroup(payload, opcode);
        appendPosition(payload, point);
    }

    void appendPosition(std::string &payload, Gpoint point) const
    {
        const Gipoint address = geometry.vectorAddress(point);
        appendCoordinate(payload, static_cast<unsigned>(address.x));
        appendCoordinate(payload, static_cast<unsigned>(address.y));
    }

    void selectAttributes(std::string &payload, Gint lineType, Gint colorIndex) const
    {
        const Gint intensity = colors[colorIndex];
        if (drawColor.select(intensity))
        {
            appendGroups(payload, {0x0b, static_cast<unsigned>(intensity)});
        }
        const bool dashed = lineType != GLN_SOLID;
        if (dashEnabled.select(dashed))
        {
            appendGroups(payload, {0x0b, dashed ? 0x29u : 0x28u});
        }
        if (dashed)
        {
            const std::uint16_t desired = dashPattern(lineType);
            if (pattern.select(desired))
            {
                appendGroups(payload, {0x0c, 0x20u | (desired >> 12)});
                appendCoordinate(payload, desired);
            }
        }
    }

    const gks::WhizzardGeometry geometry;
    std::array<Gint, 2> colors{0, 1};
    mutable gks::TerminalAttribute<Gint> drawColor;
    mutable gks::TerminalAttribute<bool> dashEnabled;
    mutable gks::TerminalAttribute<std::uint16_t> pattern;
    gks::TerminalAttribute<Gint> background;
    gks::TerminalAttribute<char> markerGlyph;
};
}

Gcobundl gks::realizeWhizzardColor(const Gcobundl &color)
{
    const Gfloat luminance = 0.2126f * color.red + 0.7152f * color.green + 0.0722f * color.blue;
    const Gfloat level = luminance >= 0.5f ? 1.0f : 0.0f;
    return {level, level, level};
}

Gipoint gks::WhizzardGeometry::vectorAddress(Gpoint point) const
{
    return {(static_cast<Gint>(std::lround(point.x)) - width / 2) * pitch,
        (static_cast<Gint>(std::lround(point.y)) - height / 2) * pitch};
}

std::unique_ptr<gks::Workstation> gks::openWhizzard(const Gconn *connection)
{
    return openWhizzardWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openWhizzard1280(const Gconn *connection)
{
    return openWhizzardWithSink(openTerminalByteStream(connection), whizzard1280);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardWithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, WhizzardGeometry geometry)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<WhizzardProtocol>(geometry));
}
