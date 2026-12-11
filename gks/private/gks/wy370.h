#pragma once

#include <gks/tek_profile.h>
#include <gks/terminal_escapes.h>
#include <gks/tek_gin.h>

namespace gks
{
inline constexpr Gint wy370MaxLineWidth = 64;

enum class Wy370Personality { Tek, Ansi, Ascii };

struct Wy370Options
{
    bool twelveBit = false;
    bool escapeDel = false;
    TekGinTerminator terminator = TekGinTerminator::None;
    Wy370Personality personality = Wy370Personality::Tek;
};

constexpr tek::Profile wy370Profile(bool twelveBit)
{
    return {{640, 480}, twelveBit ? Gipoint{4095, 3127} : Gipoint{1023, 780},
        twelveBit, true, false, true};  // WY-370 Programmer's Guide, Table H-3.
}

GError setWy370PointIntensity(Workstation &workstation, const Gwy370pointintensity &request);
std::unique_ptr<Workstation> openWy370(const Gconn *connection);
std::unique_ptr<Workstation> openWy370Preserving(const Gconn *connection);
std::unique_ptr<Workstation> openWy370WithSink(
    std::unique_ptr<TerminalByteSink> sink, Wy370Options options = {});
} // namespace gks
