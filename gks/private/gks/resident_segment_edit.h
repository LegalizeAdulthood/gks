#pragma once

#include <gks/gks.h>

#include <vector>

namespace gks
{
enum class ResidentSegmentEditKind { Delete, Visibility, Priority, Transform, Detectability, Highlighting, Copy };

struct ResidentImageTransform
{
    double xx;
    double xy;
    double yx;
    double yy;
    double tx;
    double ty;
};

struct ResidentSegmentEdit
{
    ResidentSegmentEditKind kind;
    Gint id;
    Gsegvis visibility;
    Gsegdet detectability;
    std::vector<Gint> priorityOrder;
    ResidentImageTransform imageTransform{};
    Gseghi highlighting = GNORMAL;
};
}
