#pragma once

#include <gks/gks.h>

namespace gks
{
enum class ResidentSegmentEditKind { Delete, Visibility };

struct ResidentSegmentEdit
{
    ResidentSegmentEditKind kind;
    Gint id;
    Gsegvis visibility;
};
}
