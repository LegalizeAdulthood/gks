#include <gks/hpgl.h>
#include <gks/terminal_stroke.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>

#include <thread>
#include <utility>

namespace
{
bool inside(Gpoint point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

void appendDecimal(Gfloat value, std::string &output)
{
    char digits[32]{};
    const std::to_chars_result result =
        std::to_chars(digits, digits + sizeof(digits), value, std::chars_format::fixed, 4);
    output.append(digits, result.ptr);
}

struct HpglLabel
{
    Gpoint origin;
    std::array<Gint, 2> size;
};

std::optional<HpglLabel> realizeLabel(const gks::Text &text, const Gtran &transform,
    Gipoint plotter, Gextent &extent)
{
    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat height = text.up.y * scale;
    if (!(scale > 0) || !(height >= 2 && height < 32000)
        || text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.alignment.ver != GAV_BOTTOM || text.expansion != 1 || text.spacing != 0
        || text.up.x != 0 || text.base.y != 0 || !(text.base.x > 0)
        || text.string.empty() || text.string.size() > 128
        || !std::all_of(text.string.begin(), text.string.end(),
            [](char value) { return value >= ' ' && value <= '~'; }))
    {
        return std::nullopt;
    }
    const Gint characterWidth = std::lround(height * 0.6f);
    const Gint characterHeight = std::lround(height);
    const Gfloat advance = text.string.size() * characterWidth * 1.5f;
    const Gfloat aligned = text.alignment.hor == GAH_CENTER ? advance / 2
        : (text.alignment.hor == GAH_RIGHT ? advance : 0);
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint origin{std::round(anchor.x - aligned), std::round(anchor.y)};
    const Gpoint upper{origin.x + advance, origin.y + characterHeight};
    const Glimit paper{0, plotter.x - 1.0f, 0, plotter.y - 1.0f};
    if (!inside(origin, paper) || !inside(upper, paper))
    {
        return std::nullopt;
    }
    const auto world = [&](Gpoint point) {
        return Gpoint{transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
    };
    const Gpoint a = world(origin);
    const Gpoint b = world(upper);
    if (!inside(a, transform.w) || !inside(b, transform.w)
        || (text.clip && (!inside(a, *text.clip) || !inside(b, *text.clip))))
    {
        return std::nullopt;
    }
    const Gpoint right{b.x, a.y};
    extent = {right, a, right, b, {a.x, b.y}};
    return HpglLabel{origin, {characterWidth, characterHeight}};
}

Gint closestPen(const Gcobundl &color)
{
    Gint best = 1;
    Gfloat smallest = 4;
    for (Gint slot = 1; slot < static_cast<Gint>(gks::hpglColors.size()); ++slot)
    {
        const Gcobundl ink = gks::hpglColors[slot];
        const Gfloat red = ink.red - color.red;
        const Gfloat green = ink.green - color.green;
        const Gfloat blue = ink.blue - color.blue;
        const Gfloat distance = red * red + green * green + blue * blue;
        if (distance < smallest)
        {
            best = slot;
            smallest = distance;
        }
    }
    return best;
}

// ESC . B reports free space on the RS-232 transport, outside HP-GL.
class BufferedHpglSink : public gks::TerminalByteSink
{
public:
    explicit BufferedHpglSink(std::unique_ptr<gks::TerminalByteSink> sink)
        : sink(std::move(sink)) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (credit == 0 && !waitForCredit())
        {
            return {0, true};
        }
        const std::size_t count = std::min(credit, bytes.size());
        const gks::TerminalWriteResult result = sink->writeSome(bytes.substr(0, count));
        if (result.count > count)
        {
            return {0, true};
        }
        credit -= result.count;
        return result;
    }

private:
    using Clock = std::chrono::steady_clock;

    bool waitForCredit()
    {
        const Clock::time_point deadline = Clock::now() + std::chrono::seconds(3);
        while (Clock::now() < deadline)
        {
            if (!gks::writeTerminalBytes(*sink, "\x1b.B"))
            {
                return false;
            }
            const std::optional<std::size_t> available = readCredit(deadline);
            if (!available)
            {
                return false;
            }
            if (*available != 0)
            {
                credit = *available;
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    std::optional<std::size_t> readCredit(Clock::time_point deadline)
    {
        char digits[4]{};
        std::size_t count = 0;
        while (Clock::now() < deadline)
        {
            char value = 0;
            const gks::TerminalReadResult result = sink->readSome(&value, 1);
            if (result.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (result.status != gks::TerminalReadStatus::Data || result.count != 1)
            {
                return std::nullopt;
            }
            if (value == '\r')
            {
                std::size_t available = 0;
                const std::from_chars_result parsed = std::from_chars(digits, digits + count, available);
                if (parsed.ec == std::errc{} && parsed.ptr == digits + count && available <= 1024)
                {
                    return available;
                }
                return std::nullopt;
            }
            if (value < '0' || value > '9' || count == sizeof(digits))
            {
                return std::nullopt;
            }
            digits[count++] = value;
        }
        return std::nullopt;
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    std::size_t credit = 0;
};

class HpglProtocol : public gks::TerminalProtocol
{
public:
    HpglProtocol(Gipoint size, bool automaticFeed) : size(size), automaticFeed(automaticFeed) {}

    void open(std::string &output) override
    {
        output.append("IN;PU;PA;");
        linePattern.select(0);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        if (devicePoints.size() < 2 || !preparePen(colorIndex, output))
        {
            return;
        }
        selectPattern(lineType, output);
        movePen(devicePoints.front(), output);
        output.append("PD");
        appendPoint(devicePoints[1], output);
        for (std::size_t index = 2; index < devicePoints.size(); ++index)
        {
            // Keep coordinate lists short without lifting the pen between them.
            output.append((index - 1) % 16 == 0 ? ";PA" : ",");
            appendPoint(devicePoints[index], output);
        }
        output.append(";PU;");
        penPosition.select(encodedPoint(devicePoints.back()));
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index > 0 && index < static_cast<Gint>(inkSlots.size()))
        {
            inkSlots[index] = closestPen(color);
        }
    }

    bool drawMarker(const Gpoint &point, Gint marker, Gint color, std::string &output) override
    {
        return drawScaledMarker(point, marker, color, gks::nominalMarkerRadius, output);
    }

    bool drawScaledMarker(const Gpoint &point, Gint marker, Gint color, Gfloat radius,
        std::string &output) override
    {
        if (marker != GMK_DOT && marker != GMK_CIRCLE)
        {
            return false;
        }
        if (!preparePen(color, output))
        {
            return true;
        }
        selectPattern(GLN_SOLID, output);
        movePen(point, output);
        if (marker == GMK_DOT)
        {
            output.append("PD;PU;");
        }
        else
        {
            output.append("CI").append(std::to_string(std::lround(radius))).push_back(';');
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<HpglLabel> label = realizeLabel(text, transform, size, extent);
        if (!label)
        {
            return false;
        }
        if (output && preparePen(text.colorIndex, *output))
        {
            if (labelDirection.select(true))
            {
                output->append("DI1,0;");
            }
            if (labelSize.select(label->size))
            {
                output->append("SI");
                appendDecimal(label->size[0] / 400.0f, *output);
                output->push_back(',');
                appendDecimal(label->size[1] / 400.0f, *output);
                output->push_back(';');
            }
            movePen(label->origin, *output);
            output->append("LB").append(text.string).push_back('\x03');
            output->append("PU;");
            penPosition = {};
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        if (area.colorIndex <= 0)
        {
            return true;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return true;
        }
        if (gks::isAxisAlignedRectangle(area.points)
            && std::all_of(area.points.begin(), area.points.end(), [&](Gpoint point) {
                return inside(point, transform.w) && (!area.clip || inside(point, *area.clip));
            }))
        {
            shadeRectangle(area, transform, scale, output);
            return true;
        }
        Glimit clip = transform.w;
        if (area.clip)
        {
            clip = {std::max(clip.xmin, area.clip->xmin), std::min(clip.xmax, area.clip->xmax),
                std::max(clip.ymin, area.clip->ymin), std::min(clip.ymax, area.clip->ymax)};
        }
        gks::forEachFillSpan(area.points, transform, &clip, [&](const std::vector<Gpoint> &span) {
            gks::forEachClippedPolyline(span, clip, [&](const std::vector<Gpoint> &clipped) {
                polyline({gks::mapWorkstationPoint(clipped.front(), transform, scale),
                    gks::mapWorkstationPoint(clipped.back(), transform, scale)},
                    GLN_SOLID, area.colorIndex, output, 1);
            });
        }, gks::hpglNibUnits);
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        std::optional<gks::CellPixelRect> run;
        Gint runColor = 0;
        const auto flush = [&] {
            if (run && runColor != 0)
            {
                plotCell(*run, runColor, output);
            }
        };
        gks::forEachRasterCell(array, transform, size, [&](gks::CellPixelRect cell, Gint color) {
            if (run && color == runColor && cell.top == run->top && cell.bottom == run->bottom
                && (cell.left == run->right || cell.right == run->left))
            {
                run->left = std::min(cell.left, run->left);
                run->right = std::max(cell.right, run->right);
                return;
            }
            flush();
            run = cell;
            runColor = color;
        });
        flush();
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        constexpr Gint nib = gks::hpglNibUnits;
        return gks::strokeTerminalPolyline(points, transform, lineType,
            width * nib, clip, size, gks::hpglMaxWidth * nib, [&](const gks::CellPixelRect &span) {
                const Gint row = size.y - 1 - span.top;
                if (row % nib == 0)
                {
                    const Gfloat y = static_cast<Gfloat>(row);
                    polyline({{static_cast<Gfloat>(span.left), y},
                        {static_cast<Gfloat>(span.right - 1), y}}, GLN_SOLID, color, output, 1);
                }
            }, nib);
    }

    void outputCompleted(bool written) override
    {
        selectedPen.outputCompleted(written);
        linePattern.outputCompleted(written);
        labelDirection.outputCompleted(written);
        labelSize.outputCompleted(written);
        solidFill.outputCompleted(written);
        penPosition.outputCompleted(written);
        outputLost = !written;
        if (written)
        {
            hasInk = queuedInk || (hasInk && !queuedAdvance);
        }
        queuedInk = false;
        queuedAdvance = false;
    }

    bool canWrite() const override { return !outputLost; }
    bool canClear() const override { return canWrite() && (!hasInk || automaticFeed); }

    void clear(std::string &output) override
    {
        if (queuedInk)
        {
            output.clear();
            resetAttributes();
            open(output);
        }
        if (hasInk)
        {
            output.append("PU;AF;");
            resetAttributes();
            queuedAdvance = true;
        }
    }
    void close(std::string &output) override { output.append("PU;SP0;"); }
    // A truncated label has no safe in-band reset. Leave the stream alone.
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    void resetAttributes()
    {
        selectedPen = {};
        penPosition = {};
        linePattern = {};
        labelDirection = {};
        labelSize = {};
        solidFill = {};
        queuedInk = false;
    }

    void plotCell(const gks::CellPixelRect &cell, Gint color, std::string &output)
    {
        const Gint start = cell.top + std::min(gks::hpglNibUnits / 2, cell.height() / 2);
        for (Gint row = start; row < cell.bottom; row += gks::hpglNibUnits)
        {
            const Gfloat y = static_cast<Gfloat>(size.y - 1 - row);
            const Gpoint left{static_cast<Gfloat>(cell.left), y};
            if (cell.width() == 1)
            {
                drawMarker(left, GMK_DOT, color, output);
            }
            else
            {
                polyline({left, {static_cast<Gfloat>(cell.right - 1), y}},
                    GLN_SOLID, color, output, 1);
            }
        }
    }

    void shadeRectangle(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        std::string &output)
    {
        if (!preparePen(area.colorIndex, output))
        {
            return;
        }
        selectPattern(GLN_SOLID, output);
        if (solidFill.select(true))
        {
            output.append("FT1;PT");
            appendDecimal(gks::hpglNibUnits / 40.0f, output);
            output.push_back(';');
        }
        const Gpoint a = gks::mapWorkstationPoint(area.points[0], transform, scale);
        const Gpoint b = gks::mapWorkstationPoint(area.points[2], transform, scale);
        movePen({std::min(a.x, b.x), std::min(a.y, b.y)}, output);
        output.append("RA");
        appendPoint({std::max(a.x, b.x), std::max(a.y, b.y)}, output);
        output.push_back(';');
    }

    bool preparePen(Gint color, std::string &output) const
    {
        if (!canWrite() || color <= 0 || color >= static_cast<Gint>(inkSlots.size()))
        {
            return false;
        }
        queuedInk = true;
        const Gint slot = inkSlots[color];
        if (selectedPen.select(slot))
        {
            output.append("SP").append(std::to_string(slot)).push_back(';');
        }
        return true;
    }

    void selectPattern(Gint lineType, std::string &output)
    {
        Gint pattern = 0;
        switch (lineType)
        {
        case GLN_DOTTED: pattern = 1; break;
        case GLN_DASHED: pattern = 2; break;
        case GLN_DASHDOT: pattern = 4; break;
        }
        if (linePattern.select(pattern))
        {
            output.append("LT");
            if (pattern != 0)
            {
                output.append(std::to_string(pattern));
            }
            output.push_back(';');
        }
    }

    const Gipoint size;
    const bool automaticFeed;
    bool outputLost = false;
    bool hasInk = false;
    bool queuedAdvance = false;
    mutable bool queuedInk = false;
    gks::TerminalAttribute<Gint> linePattern;
    gks::TerminalAttribute<bool> solidFill;
    mutable gks::TerminalAttribute<bool> labelDirection;
    mutable gks::TerminalAttribute<std::array<Gint, 2>> labelSize;
    std::array<Gint, gks::hpglColors.size()> inkSlots{0, 1, 2, 3, 4, 5, 6};
    mutable gks::TerminalAttribute<Gint> selectedPen;

    static std::array<Gint, 2> encodedPoint(Gpoint point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    static void appendPoint(Gpoint point, std::string &output)
    {
        const std::array<Gint, 2> coordinates = encodedPoint(point);
        output.append(std::to_string(coordinates[0]));
        output.push_back(',');
        output.append(std::to_string(coordinates[1]));
    }

    void movePen(Gpoint point, std::string &output) const
    {
        if (penPosition.select(encodedPoint(point)))
        {
            output.append("PA");
            appendPoint(point, output);
            output.push_back(';');
        }
    }

    mutable gks::TerminalAttribute<std::array<Gint, 2>> penPosition;
};
} // namespace

Gcobundl gks::realizeHpglInk(const Gcobundl &color)
{
    return hpglColors[closestPen(color)];
}

std::unique_ptr<gks::Workstation> gks::openHpgl(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    constexpr std::string_view feed = "feed=af:";
    const bool automaticFeed = std::string_view(connection).substr(0, feed.size()) == feed;
    if (automaticFeed)
    {
        connection += feed.size();
    }
    constexpr std::string_view prefix = "paper=";
    const std::string_view selection(connection);
    HpglPaper paper = HpglPaper::A;
    if (selection.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = selection.find(':');
        const std::string_view name = selection.substr(prefix.size(), separator - prefix.size());
        if (separator == std::string_view::npos)
        {
            return nullptr;
        }
        if (name == "A4") { paper = HpglPaper::A4; }
        else if (name == "B") { paper = HpglPaper::B; }
        else if (name == "A3") { paper = HpglPaper::A3; }
        else if (name != "A") { return nullptr; }
        connection += separator + 1;
    }
    constexpr std::string_view buffer = "buffer:";
    const bool checkBuffer = std::string_view(connection).substr(0, buffer.size()) == buffer;
    if (checkBuffer)
    {
        connection += buffer.size();
        constexpr std::string_view duplex = "duplex:";
        if (std::string_view(connection).substr(0, duplex.size()) != duplex)
        {
            return nullptr;
        }
    }
    return openHpglWithSink(openTerminalByteStream(connection), paper, automaticFeed, checkBuffer);
}

std::unique_ptr<gks::Workstation> gks::openHpglWithSink(
    std::unique_ptr<TerminalByteSink> sink, HpglPaper paper, bool automaticFeed, bool checkBuffer)
{
    if (checkBuffer)
    {
        if (!sink || !sink->supportsRead())
        {
            return nullptr;
        }
        sink = std::make_unique<BufferedHpglSink>(std::move(sink));
    }
    const Gipoint size = hpglRaster(paper);
    return openCharacterTerminal(std::move(sink), std::make_unique<HpglProtocol>(size, automaticFeed), size);
}
