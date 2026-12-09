#pragma once

#include <gks/printer_serial.h>

namespace gks
{
enum class Mx80Density { Normal, Double };

struct Mx80Profile
{
    Gipoint dots;
    Gint horizontalDpi;
    Gint verticalDpi;
};

constexpr Mx80Profile mx80Profile(Mx80Density density)
{
    const Gint horizontalDpi = density == Mx80Density::Double ? 120 : 60;
    return {{8 * horizontalDpi, 11 * 72}, horizontalDpi, 72};
}

inline constexpr Gipoint mx80DrawingRaster{8 * 120, 11 * 120};
inline constexpr Gpoint mx80PageMeters{0.2032f, 0.2794f};

struct Mx80Connection
{
    Mx80Density density = Mx80Density::Normal;
    std::string_view transport;
    bool nativeText = false;
};

std::optional<Mx80Connection> parseMx80Connection(std::string_view connection);
std::optional<std::string> encodeMx80Band(Mx80Density density, Gint columns,
    Gint rows, std::string_view ink);
std::optional<std::string> encodeMx80Page(Mx80Density density, Gipoint size,
    std::string_view ink, bool selectSpacing = true);
std::unique_ptr<Workstation> openMx80(const Gconn *connection);
std::unique_ptr<Workstation> openMx80WithSerial(const Gconn *connection,
    const PrinterSerialOpener &openSerial);
std::unique_ptr<Workstation> openMx80WithSink(std::unique_ptr<TerminalByteSink> sink, Mx80Density density,
    bool nativeText = false);
}
