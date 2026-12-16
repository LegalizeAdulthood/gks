#pragma once

#include <gks/gks.h>

#include <cstddef>
#include <optional>
#include <ostream>
#include <vector>

namespace gks
{
inline constexpr Gint dialsPerRow = 3;
inline constexpr Gint dialRowCount = 3;
inline constexpr Gint dialCount = dialsPerRow * dialRowCount;
// A full valuator range corresponds to this many signed relative counts.
inline constexpr double dialCountsPerRange = 256;

struct DialMotion
{
    Gint device;
    double counts;

    bool operator==(const DialMotion &other) const
    {
        return device == other.device && counts == other.counts;
    }
};

inline void PrintTo(const DialMotion &motion, std::ostream *output)
{
    *output << "valuator " << motion.device << " moved " << motion.counts << " counts";
}

using DialReport = std::vector<DialMotion>;

// The adapter supplies a physical row and signed counts in left-to-right order.
inline std::optional<DialReport> decodeDialRow(Gint row, const std::vector<int> &counts)
{
    if (row < 1 || row > dialRowCount || counts.size() != dialsPerRow)
    {
        return std::nullopt;
    }

    DialReport report;
    for (Gint axis = 0; axis < dialsPerRow; ++axis)
    {
        const int delta = counts[axis];
        if (delta != 0)
        {
            report.push_back({(row - 1) * dialsPerRow + axis + 1, static_cast<double>(delta)});
        }
    }
    return report;
}
}
