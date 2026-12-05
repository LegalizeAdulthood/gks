#pragma once

#include <gks/file_escapes.h>

namespace gks
{
struct FileStrokeStyle
{
    Gfilelinecap cap = GFILE_CAP_FLAT;
    Gfilelinejoin join = GFILE_JOIN_ROUND;
    Gfilemiterlimit miterLimit = 10;

    bool isDefault() const
    {
        const FileStrokeStyle defaults{};
        return cap == defaults.cap && join == defaults.join && miterLimit == defaults.miterLimit;
    }
};
}
