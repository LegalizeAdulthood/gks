#pragma once

#include <gks/drawing_input.h>

namespace gks
{
class SvgNumbers
{
public:
    explicit SvgNumbers(std::string_view text) : text(text) {}

    bool empty();
    bool nextIsNumber();
    double number();
    bool flag();
    char take();
    void require(char expected);
    std::string_view name();

private:
    void skipSpace();
    std::string_view text;
};

using SvgContour = std::vector<DrawingPoint>;
using SvgContours = std::vector<SvgContour>;

SvgContours readSvgPath(std::string_view source, double tolerance);
void appendSvgArc(SvgContour &points, DrawingPoint end, double rx, double ry,
    double rotation, bool large, bool clockwise, double tolerance);
DrawingTransform readSvgTransform(std::string_view source);
}
