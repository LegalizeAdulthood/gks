#pragma once

#include <gks/character_terminal.h>
#include <gks/raster_workstation.h>

namespace gks
{
class RasterPrinterWorkstation : public RasterWorkstation
{
public:
    ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override;
    bool clear(Gclrflag flag) override;
    bool clearForRegeneration() override;
    bool update() override;
    bool close() override;

protected:
    RasterPrinterWorkstation(RasterPicture raster, std::unique_ptr<TerminalByteSink> sink, Gipoint dots);

private:
    virtual std::optional<std::string> encodePage(Gipoint size, std::string_view ink,
        bool firstPage) const = 0;

    bool printPending();
    bool writePage();

    std::unique_ptr<TerminalByteSink> sink;
    Gipoint dots;
    bool started = false;
    bool failed = false;
};
}
