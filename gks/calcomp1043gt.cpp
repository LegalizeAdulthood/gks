#include <gks/calcomp1043gt.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>
#include <gks/plotter_sheet.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <utility>

namespace
{
bool parseSheet(std::string_view &address, gks::Calcomp1043gtSheet &sheet)
{
    constexpr std::string_view prefix = "sheet=";
    if (address.substr(0, prefix.size()) != prefix)
    {
        return true;
    }
    address.remove_prefix(prefix.size());
    for (Gint *value : {&sheet.origin.x, &sheet.origin.y, &sheet.span.x,
        &sheet.span.y, &sheet.stepsPerInch})
    {
        const std::size_t comma = address.find(',');
        if (comma == std::string_view::npos)
        {
            return false;
        }
        const char *end = address.data() + comma;
        const std::from_chars_result parsed = std::from_chars(address.data(), end, *value);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
        {
            return false;
        }
        address.remove_prefix(comma + 1);
    }
    const std::size_t colon = address.find(':');
    const std::string_view orientation = address.substr(0, colon);
    if (colon == std::string_view::npos
        || (orientation != "landscape" && orientation != "portrait"))
    {
        return false;
    }
    sheet.landscape = orientation == "landscape";
    address.remove_prefix(colon + 1);
    return true;
}

bool isCapturePath(std::string_view address)
{
    if (address.empty() || address.substr(0, 7) == "duplex:")
    {
        return false;
    }

    const std::filesystem::path path(address);
#ifdef _WIN32
    std::string nativePrefix(address.substr(0, 4));
    std::replace(nativePrefix.begin(), nativePrefix.end(), '/', '\\');
    if (nativePrefix == R"(\\.\)" || nativePrefix == R"(\\?\)")
    {
        return false;
    }
    const std::string filename = path.filename().string();
    std::string device = filename.substr(0, filename.find('.'));
    const std::size_t lastCharacter = device.find_last_not_of(' ');
    if (lastCharacter != std::string::npos)
    {
        device.resize(lastCharacter + 1);
    }
    for (char &character : device)
    {
        if (character >= 'a' && character <= 'z')
        {
            character -= 'a' - 'A';
        }
    }
    const bool numberedDevice = device.size() == 4
        && (device.compare(0, 3, "COM") == 0 || device.compare(0, 3, "LPT") == 0)
        && device[3] >= '1' && device[3] <= '9';
    if (numberedDevice || device == "CON" || device == "AUX" || device == "PRN"
        || device == "NUL" || device == "CONIN$" || device == "CONOUT$")
    {
        return false;
    }
#endif

    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(path, error);
    return std::filesystem::is_regular_file(status)
        || status.type() == std::filesystem::file_type::not_found;
}

constexpr Gint pciRadix = 64;
constexpr Gint maxPciDelta = pciRadix * pciRadix * pciRadix - 1;

Gint signedDigitCount(Gint delta)
{
    const Gint magnitude = std::abs(delta);
    if (magnitude == 0)
    {
        return 0;
    }
    const Gint digits = magnitude < pciRadix ? 1 : (magnitude < pciRadix * pciRadix ? 2 : 3);
    return delta < 0 ? -digits : digits;
}

char *encodeMagnitude(char *digits, Gint count, Gint delta)
{
    Gint magnitude = std::abs(delta);
    char *end = digits + std::abs(count);
    for (char *digit = end; digit != digits; )
    {
        *--digit = static_cast<char>(magnitude % pciRadix);
        magnitude /= pciRadix;
    }
    return end;
}

void appendDelta(gks::CalcompPciRecords &records, Gint x, Gint y, std::string &output)
{
    // Oce 9800 RCF/Job Ticket Interface Reference Manual, pp. 160-161.
    // Rows and columns denote the signed digit counts of Y and X.
    static constexpr char opcodes[7][7] = {
        {0x13, 0x2B, 0x2F, 0x1F, 0x2E, 0x2A, 0x12},
        {0x33, 0x17, 0x3B, 0x23, 0x3A, 0x16, 0x32},
        {0x37, 0x3F, 0x1B, 0x27, 0x1A, 0x3E, 0x36},
        {0x1D, 0x21, 0x25, 0x00, 0x26, 0x22, 0x1E},
        {0x35, 0x3D, 0x19, 0x24, 0x18, 0x3C, 0x34},
        {0x31, 0x15, 0x39, 0x20, 0x38, 0x14, 0x30},
        {0x11, 0x29, 0x2D, 0x1C, 0x2C, 0x28, 0x10},
    };
    const Gint xCount = signedDigitCount(x);
    const Gint yCount = signedDigitCount(y);
    std::array<char, 7> command{opcodes[yCount + 3][xCount + 3]};
    char *end = encodeMagnitude(command.data() + 1, xCount, x);
    end = encodeMagnitude(end, yCount, y);
    records.append({command.data(), static_cast<std::size_t>(end - command.data())}, output);
}

class Calcomp1043gtProtocol : public gks::TerminalProtocol
{
public:
    explicit Calcomp1043gtProtocol(gks::Calcomp1043gtSheet sheet) : sheet(sheet) {}

    void open([[maybe_unused]] std::string &output) override {}

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat width) override
    {
        const Gipoint size = sheet.raster();
        const Glimit bounds{0, size.x - 1.0f, 0, size.y - 1.0f};
        gks::forEachClippedPolyline(devicePoints, bounds, [&](const std::vector<Gpoint> &clipped) {
            gks::forEachDashedPolyline(clipped, lineType,
                [&](const std::vector<Gpoint> &path) { drawPath(path, color, output); },
                static_cast<Gfloat>(nib()));
        });
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        const Gipoint size = sheet.raster();
        if (point.x >= 0 && point.x <= size.x - 1.0f
            && point.y >= 0 && point.y <= size.y - 1.0f && selectPen(color, output))
        {
            travelTo(point, output);
            lift(false, output);
            lift(true, output);
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        gks::plotIndexedCells(array, transform, sheet.raster(), nib(),
            [&](const std::vector<Gpoint> &path, Gint color) { drawPath(path, color, output); },
            [&](Gpoint point, Gint color) { drawMarker(point, GMK_DOT, color, output); });
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        if (area.colorIndex > 0)
        {
            gks::forEachPlotterFillSpan(area, transform, nib(), [&](const std::vector<Gpoint> &span) {
                polyline(span, GLN_SOLID, area.colorIndex, output, 1);
            });
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            sheet.raster(), nib(), 8,
            [&](const std::vector<Gpoint> &path) { drawPath(path, color, output); });
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index > 0 && index < static_cast<Gint>(slots.size()))
        {
            slots[index] = gks::nearestPlotterInk(color, gks::calcomp1043gtInks);
        }
    }

    void prepareUpdate(std::string &output) override
    {
        if (penUp.current() == false)
        {
            lift(true, output);
        }
        records.flush(output);
    }

    void outputCompleted(bool written) override
    {
        penUp.outputCompleted(written);
        position.outputCompleted(written);
        pen.outputCompleted(written);
        job.outputCompleted(written);
    }

    bool canWrite() const override { return job.canWrite(); }
    bool canClear() const override { return canWrite() && !job.marked(); }

    void clear(std::string &output) override
    {
        if (job.pending())
        {
            output.clear();
            records = {};
            penUp = {};
            position = {};
            pen = {};
            job.discard();
        }
    }

    void close(std::string &output) override
    {
        if (canWrite() && (job.marked() || job.pending()))
        {
            lift(true, output);
            records.flush(output);
            // The 906/PCI EndOfPlot code terminates the job's final record.
            records.append("\x0f", output);
            job.discard();
            job.advance();
        }
    }
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    Gint nib() const { return std::max(1, sheet.stepsPerInch / 100); }

    void drawPath(const std::vector<Gpoint> &devicePoints, Gint color, std::string &output)
    {
        if (devicePoints.size() < 2 || !selectPen(color, output))
        {
            return;
        }
        travelTo(devicePoints.front(), output);
        lift(false, output);
        for (std::size_t index = 1; index < devicePoints.size(); ++index)
        {
            moveTo(sheet.pciPoint(devicePoints[index]), output);
        }
    }

    using Position = std::array<Gint, 2>;

    bool selectPen(Gint color, std::string &output)
    {
        if (!canWrite() || color <= 0 || color >= static_cast<Gint>(slots.size()))
        {
            return false;
        }
        job.mark();
        if (pen.select(slots[color]))
        {
            const char command[]{'\x04', static_cast<char>(slots[color])};
            records.append({command, sizeof command}, output);
            // PenSelect raises the pen as part of the device operation.
            penUp.select(true);
        }
        return true;
    }

    void lift(bool up, std::string &output)
    {
        if (penUp.select(up))
        {
            records.append(up ? "\x03" : "\x02", output);
        }
    }

    void travelTo(Gpoint point, std::string &output)
    {
        const Gipoint target = sheet.pciPoint(point);
        if (position.current().value_or(Position{}) != Position{target.x, target.y})
        {
            lift(true, output);
            moveTo(target, output);
        }
    }

    void moveTo(Gipoint target, std::string &output)
    {
        const Position previous = position.current().value_or(Position{});
        if (position.select({target.x, target.y}))
        {
            records.move({previous[0], previous[1]}, target, output);
        }
    }

    const gks::Calcomp1043gtSheet sheet;
    gks::CalcompPciRecords records;
    gks::PlotterSheet job;
    std::array<Gint, gks::calcomp1043gtInks.size()> slots{0, 1, 2, 3, 4, 5, 6, 7, 8};
    gks::TerminalAttribute<bool> penUp;
    gks::TerminalAttribute<Gint> pen;
    gks::TerminalAttribute<Position> position;
};
} // namespace

bool gks::CalcompPciRecords::append(std::string_view command, std::string &output)
{
    // Bound the host's output to 119 bytes including the OrCAD framing.
    // This is a host limit, independent of the plotter's buffer capacity.
    constexpr std::size_t capacity = 117;
    if (command.size() > capacity || std::any_of(command.begin(), command.end(),
            [](unsigned char value) { return value >= 64; }))
    {
        return false;
    }
    if (command.empty())
    {
        return true;
    }
    if (payloadSize + command.size() > capacity)
    {
        flush(output);
    }
    if (payloadSize == 0)
    {
        output.push_back('\x02');
    }
    for (unsigned char value : command)
    {
        output.push_back(static_cast<char>(0x20 + value));
    }
    payloadSize += command.size();
    return true;
}

void gks::CalcompPciRecords::move(Gipoint from, Gipoint to, std::string &output)
{
    const std::int64_t x = static_cast<std::int64_t>(to.x) - from.x;
    const std::int64_t y = static_cast<std::int64_t>(to.y) - from.y;
    const std::int64_t distance = std::max(std::abs(x), std::abs(y));
    const std::int64_t segments = (distance + maxPciDelta - 1) / maxPciDelta;
    for (std::int64_t segment = 1; segment <= segments; ++segment)
    {
        const Gint dx = static_cast<Gint>(x * segment / segments - x * (segment - 1) / segments);
        const Gint dy = static_cast<Gint>(y * segment / segments - y * (segment - 1) / segments);
        appendDelta(*this, dx, dy, output);
    }
}

void gks::CalcompPciRecords::flush(std::string &output)
{
    if (payloadSize != 0)
    {
        output.push_back('\x03');
        payloadSize = 0;
    }
}

Gcobundl gks::realizeCalcomp1043gtInk(const Gcobundl &color)
{
    return calcomp1043gtInks[nearestPlotterInk(color, calcomp1043gtInks)];
}

Gpoint gks::Calcomp1043gtSheet::meters() const
{
    const Gipoint size = raster();
    const Gfloat metersPerStep = 0.0254f / stepsPerInch;
    return {(size.x - 1) * metersPerStep, (size.y - 1) * metersPerStep};
}

Gipoint gks::Calcomp1043gtSheet::pciPoint(Gpoint point) const
{
    const Gint x = static_cast<Gint>(std::lround(point.x));
    const Gint y = static_cast<Gint>(std::lround(point.y));
    return landscape ? Gipoint{origin.x + (span.x - y), origin.y + x}
        : Gipoint{origin.x + x, origin.y + y};
}

bool gks::Calcomp1043gtSheet::valid() const
{
    // Keep all raster indices exactly representable in GKS floating coordinates.
    constexpr Gint maxSpan = (1 << std::numeric_limits<Gfloat>::digits) - 1;
    constexpr Gint maxPosition = std::numeric_limits<Gint>::max();
    return stepsPerInch > 0 && span.x > 0 && span.y > 0
        && span.x <= maxSpan && span.y <= maxSpan
        && origin.x <= maxPosition - span.x && origin.y <= maxPosition - span.y;
}

std::unique_ptr<gks::Workstation> gks::openCalcomp1043gt(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    Calcomp1043gtSheet sheet = calcomp1043gtDefaultSheet;
    if (!parseSheet(address, sheet) || !sheet.valid() || !isCapturePath(address))
    {
        return nullptr;
    }
    return openCalcomp1043gtWithSink(openTerminalByteStream(address.data()), sheet);
}

std::unique_ptr<gks::Workstation> gks::openCalcomp1043gtWithSink(
    std::unique_ptr<TerminalByteSink> sink, Calcomp1043gtSheet sheet)
{
    if (!sheet.valid())
    {
        return nullptr;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Calcomp1043gtProtocol>(sheet),
        sheet.raster());
}
