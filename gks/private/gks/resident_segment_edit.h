#pragma once

#include <gks/gks.h>

namespace gks
{
enum class ResidentSegmentEditKind { Delete };

struct ResidentSegmentEdit
{
    ResidentSegmentEditKind kind;
    Gint id;
};
}
