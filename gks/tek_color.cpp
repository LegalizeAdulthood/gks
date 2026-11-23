#include <gks/character_terminal.h>
#include <gks/tek4105.h>
#include <gks/tek4205.h>

#include <algorithm>
#include <cmath>

namespace
{
void appendInteger(int value, std::string &output)
{
    // The upper groups carry six magnitude bits; the last also carries the sign.
    const int magnitude = std::abs(value);
    if (magnitude >= 1024)
    {
        output.push_back(static_cast<char>(0x40 | (magnitude >> 10)));
    }
    if (magnitude >= 16)
    {
        output.push_back(static_cast<char>(0x40 | ((magnitude >> 4) & 0x3f)));
    }
    output.push_back(static_cast<char>((value < 0 ? 0x20 : 0x30) | (magnitude & 0x0f)));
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

struct ColorCoordinates
{
    int first;
    int second;
    int third;
};

ColorCoordinates toTektronixHls(const Gcobundl &color)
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

ColorCoordinates toTektronixRgb(const Gcobundl &color)
{
    return {
        static_cast<int>(std::lround(color.red * 100.0)),
        static_cast<int>(std::lround(color.green * 100.0)),
        static_cast<int>(std::lround(color.blue * 100.0))
    };
}

struct TekColorProfile
{
    Gint width;
    Gint height;
    const Gcobundl *initialPalette;
    Gint colorCount;
    std::string_view initializeSurface;
    std::string_view setup;
    std::string_view restore;
    ColorCoordinates (*encodeColor)(const Gcobundl &color);
    bool strokeText;
};

constexpr TekColorProfile tek4105{
    gks::tek4105Width, gks::tek4105Height, gks::tek4105Colors.data(), gks::tek4105ColorCount,
    "", "", "", toTektronixHls, true
};

constexpr TekColorProfile tek4205{
    gks::tek4205Width, gks::tek4205Height, gks::tek4205Colors.data(), gks::tek4205ColorCount,
    // Give view 1 a four-bit surface and select RGB with opaque overlay.
    "\x1bRD14", "\x1bRC1\x1bTM110", "\x1bTM311", toTektronixRgb, false
};

class TekColorProtocol : public gks::TerminalProtocol
{
public:
    explicit TekColorProtocol(const TekColorProfile &profile)
        : profile(profile), palette(profile.initialPalette, profile.initialPalette + profile.colorCount)
    {
    }

    void open(std::string &output) override
    {
        configure(output, profile.initializeSurface);
    }

    void resynchronize(std::string &output) override
    {
        output.append("\x1f\x1f");
        if (usedPanel)
        {
            // Terminate a panel whose End Panel command may have been lost.
            output.append("\x1bLE");
        }
        configure(output, {});
    }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        Gint colorIndex, std::string &output) override
    {
        appendLineColor(colorIndex, output);
        output.append("\x1bLF");
        appendAddress(devicePoints.front(), output);
        appendDrawCommands(devicePoints, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        // The color terminals share these fixed-size marker definitions.
        Gint markerNumber;
        switch (type)
        {
        case GMK_DOT: markerNumber = 0; break;
        case GMK_PLUS: markerNumber = 2; break;
        case GMK_STAR: markerNumber = 3; break;
        case GMK_CIRCLE: markerNumber = 4; break;
        case GMK_DIAGONAL_CROSS: markerNumber = 5; break;
        default: return false;
        }
        appendLineColor(colorIndex, output);
        output.append("\x1bMM");
        appendInteger(markerNumber, output);
        output.append("\x1bLH");
        appendAddress(deviceCenter, output);
        return true;
    }

    bool supportsStrokeText() const override { return profile.strokeText; }

    bool fillTextContour(const std::vector<Gpoint> &devicePoints, Gint colorIndex,
        std::string &output) override
    {
        if (!profile.strokeText || colorIndex < 0 || colorIndex >= profile.colorCount)
        {
            return false;
        }

        appendLineColor(colorIndex, output);
        output.append("\x1bMP");
        // A nonpositive fill pattern selects a solid surface color.
        appendInteger(-colorIndex, output);
        output.append("\x1bLP");
        appendAddress(devicePoints.front(), output);
        appendInteger(0, output);
        appendDrawCommands(devicePoints, output);
        output.append("\x1bLE");
        usedPanel = true;
        return true;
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
        output.push_back('\x1f');
        output.append(profile.restore);
        output.append("\x1bLV1\x1b%!1");
    }

private:
    static void appendDrawCommands(const std::vector<Gpoint> &devicePoints, std::string &output)
    {
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.append("\x1bLG");
            appendAddress(devicePoints[i], output);
        }
    }

    static void appendLineColor(Gint colorIndex, std::string &output)
    {
        output.append("\x1bML");
        appendInteger(colorIndex, output);
    }

    void configure(std::string &output, std::string_view initializeSurface) const
    {
        output.append("\x1b%!0\x1bLV0");
        output.append(initializeSurface);
        output.append(profile.setup);
        output.append("\x1bRW");
        appendAddress({0.0f, 0.0f}, output);
        appendAddress({profile.width - 1.0f, profile.height - 1.0f}, output);
        output.append("\x1bMV0\x1bRA100");
        appendPalette(0, profile.colorCount, output);
    }

    void appendPalette(Gint first, Gint count, std::string &output) const
    {
        output.append("\x1bTG1");
        appendInteger(4 * count, output);
        for (Gint index = first; index < first + count; ++index)
        {
            const ColorCoordinates color = profile.encodeColor(palette[index]);
            appendInteger(index, output);
            appendInteger(color.first, output);
            appendInteger(color.second, output);
            appendInteger(color.third, output);
        }
    }

    const TekColorProfile &profile;
    std::vector<Gcobundl> palette;
    bool usedPanel = false;
};
std::unique_ptr<gks::Workstation> openTekColor(const Gconn *connection,
    const TekColorProfile &profile)
{
    return gks::openCharacterTerminal(gks::openTerminalByteStream(connection),
        std::make_unique<TekColorProtocol>(profile));
}
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4105(const Gconn *connection)
{
    return openTekColor(connection, tek4105);
}

std::unique_ptr<gks::Workstation> gks::openTek4205(const Gconn *connection)
{
    return openTekColor(connection, tek4205);
}
