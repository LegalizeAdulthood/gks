#pragma once

#include <gks/printer_serial.h>

#include <string>
#include <string_view>

namespace gks
{
inline constexpr Gint la34HorizontalDpi = 132;
inline constexpr Gint la34VerticalDpi = 72;
inline constexpr Gipoint la34Dots{8 * la34HorizontalDpi, 11 * la34VerticalDpi};
inline constexpr Gipoint la34DrawingRaster{8 * la34HorizontalDpi, 11 * la34HorizontalDpi};
inline constexpr Gpoint la34PageMeters{0.2032f, 0.2794f};

std::unique_ptr<Workstation> openLa34(const Gconn *connection);
std::unique_ptr<Workstation> openLa34WithSerial(const Gconn *connection,
    const PrinterSerialOpener &openSerial);
std::unique_ptr<Workstation> openLa34WithSink(std::unique_ptr<TerminalByteSink> sink);
std::optional<std::string> encodeLa34Band(Gint columns, Gint rows, std::string_view ink);
std::optional<std::string> encodeLa34Page(Gipoint size, std::string_view ink);
}
