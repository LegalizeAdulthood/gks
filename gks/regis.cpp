#include <gks/character_terminal.h>
#include <gks/regis.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>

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
        raster.outputCompleted(written);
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
        raster.clear();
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
        raster.invalidate();
        appendVector(points, lineType, colorIndex, output);
    }

    void appendVector(const std::vector<Gpoint> &points, Gint lineType,
        Gint colorIndex, std::string &output) const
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

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        constexpr Gfloat cellWidth = 9.0f;
        constexpr Gfloat cellHeight = 10.0f;
        const Gfloat scale = gks::workstationScale(transform);
        if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
            || text.alignment.ver != GAV_BOTTOM || text.expansion != 1 || text.spacing != 0
            || text.up.x != 0 || text.base.y != 0 || text.base.x != text.up.y
            || std::abs(text.up.y * scale - cellHeight) > 0.0001f
            || text.string.empty() || text.string.size() > 80
            || !std::all_of(text.string.begin(), text.string.end(),
                [](char character) { return character >= ' ' && character <= '~'; }))
        {
            return false;
        }

        Gpoint origin = gks::mapWorkstationPoint(text.anchor, transform, scale);
        const Gfloat width = static_cast<Gfloat>(text.string.size()) * cellWidth;
        if (text.alignment.hor == GAH_CENTER)
        {
            origin.x -= width / 2;
        }
        else if (text.alignment.hor == GAH_RIGHT)
        {
            origin.x -= width;
        }
        origin = {std::round(origin.x), std::round(origin.y)};
        const auto toNdc = [&](Gfloat x, Gfloat y) -> Gpoint {
            return {transform.w.xmin + (x - transform.v.xmin) / scale,
                transform.w.ymin + (y - transform.v.ymin) / scale};
        };
        const Gpoint lower = toNdc(origin.x, origin.y);
        const Gpoint upper = toNdc(origin.x + width, origin.y + cellHeight);
        const auto contains = [&](const Glimit &bounds) {
            return lower.x >= bounds.xmin && upper.x <= bounds.xmax
                && lower.y >= bounds.ymin && upper.y <= bounds.ymax;
        };
        if (!contains(transform.w) || (text.clip && !contains(*text.clip)))
        {
            return false;
        }
        extent = {{upper.x, lower.y}, lower, {upper.x, lower.y}, upper, {lower.x, upper.y}};
        if (output)
        {
            raster.invalidate();
            output->append(enterRegis);
            selectIntensity(text.colorIndex, *output);
            selectPattern(GLN_SOLID, *output);
            *output += 'P';
            appendPosition({origin.x, origin.y + cellHeight - 1}, *output);
            output->append("T(S1,D0,I0)\"");
            for (char character : text.string)
            {
                *output += character;
                if (character == '"')
                {
                    *output += character;
                }
            }
            *output += '"';
            output->append(leaveRegis);
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }
    bool supportsVectorFill() const override { return true; }
    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return raster.read(upperLeft, dimensions, colors, stride);
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        constexpr Gint bottomRow = gks::vt125Height - 1;
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(
            transform, clip, scale, gks::vt125Width, gks::vt125Height);
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                    array.cellRectangle(column, row), transform, scale, bottomRow, bounds);
                if (!cell)
                {
                    continue;
                }
                const Gint color = array.colorAt(column, row);
                for (Gint scanline = cell->top; scanline < cell->bottom; ++scanline)
                {
                    const Gfloat y = static_cast<Gfloat>(bottomRow - scanline);
                    appendVector({{static_cast<Gfloat>(cell->left), y},
                        {static_cast<Gfloat>(cell->right - 1), y}}, GLN_SOLID, color, output);
                }
                raster.fill(cell->left, bottomRow - cell->bottom + 1, cell->right,
                    bottomRow - cell->top + 1, color);
            }
        }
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

    mutable gks::TerminalRasterShadow raster{gks::vt125Width, gks::vt125Height};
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
