#include <gks/raster_printer_workstation.h>

#include <algorithm>
#include <new>
#include <utility>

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
        const std::string ink = picture.monochromeSamples(dots, palette);
        const std::optional<std::string> page = encodePage(dots, ink, !started);
        return page && gks::writeTerminalBytes(*sink, *page);
    }
    catch (const std::bad_alloc &)
    {
        return false;
    }
}
