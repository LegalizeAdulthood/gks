#pragma once

#include <gks/terminal_escapes.h>
#include <gks/workstation.h>
#include <gks/whizzard_wire.h>

namespace gks
{
class TerminalByteSink;

struct WhizzardGeometry
{
    Gint width;
    Gint height;
    Gint pitch;

    Gipoint vectorAddress(Gpoint point) const;
};

inline constexpr WhizzardGeometry whizzard1024{1024, 960, 4};
inline constexpr WhizzardGeometry whizzard1280{1280, 960, 2};

GError setWhizzardViewport(Workstation &workstation, const Gwhizzardviewport &view);
Gintlist whizzardLineTypes();
Gcobundl realizeWhizzardColor(const Gcobundl &color);
std::unique_ptr<Workstation> openWhizzard(const Gconn *connection);
std::unique_ptr<Workstation> openWhizzard1280(const Gconn *connection);
std::unique_ptr<Workstation> openWhizzardPreserving(const Gconn *connection, Gwstype type);
std::unique_ptr<Workstation> openWhizzardWithSink(std::unique_ptr<TerminalByteSink> sink,
    WhizzardGeometry geometry = whizzard1024,
    whizzard::ReplyTerminator terminator = whizzard::ReplyTerminator::Cr);
}
