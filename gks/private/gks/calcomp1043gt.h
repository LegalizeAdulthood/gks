#pragma once

#include <gks/character_terminal.h>

namespace gks
{
class CalcompPciRecords
{
public:
    bool append(std::string_view command, std::string &output);
    void move(Gipoint from, Gipoint to, std::string &output);
    void flush(std::string &output);

private:
    std::string payload;
};

struct Calcomp1043gtSheet
{
    Gipoint origin;
    Gipoint span;
    Gint stepsPerInch;
    bool landscape;

    constexpr Gipoint raster() const
    {
        return landscape ? Gipoint{span.y + 1, span.x + 1} : Gipoint{span.x + 1, span.y + 1};
    }

    Gpoint meters() const;
    Gipoint pciPoint(Gpoint point) const;
    bool valid() const;
};

// Conservative file profile. The loaded sheet's actual limits are configurable.
inline constexpr Calcomp1043gtSheet calcomp1043gtDefaultSheet{{0, 0},
    {8 * 2032, 10 * 2032}, 2032, false};

std::unique_ptr<Workstation> openCalcomp1043gt(const Gconn *connection);
std::unique_ptr<Workstation> openCalcomp1043gtWithSink(std::unique_ptr<TerminalByteSink> sink,
    Calcomp1043gtSheet sheet = calcomp1043gtDefaultSheet);
}
