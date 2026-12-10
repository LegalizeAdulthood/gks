#pragma once

#include <gks/polyline.h>
#include <gks/text.h>

namespace gks
{
// Drawing and extent inquiries share the selected font metrics and layout.
Gextent strokeTextExtent(const Text &text, bool fill = false);
bool usesGliFilledFont(const Text &text);
Gtxfac terminalTextFacilities();
bool hasStrokePrecision(const Gtxfac &facilities);
const std::vector<Gtxfp> &hersheyStrokeFacilities(const Gtxfac &facilities);
void forEachTextStroke(const Text &text, const PolylineVisitor &visit, bool fill = false);
}
