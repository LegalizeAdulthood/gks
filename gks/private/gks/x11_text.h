#pragma once

#include <gks/polyline.h>
#include <gks/text.h>

namespace gks
{
// Both operations use the Xgks font metrics and glyph transforms.
Gextent x11TextExtent(const Text &text);
void forEachX11TextStroke(const Text &text, const PolylineVisitor &visit);
}
