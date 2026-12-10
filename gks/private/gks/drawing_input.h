#pragma once

#include <gks/metafile.h>

namespace gks
{
struct DrawingPoint
{
    double x = 0;
    double y = 0;
};

struct DrawingTransform
{
    double a = 1;
    double b = 0;
    double c = 0;
    double d = 1;
    double x = 0;
    double y = 0;

    DrawingPoint map(DrawingPoint point) const;
    DrawingTransform then(const DrawingTransform &outer) const;
};

using DrawingItems = std::vector<MetafileItemData>;
using DrawingReader = std::function<DrawingItems(std::string_view contents)>;

std::unique_ptr<Workstation> openDrawingInput(const Gconn *path, DrawingReader read);
std::unique_ptr<Workstation> openDxfInput(const Gconn *connection);
std::unique_ptr<Workstation> openSvgInput(const Gconn *connection);
std::string_view drawingTrim(std::string_view text);
double drawingNumber(std::string_view text);
}
