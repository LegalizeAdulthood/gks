#pragma once

#include <gks/character_terminal.h>
#include <gks/file_escapes.h>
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
    GError setPageSize(const Gpagesize &size);
    GError setPagePlacement(const Gpageplacement &placement);

protected:
    RasterPrinterWorkstation(RasterPicture raster, std::unique_ptr<TerminalByteSink> sink, Gipoint dots);
    bool customLayout() const { return layout.has_value(); }

    virtual bool acceptsFormHeight([[maybe_unused]] Gfloat points) const { return true; }
    virtual std::string formCommand([[maybe_unused]] Gfloat points) const { return {}; }

private:
    virtual std::optional<std::string> encodePage(Gipoint size, std::string_view ink,
        bool firstPage) const = 0;

    bool printPending();
    bool writePage();

    struct PageLayout
    {
        Gipoint page;
        Gipoint offset;
        Gipoint drawing;
    };

    Gipoint toDeviceDots(Gpoint points) const;

    std::optional<PageLayout> layout;
    std::optional<Gfloat> formHeight;
    std::optional<Gfloat> sentHeight;
    std::unique_ptr<TerminalByteSink> sink;
    Gipoint dots;
    bool started = false;
    bool failed = false;
};
}
