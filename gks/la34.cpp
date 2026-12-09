#include <gks/la34.h>

#include <gks/raster_printer_workstation.h>

#include <algorithm>
#include <cstddef>
#include <new>
#include <utility>

namespace
{
constexpr std::string_view graphicsStart = "\x1bP1q";
constexpr std::string_view graphicsEnd = "\x1b\\";
constexpr Gint bandHeight = 6;

void appendBand(std::string &bytes, Gint columns, Gint rows, std::string_view ink)
{
    std::string sixels;
    sixels.reserve(columns);
    for (Gint x = 0; x < columns; ++x)
    {
        unsigned int dots = 0;
        for (Gint y = 0; y < rows; ++y)
        {
            if (ink[static_cast<std::size_t>(y) * columns + x] != '\0')
            {
                dots |= 1u << y;
            }
        }
        sixels.push_back(static_cast<char>('?' + dots));
    }

    std::string::const_iterator start = sixels.cbegin();
    while (start != sixels.cend())
    {
        const char sixel = *start;
        // Bound the decimal repeat field to three digits.
        const std::string::const_iterator limit = start
            + std::min<std::ptrdiff_t>(255, sixels.cend() - start);
        const std::string::const_iterator end = std::find_if(start, limit,
            [sixel](char next) { return next != sixel; });
        const std::size_t count = end - start;
        if (count >= 4)
        {
            bytes.push_back('!');
            bytes.append(std::to_string(count));
            bytes.push_back(sixel);
        }
        else
        {
            bytes.append(count, sixel);
        }
        start = end;
    }
}

class La34Workstation : public gks::RasterPrinterWorkstation
{
public:
    La34Workstation(gks::RasterPicture raster, std::unique_ptr<gks::TerminalByteSink> sink)
        : RasterPrinterWorkstation(std::move(raster), std::move(sink), gks::la34Dots)
    {
    }

private:
    std::optional<std::string> encodePage(Gipoint size, std::string_view ink,
        [[maybe_unused]] bool firstPage) const override
    {
        return gks::encodeLa34Page(size, ink);
    }
};
}

std::optional<std::string> gks::encodeLa34Band(Gint columns, Gint rows, std::string_view ink)
{
    if (columns <= 0 || columns > la34Dots.x || rows <= 0 || rows > bandHeight
        || ink.size() != static_cast<std::size_t>(columns) * rows)
    {
        return std::nullopt;
    }
    std::string bytes(graphicsStart);
    appendBand(bytes, columns, rows, ink);
    bytes.append(graphicsEnd);
    return bytes;
}

std::optional<std::string> gks::encodeLa34Page(Gipoint size, std::string_view ink)
{
    if (size.x <= 0 || size.x > la34Dots.x || size.y <= 0 || size.y > la34Dots.y
        || ink.size() != static_cast<std::size_t>(size.x) * size.y)
    {
        return std::nullopt;
    }

    std::string bytes(1, '\r');
    bytes.append(graphicsStart);
    for (Gint row = 0; row < size.y; row += bandHeight)
    {
        const Gint rows = std::min(bandHeight, size.y - row);
        appendBand(bytes, size.x, rows,
            ink.substr(static_cast<std::size_t>(row) * size.x, static_cast<std::size_t>(rows) * size.x));
        bytes.push_back(row + rows < size.y ? '-' : '$');
    }
    bytes.append(graphicsEnd);
    bytes.push_back('\f');
    return bytes;
}

std::unique_ptr<gks::Workstation> gks::openLa34WithSink(std::unique_ptr<TerminalByteSink> sink)
{
    if (!sink)
    {
        return {};
    }
    return std::make_unique<La34Workstation>(RasterPicture(la34DrawingRaster), std::move(sink));
}

std::unique_ptr<gks::Workstation> gks::openLa34(const Gconn *connection)
{
    return openLa34WithSerial(connection, openPrinterSerialPort);
}

std::unique_ptr<gks::Workstation> gks::openLa34WithSerial(const Gconn *connection,
    const PrinterSerialOpener &openSerial)
{
    try
    {
        RasterPicture raster(la34DrawingRaster);
        std::unique_ptr<TerminalByteSink> sink = openPrinterByteStream(connection, openSerial, false);
        return sink ? std::make_unique<La34Workstation>(std::move(raster), std::move(sink))
                    : nullptr;
    }
    catch (const std::bad_alloc &)
    {
        return {};
    }
}
