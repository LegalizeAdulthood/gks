#include <gks/mx80.h>

#include <gks/raster_printer_workstation.h>
#include <gks/polyline.h>

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

namespace
{
constexpr Gint textRows = 16;

struct DraftLabel
{
    Gint row;
    Gint column;
    Gextent extent;
    std::string text;
    std::string fallback;
};

std::optional<std::string> encodePageWithDraft(gks::Mx80Density density, Gipoint size,
    std::string_view ink, bool selectSpacing, const DraftLabel *label);

class Mx80Workstation : public gks::RasterPrinterWorkstation
{
public:
    Mx80Workstation(gks::RasterPicture raster, std::unique_ptr<gks::TerminalByteSink> sink,
        gks::Mx80Density density, bool nativeText)
        : RasterPrinterWorkstation(std::move(raster), std::move(sink), gks::mx80Profile(density).dots),
          density(density), nativeText(nativeText)
    {
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        std::optional<DraftLabel> draft = !label ? realizeDraft(text, transform) : std::nullopt;
        if (!draft)
        {
            RasterWorkstation::drawText(text, transform);
            return;
        }
        const Gipoint dots = gks::mx80Profile(density).dots;
        const std::size_t start = static_cast<std::size_t>(draft->row) * dots.x;
        const std::size_t count = static_cast<std::size_t>(textRows) * dots.x;
        const std::string before = picture.monochromeSamples(dots, palette);
        RasterWorkstation::drawText(text, transform);
        if (before.find('\1', start) < start + count)
        {
            return;
        }
        const std::string rendered = picture.monochromeSamples(dots, palette);
        if (rendered.compare(0, start, before, 0, start) != 0
            || rendered.compare(start + count, std::string::npos,
                before, start + count, std::string::npos) != 0)
        {
            return;
        }
        draft->fallback = rendered.substr(start, count);
        label = std::move(draft);
    }

    bool textExtent(const gks::Text &text, const Gtran &transform, Gextent &extent) const override
    {
        const std::optional<DraftLabel> draft = realizeDraft(text, transform);
        if (!draft)
        {
            return RasterWorkstation::textExtent(text, transform, extent);
        }
        extent = draft->extent;
        return true;
    }

    bool clear(Gclrflag flag) override
    {
        if (!RasterPrinterWorkstation::clear(flag))
        {
            return false;
        }
        label.reset();
        return true;
    }

    bool clearForRegeneration() override
    {
        label.reset();
        return RasterPrinterWorkstation::clearForRegeneration();
    }

private:
    std::optional<DraftLabel> realizeDraft(const gks::Text &text, const Gtran &transform) const
    {
        if (customLayout() || !nativeText || text.font.font != 1 || text.font.prec != GP_STRING
            || text.alignment.hor != GAH_LEFT || text.alignment.ver != GAV_BOTTOM
            || text.path != GTP_RIGHT || text.up.x != 0 || text.base.y != 0
            || !(text.base.x > 0) || !(text.up.y > 0) || text.spacing != 0 || text.expansion != 1
            || text.string.empty() || text.string.size() > 79
            || text.colorIndex < 0 || static_cast<std::size_t>(text.colorIndex) >= palette.size()
            || gks::realizeRasterMonochrome(palette[text.colorIndex]).red != 0
            || !std::all_of(text.string.begin(), text.string.end(), [](char character)
                { return character >= ' ' && character <= '~'; }))
        {
            return std::nullopt;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = gks::mapWorkstationPoint(text.anchor, transform, scale);
        const Gfloat column = origin.x / 12;
        const Gfloat row = (gks::mx80DrawingRaster.y - 1 - origin.y - 15) * 0.6f;
        if (!(scale > 0) || std::abs(text.up.y * scale - 15) > 0.001f
            || !(column >= 0 && column + text.string.size() < 80)
            || std::abs(column - std::round(column)) > 0.001f || !(row >= 0 && row <= 776)
            || std::abs(row - std::round(row / 8) * 8) > 0.001f)
        {
            return std::nullopt;
        }
        const Gfloat width = 12.0f * text.string.size() / scale;
        const Gpoint lower = text.anchor;
        const Gpoint right{lower.x + width, lower.y};
        const Gpoint upper{right.x, lower.y + text.up.y};
        const Gpoint left{lower.x, upper.y};
        const auto contains = [&](const Glimit &bounds) {
            return lower.x >= bounds.xmin && lower.y >= bounds.ymin
                && upper.x <= bounds.xmax && upper.y <= bounds.ymax;
        };
        if (!contains(transform.w) || (text.clip && !contains(*text.clip)))
        {
            return std::nullopt;
        }
        return DraftLabel{static_cast<Gint>(std::lround(row)), static_cast<Gint>(std::lround(column)),
            {right, lower, right, upper, left}, text.string, {}};
    }

    std::optional<std::string> encodePage(Gipoint size, std::string_view ink,
        bool firstPage) const override
    {
        return encodePageWithDraft(density, size, ink, firstPage, label ? &*label : nullptr);
    }

    bool acceptsFormHeight(Gfloat points) const override
    {
        return points >= 72 && std::fmod(points, 72.0f) == 0;
    }

    std::string formCommand(Gfloat points) const override
    {
        // ESC C 0 n sets the physical length and marks the current top of form.
        std::string command("\x1b" "C\0", 3);
        command.push_back(static_cast<char>(points / 72));
        return command;
    }

    gks::Mx80Density density;
    bool nativeText;
    std::optional<DraftLabel> label;
};
}

std::optional<gks::Mx80Connection> gks::parseMx80Connection(std::string_view connection)
{
    constexpr std::string_view draftPrefix = "native-text:";
    const bool nativeText = connection.substr(0, draftPrefix.size()) == draftPrefix;
    if (nativeText)
    {
        connection.remove_prefix(draftPrefix.size());
    }
    Mx80Density density = Mx80Density::Normal;
    constexpr std::string_view prefix = "density=";
    if (connection.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = connection.find(':');
        if (separator == std::string_view::npos)
        {
            return std::nullopt;
        }
        const std::string_view mode = connection.substr(prefix.size(), separator - prefix.size());
        if (mode == "double")
        {
            density = Mx80Density::Double;
        }
        else if (mode != "normal")
        {
            return std::nullopt;
        }
        connection.remove_prefix(separator + 1);
    }
    if (connection.empty())
    {
        return std::nullopt;
    }
    return Mx80Connection{density, connection, nativeText};
}

namespace
{
void appendMx80Band(std::string &bytes, gks::Mx80Density density, Gint columns, Gint rows,
    std::string_view ink)
{
    bytes.push_back('\x1b');
    bytes.push_back(density == gks::Mx80Density::Double ? 'L' : 'K');
    bytes.push_back(static_cast<char>(columns & 0xff));
    bytes.push_back(static_cast<char>(columns >> 8));
    for (Gint column = 0; column < columns; ++column)
    {
        unsigned char pins = 0;
        for (Gint row = 0; row < rows; ++row)
        {
            if (ink[static_cast<std::size_t>(row) * columns + column] != '\0')
            {
                pins |= static_cast<unsigned char>(0x80 >> row);
            }
        }
        bytes.push_back(static_cast<char>(pins));
    }
}
}

std::optional<std::string> gks::encodeMx80Band(Mx80Density density, Gint columns,
    Gint rows, std::string_view ink)
{
    if (columns <= 0 || columns > mx80Profile(density).dots.x || rows <= 0 || rows > 8
        || ink.size() != static_cast<std::size_t>(columns) * rows)
    {
        return std::nullopt;
    }
    std::string bytes;
    bytes.reserve(4 + columns);
    appendMx80Band(bytes, density, columns, rows, ink);
    return bytes;
}

namespace
{
std::optional<std::string> encodePageWithDraft(gks::Mx80Density density, Gipoint size,
    std::string_view ink, bool selectSpacing, const DraftLabel *label)
{
    const Gipoint limit = gks::mx80Profile(density).dots;
    if (size.x <= 0 || size.x > limit.x || size.y <= 0 || size.y > limit.y
        || ink.size() != static_cast<std::size_t>(size.x) * size.y)
    {
        return std::nullopt;
    }

    std::string bytes = selectSpacing ? "\x1b" "A\x08\r" : "";
    for (Gint row = 0; row < size.y; row += 8)
    {
        if (label && row == label->row && row + textRows <= size.y
            && ink.substr(static_cast<std::size_t>(row) * size.x,
                static_cast<std::size_t>(textRows) * size.x) == label->fallback)
        {
            bytes.append("\x12\x14\x1b" "F\x1bH");
            bytes.append(label->column, ' ').append(label->text).push_back('\r');
            if (row + textRows < size.y)
            {
                bytes.append("\n\n");
            }
            row += 8;
            continue;
        }
        const Gint rows = std::min(8, size.y - row);
        appendMx80Band(bytes, density, size.x, rows,
            ink.substr(static_cast<std::size_t>(row) * size.x, static_cast<std::size_t>(rows) * size.x));
        bytes.push_back('\r');
        if (row + rows < size.y)
        {
            bytes.push_back('\n');
        }
    }
    bytes.push_back('\f');
    return bytes;
}

}

std::optional<std::string> gks::encodeMx80Page(Mx80Density density, Gipoint size,
    std::string_view ink, bool selectSpacing)
{
    return encodePageWithDraft(density, size, ink, selectSpacing, nullptr);
}

std::unique_ptr<gks::Workstation> gks::openMx80WithSink(std::unique_ptr<TerminalByteSink> sink,
    Mx80Density density, bool nativeText)
{
    if (!sink)
    {
        return {};
    }
    return std::make_unique<Mx80Workstation>(RasterPicture(mx80DrawingRaster),
        std::move(sink), density, nativeText);
}

std::unique_ptr<gks::Workstation> gks::openMx80(const Gconn *connection)
{
    return openMx80WithSerial(connection, openPrinterSerialPort);
}

std::unique_ptr<gks::Workstation> gks::openMx80WithSerial(const Gconn *connection,
    const PrinterSerialOpener &openSerial)
{
    const std::optional<Mx80Connection> printer = parseMx80Connection(connection ? connection : "");
    if (!printer)
    {
        return {};
    }
    try
    {
        RasterPicture raster(mx80DrawingRaster);
        const std::string transport(printer->transport);
        std::unique_ptr<TerminalByteSink> sink = openPrinterByteStream(transport.c_str(), openSerial, true);
        return sink ? std::make_unique<Mx80Workstation>(std::move(raster), std::move(sink),
            printer->density, printer->nativeText) : nullptr;
    }
    catch (const std::bad_alloc &)
    {
        return {};
    }
}
