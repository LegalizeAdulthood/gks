#pragma once

#include <gks/terminal_escapes.h>
#include <gks/workstation.h>

#include <array>

namespace gks
{
class TerminalByteSink;
inline constexpr Gint vt125Width = 768;
inline constexpr Gint vt125Height = 240;
Gtxfac vt125TextFacilities();
GError scrollRegisBitmap(Workstation &workstation, const Gdisplayscroll &request, bool &changed);
GError setRegisPages(Workstation &workstation, const Gdisplaypages &pages);
GError setRegisWriteControls(Workstation &workstation, const Gregiswrite &settings);
GError setGigiWriteBlink(Workstation &workstation, const Ggigiblink &settings);
inline constexpr std::array<Gcobundl, 4> vt125ExternalColors{{
    {0, 0, 0}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}
}};
Gcobundl realizeVT125ExternalColor(const Gcobundl &color);
std::unique_ptr<Workstation> openVT125ExternalColor(const Gconn *connection);
inline constexpr Gint vt240Width = 800;
inline constexpr Gint vt240Height = 240;
Gtxfac extendedRegisTextFacilities();
inline constexpr Gint vt330Width = 800;
inline constexpr Gint vt330Height = 480;
inline constexpr Gint gigiWidth = 768;
inline constexpr Gint gigiHeight = 240;

inline constexpr std::array<Gcobundl, 8> gigiColors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}
}};
Gcobundl realizeGigiColor(const Gcobundl &color);
std::unique_ptr<Workstation> openGigi(const Gconn *connection);
std::unique_ptr<Workstation> openGigiWithSink(std::unique_ptr<TerminalByteSink> sink);

inline constexpr std::array<Gcobundl, 16> vt340Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0},
    {1.0f / 3, 1.0f / 3, 1.0f / 3}, {2.0f / 3, 2.0f / 3, 2.0f / 3},
    {2.0f / 3, 0, 0}, {0, 2.0f / 3, 0}, {0, 0, 2.0f / 3},
    {0, 2.0f / 3, 2.0f / 3}, {2.0f / 3, 0, 2.0f / 3}, {2.0f / 3, 2.0f / 3, 0}
}};
Gcobundl realizeVT340Color(const Gcobundl &color);
std::unique_ptr<Workstation> openVT340(const Gconn *connection);
std::unique_ptr<Workstation> openVT340WithSink(std::unique_ptr<TerminalByteSink> sink);

std::unique_ptr<Workstation> openVT330(const Gconn *connection);
std::unique_ptr<Workstation> openVT330WithSink(std::unique_ptr<TerminalByteSink> sink);
Gcobundl realizeVT330Color(const Gcobundl &color);

inline constexpr std::array<Gcobundl, 4> vt241Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}
}};
Gcobundl realizeVT241Color(const Gcobundl &color);
std::unique_ptr<Workstation> openVT241(const Gconn *connection);
std::unique_ptr<Workstation> openVT241WithSink(std::unique_ptr<TerminalByteSink> sink);

std::unique_ptr<Workstation> openVT240(const Gconn *connection);
std::unique_ptr<Workstation> openVT240WithSink(std::unique_ptr<TerminalByteSink> sink);

Gint vt125Intensity(const Gcobundl &color);
Gcobundl realizeVT125Color(const Gcobundl &color);
Gcobundl realizeVT240Color(const Gcobundl &color);
std::unique_ptr<Workstation> openVT125(const Gconn *connection);
std::unique_ptr<Workstation> openRegisPreserving(const Gconn *connection, Gwstype type);
std::unique_ptr<Workstation> openVT125WithSink(std::unique_ptr<TerminalByteSink> sink);
}
