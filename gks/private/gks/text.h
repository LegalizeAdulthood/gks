#pragma once

#include <gks/gks.h>

#include <optional>
#include <string>

namespace gks
{
struct Text
{
    Gpoint anchor;
    Gpoint base;
    Gpoint up;
    std::string string;
    std::optional<Glimit> clip;
    Gtxalign alignment;
    Gtxpath path;
    Gtxfp font;
    Gint colorIndex;
    Gfloat expansion;
    Gfloat spacing;
};
}
