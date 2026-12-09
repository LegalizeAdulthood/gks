#include <gks/raster_printer_workstation.h>
#include <gks/printer_serial.h>

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

std::unique_ptr<gks::TerminalByteSink> gks::openPrinterByteStream(const Gconn *connection,
    const PrinterSerialOpener &openSerial, bool eightBit)
{
    std::string_view path = connection ? connection : "";
    constexpr std::string_view serialPrefix = "serial:";
    if (path.substr(0, serialPrefix.size()) != serialPrefix)
    {
        return openTerminalByteStream(connection);
    }
    path.remove_prefix(serialPrefix.size());
    const std::size_t separator = path.find(':');
    if (separator == std::string_view::npos || separator + 1 == path.size())
    {
        return nullptr;
    }
    const std::string_view mode = path.substr(0, separator);
    const std::string_view port = path.substr(separator + 1);
    if (mode == "none")
    {
        return openSerial(port, PrinterFlow::None, eightBit);
    }
    if (mode == "xonxoff")
    {
        return openSerial(port, PrinterFlow::XonXoff, eightBit);
    }
    if (mode == "rtscts")
    {
        return openSerial(port, PrinterFlow::RtsCts, eightBit);
    }
    return nullptr;
}

gks::RasterPrinterWorkstation::RasterPrinterWorkstation(RasterPicture raster,
    std::unique_ptr<TerminalByteSink> sink, Gipoint dots)
    : RasterWorkstation(std::move(raster)), sink(std::move(sink)), dots(dots)
{
}

gks::ColorRead gks::RasterPrinterWorkstation::readColors(Gint first, std::size_t count,
    Gcobundl *colors) const
{
    std::transform(palette.begin() + first, palette.begin() + first + count, colors,
        gks::realizeRasterMonochrome);
    return ColorRead::Complete;
}

bool gks::RasterPrinterWorkstation::clear([[maybe_unused]] Gclrflag flag)
{
    return printPending();
}

bool gks::RasterPrinterWorkstation::clearForRegeneration()
{
    if (failed)
    {
        return false;
    }
    picture.clear();
    return true;
}

bool gks::RasterPrinterWorkstation::update()
{
    return !failed;
}

bool gks::RasterPrinterWorkstation::close()
{
    const bool written = printPending();
    sink.reset();
    return written;
}

Gipoint gks::RasterPrinterWorkstation::toDeviceDots(Gpoint points) const
{
    // Both drivers retain the standard 8-by-11-inch GKS drawing extent.
    return {static_cast<Gint>(std::lround(points.x * dots.x / 576)),
        static_cast<Gint>(std::lround(points.y * dots.y / 792))};
}

GError gks::RasterPrinterWorkstation::setPageSize(const Gpagesize &size)
{
    if (!picture.empty() || !(size.width > 0 && size.width <= 576)
        || !(size.height > 0 && size.height <= 792) || !acceptsFormHeight(size.height))
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    const Gipoint extent = toDeviceDots({size.width, size.height});
    if (extent.x <= 0 || extent.y <= 0)
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    layout = PageLayout{extent, {}, extent};
    formHeight = size.height;
    return GERROR_NONE;
}

GError gks::RasterPrinterWorkstation::setPagePlacement(const Gpageplacement &request)
{
    if (!picture.empty() || !(request.left >= 0 && request.left <= 576)
        || !(request.bottom >= 0 && request.bottom <= 792)
        || !(request.width > 0 && request.width <= 576)
        || !(request.height > 0 && request.height <= 792))
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    const Gipoint page = layout ? layout->page : dots;
    const Gipoint origin = toDeviceDots({request.left, request.bottom});
    const Gipoint extent = toDeviceDots({request.width, request.height});
    if (extent.x <= 0 || extent.y <= 0 || origin.x > page.x - extent.x
        || origin.y > page.y - extent.y)
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    layout = PageLayout{page, {origin.x, page.y - origin.y - extent.y}, extent};
    return GERROR_NONE;
}

bool gks::RasterPrinterWorkstation::printPending()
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

bool gks::RasterPrinterWorkstation::writePage()
{
    try
    {
        const PageLayout current = layout.value_or(PageLayout{dots, {}, dots});
        std::string ink = picture.monochromeSamples(current.drawing, palette);
        if (current.offset.x || current.offset.y || current.drawing.x != current.page.x
            || current.drawing.y != current.page.y)
        {
            std::string positioned(static_cast<std::size_t>(current.page.x) * current.page.y, '\0');
            for (Gint row = 0; row < current.drawing.y; ++row)
            {
                const std::size_t destination =
                    static_cast<std::size_t>(row + current.offset.y) * current.page.x + current.offset.x;
                std::copy_n(ink.data() + static_cast<std::size_t>(row) * current.drawing.x,
                    current.drawing.x, positioned.data() + destination);
            }
            ink.swap(positioned);
        }
        std::optional<std::string> page = encodePage(current.page, ink, !started);
        if (!page)
        {
            return false;
        }
        if (formHeight && formHeight != sentHeight)
        {
            page->insert(0, formCommand(*formHeight));
        }
        if (!gks::writeTerminalBytes(*sink, *page))
        {
            return false;
        }
        sentHeight = formHeight;
        return true;
    }
    catch (const std::bad_alloc &)
    {
        return false;
    }
}
