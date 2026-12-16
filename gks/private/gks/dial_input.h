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

enum class DialMotionKind { RelativeCounts, NormalizedPosition };

struct DialMotion
{
    Gint device;
    double value;
    DialMotionKind kind = DialMotionKind::RelativeCounts;

    bool operator==(const DialMotion &other) const
    {
        return device == other.device && value == other.value && kind == other.kind;
    }
};

inline void PrintTo(const DialMotion &motion, std::ostream *output)
{
    *output << "valuator " << motion.device;
    if (motion.kind == DialMotionKind::NormalizedPosition)
    {
        *output << " position " << motion.value;
    }
    else
    {
        *output << " moved " << motion.value << " counts";
    }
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
