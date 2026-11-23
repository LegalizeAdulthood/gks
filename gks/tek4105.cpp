#include <gks/character_terminal.h>
#include <gks/tek4105.h>

#include <algorithm>
#include <cmath>

namespace
{
void appendPositiveInteger(int value, std::string &output)
{
    // The upper groups carry six bits, and the last character carries four.
    if (value >= 1024)
    {
        output.push_back(static_cast<char>(0x40 | (value >> 10)));
    }
    if (value >= 16)
    {
        output.push_back(static_cast<char>(0x40 | ((value >> 4) & 0x3f)));
    }
    output.push_back(static_cast<char>(0x30 | (value & 0x0f)));
}

void appendAddress(const Gpoint &point, std::string &output)
{
    const int x = static_cast<int>(std::lround(point.x));
    const int y = static_cast<int>(std::lround(point.y));

    // Full XY address: high Y, extra precision bits, low Y, high X, low X.
    output.push_back(static_cast<char>(0x20 | (y >> 7)));
    output.push_back(static_cast<char>(0x60 | ((y & 3) << 2) | (x & 3)));
    output.push_back(static_cast<char>(0x60 | ((y >> 2) & 0x1f)));
    output.push_back(static_cast<char>(0x20 | (x >> 7)));
    output.push_back(static_cast<char>(0x40 | ((x >> 2) & 0x1f)));
}

struct HlsColor
{
    int hue;
    int lightness;
    int saturation;
};

HlsColor toTektronixHls(const Gcobundl &color)
{
    const double red = color.red;
    const double green = color.green;
    const double blue = color.blue;
    const double max = std::max({red, green, blue});
    const double min = std::min({red, green, blue});
    const double chroma = max - min;
    const double lightness = (max + min) / 2.0;
    const int lightnessPercent = static_cast<int>(std::lround(lightness * 100.0));
    if (chroma == 0.0)
    {
        return {0, lightnessPercent, 0};
    }

    // The Tektronix hue wheel starts at blue, then red and green.
    double sector = 0.0;
    if (max == blue)
    {
        sector = (red - green) / chroma;
    }
    else if (max == red)
    {
        sector = 2.0 + (green - blue) / chroma;
    }
    else
    {
        sector = 4.0 + (blue - red) / chroma;
    }
    const int hue = (static_cast<int>(std::lround(sector * 60.0)) + 360) % 360;
    const double saturation = chroma / (2.0 * std::min(lightness, 1.0 - lightness));
    return {hue, lightnessPercent, static_cast<int>(std::lround(saturation * 100.0))};
}

void appendColor(Gint index, const Gcobundl &color, std::string &output)
{
    const HlsColor hls = toTektronixHls(color);
    appendPositiveInteger(index, output);
    appendPositiveInteger(hls.hue, output);
    appendPositiveInteger(hls.lightness, output);
    appendPositiveInteger(hls.saturation, output);
}

class Tek4105Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override
    {
        output.append("\x1b%!0\x1bLV0\x1bRW");
        appendAddress({0.0f, 0.0f}, output);
        appendAddress({gks::tek4105Width - 1.0f, gks::tek4105Height - 1.0f}, output);
        output.append("\x1bMV0\x1bRA100");
        appendPalette(0, gks::tek4105ColorCount, output);
    }

    void resynchronize(std::string &output) override
    {
        output.append("\x1f\x1f");
        open(output);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        Gint colorIndex, std::string &output) override
    {
        output.append("\x1bML");
        appendPositiveInteger(colorIndex, output);
        output.append("\x1bLF");
        appendAddress(devicePoints.front(), output);
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.append("\x1bLG");
            appendAddress(devicePoints[i], output);
        }
    }

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        palette[index] = color;
        appendPalette(index, 1, output);
    }

    void clear(std::string &output) override
    {
        output.append("\x1b\x0c");
    }

    void close(std::string &output) override
    {
        output.append("\x1f\x1bLV1\x1b%!1");
    }

private:
    void appendPalette(Gint first, Gint count, std::string &output) const
    {
        output.append("\x1bTG1");
        appendPositiveInteger(4 * count, output);
        for (Gint index = first; index < first + count; ++index)
        {
            appendColor(index, palette[index], output);
        }
    }

    std::array<Gcobundl, gks::tek4105ColorCount> palette = gks::tek4105Colors;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4105(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<Tek4105Protocol>());
}
