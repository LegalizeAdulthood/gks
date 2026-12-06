#include <gks/mx80.h>

#include <gks/raster_workstation.h>

#include <algorithm>
#include <new>
#include <utility>

namespace
{
class Mx80Workstation : public gks::RasterWorkstation
{
public:
    Mx80Workstation(gks::RasterPicture raster, std::unique_ptr<gks::TerminalByteSink> sink,
        gks::Mx80Density density)
        : RasterWorkstation(std::move(raster)), sink(std::move(sink)), density(density)
    {
    }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        std::transform(palette.begin() + first, palette.begin() + first + count, colors,
            gks::realizeRasterMonochrome);
        return gks::ColorRead::Complete;
    }

    bool clear([[maybe_unused]] Gclrflag flag) override { return printPending(); }

    bool clearForRegeneration() override
    {
        if (failed)
        {
            return false;
        }
        picture.clear();
        return true;
    }

    bool update() override { return !failed; }

    bool close() override
    {
        const bool written = printPending();
        sink.reset();
        return written;
    }

private:
    bool printPending()
    {
        if (failed || picture.empty())
        {
            return !failed;
        }
        if (!writePage())
        {
            failed = true;
            return false;
        }
        started = true;
        picture.clear();
        return true;
    }

    bool writePage()
    {
        try
        {
            const Gipoint size = gks::mx80Profile(density).dots;
            const std::optional<std::string> page =
                gks::encodeMx80Page(density, size, picture.monochromeSamples(size, palette), !started);
            return page && gks::writeTerminalBytes(*sink, *page);
        }
        catch (const std::bad_alloc &)
        {
            return false;
        }
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    gks::Mx80Density density;
    bool started = false;
    bool failed = false;
};
}

std::optional<gks::Mx80Connection> gks::parseMx80Connection(std::string_view connection)
{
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
    return Mx80Connection{density, connection};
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

std::optional<std::string> gks::encodeMx80Page(Mx80Density density, Gipoint size,
    std::string_view ink, bool selectSpacing)
{
    const Gipoint limit = mx80Profile(density).dots;
    if (size.x <= 0 || size.x > limit.x || size.y <= 0 || size.y > limit.y
        || ink.size() != static_cast<std::size_t>(size.x) * size.y)
    {
        return std::nullopt;
    }

    std::string bytes = selectSpacing ? "\x1b" "A\x08\r" : "";
    for (Gint row = 0; row < size.y; row += 8)
    {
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

std::unique_ptr<gks::Workstation> gks::openMx80WithSink(std::unique_ptr<TerminalByteSink> sink,
    Mx80Density density)
{
    if (!sink)
    {
        return {};
    }
    return std::make_unique<Mx80Workstation>(RasterPicture(mx80DrawingRaster),
        std::move(sink), density);
}

std::unique_ptr<gks::Workstation> gks::openMx80(const Gconn *connection)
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
        std::unique_ptr<TerminalByteSink> sink = openTerminalByteStream(transport.c_str());
        return sink ? std::make_unique<Mx80Workstation>(std::move(raster), std::move(sink),
            printer->density) : nullptr;
    }
    catch (const std::bad_alloc &)
    {
        return {};
    }
}
