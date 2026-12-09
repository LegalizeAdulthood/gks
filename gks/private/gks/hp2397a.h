#pragma once

#include <gks/hp2393a.h>

#include <array>

namespace gks
{
GError selectHp2397aPalette(Workstation &display, const Ghp2397apalette &request,
    Gcobundl *colors);
inline constexpr std::array<Gcobundl, 8> hp2397aColors{{
    {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
    {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
}};

namespace hp2397a
{
struct ColorStatus
{
    std::optional<bool> defined;
    std::optional<bool> loaded;
    std::optional<bool> usesHsl;
    std::optional<int> loadedIndex;
    std::optional<Gcobundl> rgb;
    std::optional<std::array<Gfloat, 3>> hsl;
};

std::optional<ColorStatus> readColorStatus(TerminalByteSink &sink, unsigned mask, int mix,
    int palette, hp2393a::StatusFormat format = {});
}

Gcobundl realizeHp2397aColor(const Gcobundl &color);
std::unique_ptr<Workstation> openHp2397a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2397aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2397aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {}, bool useAccessory = false);
}
