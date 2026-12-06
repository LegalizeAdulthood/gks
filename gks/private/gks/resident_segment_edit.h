#pragma once

#include <gks/gks.h>

#include <vector>

namespace gks
{
enum class ResidentSegmentEditKind { Delete, Visibility, Priority };

struct ResidentSegmentEdit
{
    ResidentSegmentEditKind kind;
    Gint id;
    Gsegvis visibility;
    std::vector<Gint> priorityOrder;
};
}
