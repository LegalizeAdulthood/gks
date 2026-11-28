#include <gks/character_terminal.h>
#include <gks/hp2648a.h>
#include <gks/hp_graphics.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace
{
constexpr std::string_view readCursor = "\x1b*s4^\x11";

bool readDecimal(std::string_view &report, int &value)
{
    const std::size_t comma = report.find(',');
    std::string_view field = report.substr(0, comma);
    if (!field.empty() && field.front() == '+')
    {
        field.remove_prefix(1);
    }
    if (field.empty())
    {
        return false;
    }
    const char *end = field.data() + field.size();
    const std::from_chars_result parsed = std::from_chars(field.data(), end, value);
    report.remove_prefix(comma == std::string_view::npos ? report.size() : comma + 1);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

class Hp2648aProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override
    {
        output.append(gks::hp::showGraphics);
    }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        graphicsInput = gks::usesGraphicsCursor(prompt.function);
        stroke = prompt.function == GFN_REQUEST_STROKE;
        trigger = false;
        if (graphicsInput)
        {
            output.append("\x1b*dK");
            output.append(readCursor);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (!graphicsInput)
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (trigger)
        {
            trigger = false;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        bytes.erase(0, bytes.find_first_not_of("\x04\n\r"));
        if (!bytes.empty() && (bytes.front() == '\x03' || bytes.front() == '\x1b'))
        {
            return gks::decodeTerminalKey(bytes);
        }
        const std::size_t end = bytes.find_first_of("\r\n\x04");
        if (end == std::string::npos)
        {
            return std::nullopt;
        }
        std::string_view report(bytes.data(), end);
        int x = 0;
        int y = 0;
        int key = 0;
        if (!readDecimal(report, x) || !readDecimal(report, y) ||
            !readDecimal(report, key) || !report.empty() ||
            x < 0 || x >= gks::hp2648aWidth || y < 0 || y >= gks::hp2648aHeight ||
            key < 0 || key > 127)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        bytes.erase(0, end + 1);
        if (key == 3 || key == 27)
        {
            return InputEvent{InputEventKind::Break, {}};
        }
        trigger = !stroke || key == '\r' || key == '.';
        if (!trigger)
        {
            output.append(readCursor);
        }
        return InputEvent{InputEventKind::Position,
            {static_cast<Gfloat>(x), static_cast<Gfloat>(y)}};
    }

    void endInput(std::string &output) override
    {
        if (graphicsInput)
        {
            // This also cancels a pending read and leaves graphics memory intact.
            output.append("\x1b*dL");
        }
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return raster.read(upperLeft, dimensions, colors, stride);
    }

    void outputCompleted(bool written) override
    {
        raster.outputCompleted(written);
        resetAttributes(written);
    }

    void resetAttributes(bool written)
    {
        drawingColor.outputCompleted(written);
        vectorPattern.outputCompleted(written);
        textSize.outputCompleted(written);
    }

    void resynchronize(std::string &output) override
    {
        open(output);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        raster.invalidate();
        appendVector(devicePoints, lineType, colorIndex, output);
    }

    void appendVector(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output)
    {
        selectVectorSettings(colorIndex, linePattern(lineType), output);

        // ASCII absolute plotting. Lift the pen for the first position.
        output.append("\x1b*pfa");
        appendPosition(devicePoints.front(), output);
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.push_back(' ');
            appendPosition(devicePoints[i], output);
        }
        output.push_back('Z');

    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }

        raster.invalidate();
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
            raster.invalidate();
            std::string parameters;
            selectDrawingColor(text.colorIndex, parameters);
            selectSolidAreaPattern(parameters);
            const char labelSize = static_cast<char>('0' + static_cast<int>(size));
            if (textSize.select(labelSize))
            {
                parameters.push_back(labelSize);
                parameters.append("m1np1q");
            }
            appendModeCommand(parameters, *output);
            output->append("\x1b*pfa");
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
        raster.clear();
        resetAttributes(false);
        output.append(gks::hp::clearGraphics);
    }

    void close(std::string &output) override
    {
        output.append(gks::hp::hideGraphics);
    }

private:
    mutable gks::TerminalRasterShadow raster{gks::hp2648aWidth, gks::hp2648aHeight};
    static constexpr int bottomRow = gks::hp2648aHeight - 1;

    void selectDrawingColor(Gint colorIndex, std::string &parameters) const
    {
        const char mode = colorIndex == 0 ? '1' : '2';
        if (drawingColor.select(mode))
        {
            parameters.push_back(mode);
            parameters.push_back('a');
        }
    }

    void selectSolidAreaPattern(std::string &parameters) const
    {
        if (vectorPattern.select('1'))
        {
            parameters.append("1b");
        }
    }

    static void appendModeCommand(std::string &parameters, std::string &output)
    {
        if (!parameters.empty())
        {
            parameters.back() = static_cast<char>(parameters.back() - 'a' + 'A');
            output.append("\x1b*m");
            output.append(parameters);
        }
    }

    void selectVectorSettings(Gint colorIndex, char pattern, std::string &output)
    {
        std::string parameters;
        selectDrawingColor(colorIndex, parameters);
        if (vectorPattern.select(pattern))
        {
            parameters.push_back(pattern);
            parameters.push_back('b');
        }
        appendModeCommand(parameters, output);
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
            output.append("\x1b*m");
            selectDrawingColor(color, output);
            selectSolidAreaPattern(output);
            appendPosition(lower, output);
            output.push_back(' ');
            appendPosition(upper, output);
            output.push_back('E');
        }
        else if (cell.width() > 1 || cell.height() > 1)
        {
            appendVector({lower, upper}, GLN_SOLID, color, output);
        }
        else
        {
            appendDot(lower, color, output);
        }
        raster.fill(cell.left, bottomRow - cell.bottom + 1, cell.right,
            bottomRow - cell.top + 1, color == 0 ? 0 : 1);
    }

    void appendDot(const Gpoint &point, Gint colorIndex, std::string &output)
    {
        selectVectorSettings(colorIndex, '1', output);
        output.append("\x1b*pfa");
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

    mutable gks::TerminalAttribute<char> drawingColor;
    mutable gks::TerminalAttribute<char> vectorPattern;
    mutable gks::TerminalAttribute<char> textSize;
    bool graphicsInput = false;
    bool stroke = false;
    bool trigger = false;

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
    return openHp2648aWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openHp2648aWithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Hp2648aProtocol>());
}
