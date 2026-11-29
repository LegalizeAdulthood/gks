#pragma once

#include <gks/character_terminal.h>

#include <array>
#include <chrono>

namespace gks
{
inline constexpr Gipoint tek4662Raster{4096, 2731};
inline constexpr Gpoint tek4662PageMeters{0.381f, 0.254f};
inline constexpr Gint tek4662MaxLineWidth = 8;
inline constexpr Gint tek4662Nib = 3;

inline constexpr Gcobundl tek4662StandardInks[]{{1, 1, 1}, {0, 0, 0}};

inline constexpr std::array<Gcobundl, 9> tek4662TurretInks{{
    {1, 1, 1}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1},
    {1, 1, 0}, {0, 1, 1}, {1, 0, 1}, {0.5f, 0.5f, 0.5f}
}};

enum class Tek4662ReplyEnd { None, Cr, CrEot };

struct Tek4662Setup
{
    char address = 'A';
    Gcobundl ink = tek4662StandardInks[1];
    bool stationaryDot = false;
    bool option31 = false;
    Gint firmware = 0;
    Gint speed = 0;
    bool modifiedUnits = false;
    bool flagging = false;
    bool verifyPage = false;
    bool block = false;
    bool locator = false;
    bool continuousLocator = false;
    bool gpibImmediate = false;
    char signature = 0;
    char prompt = 0;
    Tek4662ReplyEnd replyEnd = Tek4662ReplyEnd::Cr;
    std::chrono::milliseconds timeout{30000};
    std::array<Gcobundl, 9> turretInks = tek4662TurretInks;
};

std::unique_ptr<Workstation> openTek4662(const Gconn *connection);
std::unique_ptr<Workstation> openTek4662WithSink(std::unique_ptr<TerminalByteSink> sink,
    Tek4662Setup setup = {});
} // namespace gks
