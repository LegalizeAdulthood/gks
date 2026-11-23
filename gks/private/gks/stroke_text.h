#pragma once

#include <gks/polyline.h>
#include <gks/text.h>

namespace gks
{
// Both operations use the Xgks font metrics and glyph transforms.
Gextent strokeTextExtent(const Text &text);
void forEachTextStroke(const Text &text, const PolylineVisitor &visit);
}
