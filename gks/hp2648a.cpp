#include <gks/character_terminal.h>
#include <gks/hp2648a.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>

#include <algorithm>
#include <cmath>

namespace
{
class Hp2648aProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override
    {
        output.append("\x1b*dC");
    }

    void resynchronize(std::string &output) override
    {
        open(output);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output) override
    {
        const char pattern = linePattern(lineType);
        appendDrawingMode(colorIndex, output);
        output.push_back(pattern);
        output.push_back('B');

        // ASCII absolute plotting. Lift the pen for the first position.
        output.append("\x1b*pfa");
        appendPosition(devicePoints.front(), output);
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.push_back(' ');
            appendPosition(devicePoints[i], output);
        }
        output.push_back('Z');
        if (pattern != '1')
        {
            output.append("\x1b*m1B");
        }
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }

        appendDot(deviceCenter, colorIndex, output);
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }

        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(
            transform, clip, scale, gks::hp2648aWidth, gks::hp2648aHeight);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                    array.cellRectangle(column, row), transform, scale, bottomRow, bounds);
                if (cell)
                {
                    appendCell(*cell, array.colorAt(column, row), output);
                }
            }
        }
    }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        constexpr Gfloat glyphHeight = 7.0f;
        constexpr Gfloat cellWidth = 7.0f;
        constexpr Gfloat cellHeight = 10.0f;
        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat cellScale = text.up.y * scale / glyphHeight;
        const Gfloat size = std::round(cellScale);
        if (!supportsLabel(text) || !(size >= 1 && size <= 8)
            || std::abs(cellScale - size) > 0.0001f)
        {
            return false;
        }

        const Gfloat width = cellWidth * size * static_cast<Gfloat>(text.string.size());
        const Gfloat height = cellHeight * size;
        Gpoint origin = gks::mapWorkstationPoint(text.anchor, transform, scale);
        if (text.alignment.hor == GAH_CENTER)
        {
            origin.x -= width / 2.0f;
        }
        else if (text.alignment.hor == GAH_RIGHT)
        {
            origin.x -= width;
        }
        origin = {std::round(origin.x), std::round(origin.y)};
        const auto toNdc = [&](Gfloat x, Gfloat y) -> Gpoint
        {
            return {transform.w.xmin + (x - transform.v.xmin) / scale,
                transform.w.ymin + (y - transform.v.ymin) / scale};
        };
        const Gpoint lower = toNdc(origin.x, origin.y);
        const Gpoint upper = toNdc(origin.x + width, origin.y + height);
        if (!containsLabel(transform.w, lower, upper)
            || (text.clip && !containsLabel(*text.clip, lower, upper)))
        {
            return false;
        }

        extent = {{upper.x, lower.y}, lower, {upper.x, lower.y}, upper, {lower.x, upper.y}};
        if (output)
        {
            appendDrawingMode(text.colorIndex, *output);
            output->append("1b");
            output->push_back(static_cast<char>('0' + static_cast<int>(size)));
            output->append("m1np1Q\x1b*pfa");
            appendPosition(origin, *output);
            output->append("Z\x1b*l");
            output->append(text.string);
            output->push_back('\r');
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool supportsVectorFill() const override { return true; }

    Gflinter realizeFillInterior([[maybe_unused]] Gflinter interior) const override
    {
        return GHOLLOW;
    }

    void clear(std::string &output) override
    {
        output.append("\x1b*dA");
    }

    void close(std::string &output) override
    {
        output.append("\x1b*dD");
    }

private:
    static constexpr int bottomRow = gks::hp2648aHeight - 1;

    static void appendDrawingMode(Gint colorIndex, std::string &output)
    {
        output.append(colorIndex == 0 ? "\x1b*m1a" : "\x1b*m2a");
    }

    void appendCell(const gks::CellPixelRect &cell, Gint color, std::string &output)
    {
        const Gpoint lower{static_cast<Gfloat>(cell.left),
            static_cast<Gfloat>(bottomRow - (cell.bottom - 1))};
        const Gpoint upper{static_cast<Gfloat>(cell.right - 1),
            static_cast<Gfloat>(bottomRow - cell.top)};

        if (cell.width() > 1 && cell.height() > 1)
        {
            // Absolute area fill accepts inclusive lower-left and upper-right dots.
            appendDrawingMode(color, output);
            output.append("1b");
            appendPosition(lower, output);
            output.push_back(' ');
            appendPosition(upper, output);
            output.push_back('E');
        }
        else if (cell.width() > 1 || cell.height() > 1)
        {
            polyline({lower, upper}, GLN_SOLID, color, output);
        }
        else
        {
            appendDot(lower, color, output);
        }
    }

    static void appendDot(const Gpoint &point, Gint colorIndex, std::string &output)
    {
        appendDrawingMode(colorIndex, output);
        output.append("1B\x1b*pfa");
        appendPosition(point, output);
        output.push_back('D');
    }

    static bool supportsLabel(const gks::Text &text)
    {
        return text.font.font == 1 && text.font.prec == GP_STRING
            && text.path == GTP_RIGHT && text.alignment.ver == GAV_BOTTOM
            && text.expansion == 1 && text.spacing == 0
            && text.up.x == 0 && text.base.y == 0 && text.base.x == text.up.y
            && !text.string.empty() && text.string.size() <= 80
            && std::all_of(text.string.begin(), text.string.end(),
                [](char character) { return character >= ' ' && character <= '~'; });
    }

    static bool containsLabel(const Glimit &bounds, const Gpoint &lower, const Gpoint &upper)
    {
        return lower.x >= bounds.xmin && upper.x <= bounds.xmax
            && lower.y >= bounds.ymin && upper.y <= bounds.ymax;
    }

    static char linePattern(Gint lineType)
    {
        // The 2647A pattern chart labels the presets listed in the 2648A guide.
        switch (lineType)
        {
        case GLN_DASHED: return '4';
        case GLN_DOTTED: return '7';
        case GLN_DASHDOT: return '8';
        default: return '1';
        }
    }

    static void appendPosition(const Gpoint &point, std::string &output)
    {
        output.append(std::to_string(std::lround(point.x)));
        output.push_back(',');
        output.append(std::to_string(std::lround(point.y)));
    }
};
}

std::unique_ptr<gks::Workstation> gks::openHp2648a(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<Hp2648aProtocol>());
}
