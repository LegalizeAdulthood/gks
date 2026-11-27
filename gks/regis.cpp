#include <gks/character_terminal.h>
#include <gks/regis.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr std::string_view enterRegis = "\x1bP1p";
constexpr std::string_view leaveRegis = "\x1b\\";

std::string_view linePattern(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DASHED: return "11110000";
    case GLN_DOTTED: return "10001000";
    case GLN_DASHDOT: return "11101000";
    default: return "11111111";
    }
}

void appendPosition(const Gpoint &point, std::string &output)
{
    output += '[';
    output += std::to_string(std::lround(point.x));
    output += ',';
    output += std::to_string(2 * (gks::vt125Height - 1 - std::lround(point.y)));
    output += ']';
}

class RegisProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override
    {
        configure(output);
        clear(output);
    }

    void outputCompleted(bool written) override
    {
        intensity.outputCompleted(written);
        pattern.outputCompleted(written);
    }

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        const Gint desired = gks::vt125Intensity(color);
        if (palette[index] != desired)
        {
            palette[index] = desired;
            output.append(enterRegis);
            appendMapEntry(index, output);
            output.append(leaveRegis);
        }
    }
    void clear(std::string &output) override
    {
        output.append(enterRegis);
        output.append("S(E)");
        output.append(leaveRegis);
    }

    void resynchronize(std::string &output) override
    {
        output.append(leaveRegis);
        configure(output);
    }

    void close(std::string &output) override { output.append(leaveRegis); }

    void polyline(const std::vector<Gpoint> &points, Gint lineType,
        Gint colorIndex, std::string &output,
        [[maybe_unused]] Gfloat widthScale) override
    {
        output.append(enterRegis);
        selectIntensity(colorIndex, output);
        selectPattern(lineType, output);
        output += 'P';
        appendPosition(points.front(), output);
        output += 'V';
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            appendPosition(points[index], output);
        }
        output.append(leaveRegis);
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        polyline({point, point}, GLN_SOLID, colorIndex, output, 1.0f);
        return true;
    }

private:
    void selectPattern(Gint lineType, std::string &output) const
    {
        const std::string_view bits = linePattern(lineType);
        if (pattern.select(bits))
        {
            output.append("W(P");
            output.append(bits);
            output += ')';
        }
    }

    void appendMapEntry(Gint index, std::string &output) const
    {
        output.append("S(M" + std::to_string(index) + "(L" +
            std::to_string(palette[index] * 25) + "))");
    }

    void configure(std::string &output) const
    {
        output.append(enterRegis);
        for (Gint index = 0; index < static_cast<Gint>(palette.size()); ++index)
        {
            appendMapEntry(index, output);
        }
        output.append("S(A[0,0][767,479])S(I0)W(R)");
        output.append(leaveRegis);
    }

    void selectIntensity(Gint colorIndex, std::string &output) const
    {
        if (intensity.select(colorIndex))
        {
            output.append("W(I" + std::to_string(colorIndex) + ")");
        }
    }

    std::array<Gint, 4> palette{0, 3, 1, 2};
    mutable gks::TerminalAttribute<Gint> intensity;
    mutable gks::TerminalAttribute<std::string_view> pattern;
};
}

Gint gks::vt125Intensity(const Gcobundl &color)
{
    const Gfloat lightness = 0.2126f * color.red + 0.7152f * color.green + 0.0722f * color.blue;
    return std::clamp(static_cast<Gint>(lightness * 4.0f), 0, 3);
}

Gcobundl gks::realizeVT125Color(const Gcobundl &color)
{
    const Gfloat level = static_cast<Gfloat>(vt125Intensity(color)) / 3.0f;
    return {level, level, level};
}

std::unique_ptr<gks::Workstation> gks::openVT125(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<RegisProtocol>());
}
