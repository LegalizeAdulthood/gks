#pragma once

#include <gks/gks.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gks
{
namespace tek402x
{
inline std::string coordinatePair(std::int64_t x, std::int64_t y)
{
    std::string encoded = std::to_string(x);
    if (y >= 0)
    {
        encoded.push_back(',');
    }
    encoded.append(std::to_string(y));
    return encoded;
}

inline std::optional<std::string> vectorCommand(const std::vector<Gipoint> &points,
    char commandCharacter, std::optional<Gipoint> beamPosition, std::size_t maximumLineBytes)
{
    std::string stream(1, commandCharacter);
    stream.append(beamPosition ? "RVE" : "VEC");
    std::size_t lineBytes = stream.size();
    bool lineHasPair = false;
    Gipoint previous = beamPosition.value_or(Gipoint{});
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const Gipoint point = points[i];
        const std::int64_t x = beamPosition ? static_cast<std::int64_t>(point.x) - previous.x : point.x;
        const std::int64_t y = beamPosition ? static_cast<std::int64_t>(point.y) - previous.y : point.y;
        const std::string pair = coordinatePair(x, y);
        bool separator = lineHasPair && x >= 0;
        // Reserve the comma and ampersand if another pair will follow.
        const std::size_t reserved = i + 1 < points.size() ? 2 : 0;
        if (maximumLineBytes && lineBytes + separator + pair.size() + reserved > maximumLineBytes)
        {
            if (!lineHasPair || pair.size() + reserved > maximumLineBytes)
            {
                return std::nullopt;
            }
            stream.append(",&\r");
            lineBytes = 0;
            separator = false;
        }
        if (separator)
        {
            stream.push_back(',');
        }
        stream.append(pair);
        lineBytes += separator + pair.size();
        lineHasPair = true;
        previous = point;
    }
    stream.push_back('\r');
    return stream;
}
} // namespace tek402x

// Pass the last reliable beam position only if the profile supports RVECTOR.
// The nonzero line limit excludes CR and uses host command continuation.
inline std::optional<std::string> encodeTek402xVectors(const std::vector<Gipoint> &points,
    char commandCharacter, std::optional<Gipoint> beamPosition, std::size_t maximumLineBytes)
{
    if (points.size() < 2)
    {
        return std::nullopt;
    }
    std::optional<std::string> absolute =
        tek402x::vectorCommand(points, commandCharacter, std::nullopt, maximumLineBytes);
    if (beamPosition)
    {
        std::optional<std::string> relative =
            tek402x::vectorCommand(points, commandCharacter, beamPosition, maximumLineBytes);
        if (relative && (!absolute || relative->size() < absolute->size()))
        {
            return relative;
        }
    }
    return absolute;
}
} // namespace gks
