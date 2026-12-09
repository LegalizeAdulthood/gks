#pragma once

#include <gks/workstation.h>
#include <gks/tek_gin.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint tek4010Width = 1024;
inline constexpr Gint tek4010Height = 781;

inline constexpr Gint tek4014Width = 1024;
inline constexpr Gint tek4014Height = 780;
inline constexpr Gint tek4014EnhancedWidth = 4096;
inline constexpr Gint tek4014EnhancedHeight = 3120;

FillFacilities tek4014FillFacilities();
std::unique_ptr<Workstation> openTek4010(const Gconn *connection);
std::unique_ptr<Workstation> openTek4014(const Gconn *connection);
std::unique_ptr<Workstation> openTek4014Enhanced(const Gconn *connection);
std::unique_ptr<Workstation> openTekStoragePreserving(const Gconn *connection, Gwstype type);
std::unique_ptr<Workstation> openWhizzardTek4014(const Gconn *connection);
std::unique_ptr<Workstation> openWhizzardTek4014Enhanced(const Gconn *connection);
std::unique_ptr<Workstation> openWhizzardTekPreserving(const Gconn *connection, Gwstype type);
std::unique_ptr<Workstation> openTek4014WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gwstype type = GWSTYPE_TEK4014, TekGinTerminator terminator = TekGinTerminator::Optional,
    bool copier = false);
}
