#pragma once

#include <gks/hp2648.h>
#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint hp2648aWidth = 720;
inline constexpr Gint hp2648aHeight = 360;

GError readHp2648aSnapshot(Workstation &workstation, Gint drive, Gint *pixels);
GError restoreHp2648aSnapshot(Workstation &workstation, const Ghp2648asnapshot &request,
    bool &changed);
GError setHp2648aZoom(Workstation &workstation, const Ghp2648azoom &view);
GError setHp2648aLinePattern(Workstation &workstation, const Ghp2648alinepattern &pattern,
    bool &changed);
std::unique_ptr<Workstation> openHp2648a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2648aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2648aWithSink(std::unique_ptr<TerminalByteSink> sink);
}
