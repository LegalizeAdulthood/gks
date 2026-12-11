#pragma once

#include <gks/character_terminal.h>
#include <gks/hpgl_text.h>

#include <array>
#include <chrono>

struct Gpenvelocity;

namespace gks
{
inline constexpr std::array<Gcobundl, 7> hpglColors{{
    {1, 1, 1}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}
}};

GError setPlotterVelocity(Workstation &display, const Gpenvelocity &request);
Gtxfac hpglTextFacilities();
Gcobundl realizeHpglInk(const Gcobundl &color);

inline constexpr Gint hpglNibUnits = 12;
inline constexpr Gint hpglMaxWidth = 8;

std::optional<std::size_t> parseHpglCredit(std::string_view response, std::size_t limit);

enum class HpglPaper { A, A4, B, A3 };

constexpr Gipoint hpglRaster(HpglPaper paper)
{
    switch (paper)
    {
    case HpglPaper::A4: return {11041, 7722};
    case HpglPaper::B: return {16641, 10366};
    case HpglPaper::A3: return {16159, 11041};
    default: return {10366, 7963};
    }
}

std::unique_ptr<Workstation> openHpgl(const Gconn *connection);
std::unique_ptr<Workstation> openHpglLocator(const Gconn *connection);
std::unique_ptr<Workstation> openHpglWithSink(std::unique_ptr<TerminalByteSink> sink,
    HpglPaper paper = HpglPaper::A, bool automaticFeed = false, bool checkBuffer = false,
    bool locator = false, bool curves7475 = false, bool packedPolylines = false);
constexpr Gipoint ibm7371Raster(HpglPaper paper)
{
    return {paper == HpglPaper::A4 ? 10901 : 10301, 7651};
}

inline constexpr std::array<Gcobundl, 3> ibm7371Inks{{
    {1, 1, 1}, {0, 0, 0}, {1, 0, 0}
}};
Gcobundl realizeIbm7371Ink(const Gcobundl &color);

inline constexpr Gfloat hpglMetersPerStep = 0.000025f;

struct Ibm7371Options
{
    bool locator = false;
    std::chrono::milliseconds locatorTimeout{30000};
    bool penExchange = false;
    Gcobundl secondInk = ibm7371Inks[2];
    bool circularGdps = false;
};

std::unique_ptr<Workstation> openIbm7371(const Gconn *connection);
std::unique_ptr<Workstation> openIbm7371WithSink(std::unique_ptr<TerminalByteSink> sink,
    HpglPaper paper = HpglPaper::A, Ibm7371Options options = {});
struct Ibm7372Options
{
    std::array<Gcobundl, hpglColors.size()> inks = hpglColors;
    bool locator = false;
    std::chrono::milliseconds locatorTimeout{30000};
    bool circularGdps = false;
};

struct Ibm7372Connection
{
    HpglPaper paper;
    Ibm7372Options options;
    std::string_view transport;
};

std::optional<Ibm7372Connection> parseIbm7372Connection(std::string_view address);
std::unique_ptr<Workstation> openIbm7372(const Gconn *connection);
std::unique_ptr<Workstation> openIbm7372WithSink(std::unique_ptr<TerminalByteSink> sink,
    HpglPaper paper = HpglPaper::A, Ibm7372Options options = {});
} // namespace gks
