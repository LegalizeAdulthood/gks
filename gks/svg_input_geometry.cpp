#include <gks/svg_input_geometry.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
using gks::DrawingPoint;
using gks::DrawingTransform;
using gks::SvgContour;
constexpr double pi = 3.14159265358979323846;
constexpr GError invalid = GERROR_INVALID_ITEM_CONTENT_DATA;
constexpr std::size_t maxContourPoints = 100000;
constexpr std::size_t maxPathPoints = 200000;

bool digit(char value)
{
    return '0' <= value && value <= '9';
}

bool letter(char value)
{
    return ('A' <= value && value <= 'Z') || ('a' <= value && value <= 'z');
}

DrawingPoint plus(DrawingPoint a, DrawingPoint b) { return {a.x + b.x, a.y + b.y}; }

DrawingPoint midpoint(DrawingPoint a, DrawingPoint b)
{
    return {a.x / 2 + b.x / 2, a.y / 2 + b.y / 2};
}

DrawingPoint reflected(DrawingPoint point, DrawingPoint around)
{
    return {2 * around.x - point.x, 2 * around.y - point.y};
}

bool same(DrawingPoint a, DrawingPoint b) { return a.x == b.x && a.y == b.y; }

void append(SvgContour &path, DrawingPoint point)
{
    if (!std::isfinite(point.x) || !std::isfinite(point.y))
    {
        throw invalid;
    }
    if (path.size() >= maxContourPoints)
    {
        throw GERROR_GKS_STORAGE_OVERFLOW;
    }
    path.push_back(point);
}

void cubic(SvgContour &path, DrawingPoint start, DrawingPoint a,
    DrawingPoint b, DrawingPoint end, double tolerance, unsigned depth = 0)
{
    const double excess = std::hypot(a.x - start.x, a.y - start.y)
        + std::hypot(b.x - a.x, b.y - a.y) + std::hypot(end.x - b.x, end.y - b.y)
        - std::hypot(end.x - start.x, end.y - start.y);
    const double x = end.x - start.x;
    const double y = end.y - start.y;
    const double chord = std::hypot(x, y);
    const double distance = std::max(std::abs((a.x - start.x) * y - (a.y - start.y) * x),
        std::abs((b.x - start.x) * y - (b.y - start.y) * x));
    if (depth >= 16 || (excess <= tolerance && distance <= tolerance * chord))
    {
        append(path, end);
        return;
    }
    const DrawingPoint left = midpoint(start, a);
    const DrawingPoint top = midpoint(a, b);
    const DrawingPoint right = midpoint(b, end);
    const DrawingPoint first = midpoint(left, top);
    const DrawingPoint second = midpoint(top, right);
    const DrawingPoint middle = midpoint(first, second);
    cubic(path, start, left, first, middle, tolerance, depth + 1);
    cubic(path, middle, second, right, end, tolerance, depth + 1);
}

class SvgPathParser
{
public:
    SvgPathParser(std::string_view source, double tolerance) : input(source), tolerance(tolerance) {}

    gks::SvgContours parse()
    {
        char command = 0;
        while (!input.empty())
        {
            if (!input.nextIsNumber())
            {
                command = input.take();
            }
            const bool relative = command >= 'a' && command <= 'z';
            const char type = relative ? static_cast<char>(command - 'a' + 'A') : command;
            const std::size_t before = paths.empty() ? 0 : paths.back().size();
            const std::size_t count = paths.size();
            process(type, relative);
            pointCount += paths.back().size() - (paths.size() == count ? before : 0);
            if (pointCount > maxPathPoints)
            {
                throw GERROR_GKS_STORAGE_OVERFLOW;
            }
            if (type == 'M')
            {
                command = relative ? 'l' : 'L';
            }
            else if (type == 'Z')
            {
                command = 0;
            }
            previous = type;
        }
        return std::move(paths);
    }

private:
    DrawingPoint point(bool relative)
    {
        const DrawingPoint pair{input.number(), input.number()};
        return relative ? plus(current, pair) : pair;
    }

    void process(char type, bool relative)
    {
        if (type == 'M')
        {
            current = point(relative);
            paths.push_back({current});
            closed = false;
            return;
        }
        if (paths.empty())
        {
            throw invalid;
        }
        if (type == 'Z')
        {
            if (!closed)
            {
                current = paths.back().front();
                if (!same(current, paths.back().back()))
                {
                    append(paths.back(), current);
                }
                closed = true;
            }
            return;
        }
        if (closed)
        {
            paths.push_back({current});
            closed = false;
        }
        SvgContour &path = paths.back();
        switch (type)
        {
        case 'L': append(path, point(relative)); break;
        case 'H':
        {
            const double x = input.number();
            append(path, {relative ? current.x + x : x, current.y});
            break;
        }
        case 'V':
        {
            const double y = input.number();
            append(path, {current.x, relative ? current.y + y : y});
            break;
        }
        case 'C':
        case 'S': cubicCommand(path, type, relative); break;
        case 'Q':
        case 'T': quadraticCommand(path, type, relative); break;
        case 'A':
        {
            const double rx = input.number();
            const double ry = input.number();
            const double rotation = input.number();
            const bool large = input.flag();
            const bool clockwise = input.flag();
            gks::appendSvgArc(path, point(relative), rx, ry, rotation, large, clockwise, tolerance);
            break;
        }
        default: throw invalid;
        }
        current = path.back();
    }

    void cubicCommand(SvgContour &path, char type, bool relative)
    {
        const DrawingPoint a = type == 'C' ? point(relative)
            : previous == 'C' || previous == 'S' ? reflected(control, current) : current;
        const DrawingPoint b = point(relative);
        const DrawingPoint end = point(relative);
        cubic(path, current, a, b, end, tolerance);
        control = b;
    }

    void quadraticCommand(SvgContour &path, char type, bool relative)
    {
        const DrawingPoint a = type == 'Q' ? point(relative)
            : previous == 'Q' || previous == 'T' ? reflected(control, current) : current;
        const DrawingPoint end = point(relative);
        const DrawingPoint first{current.x + 2 * (a.x - current.x) / 3,
            current.y + 2 * (a.y - current.y) / 3};
        const DrawingPoint second{end.x + 2 * (a.x - end.x) / 3,
            end.y + 2 * (a.y - end.y) / 3};
        cubic(path, current, first, second, end, tolerance);
        control = a;
    }

    gks::SvgNumbers input;
    double tolerance;
    std::size_t pointCount = 0;
    gks::SvgContours paths;
    DrawingPoint current;
    DrawingPoint control;
    char previous = 0;
    bool closed = false;
};

DrawingTransform rotation(double degrees)
{
    const double theta = std::fmod(degrees, 360) * pi / 180;
    const double co = std::cos(theta);
    const double si = std::sin(theta);
    return {co, si, -si, co, 0, 0};
}

DrawingTransform translation(double x, double y)
{
    return {1, 0, 0, 1, x, y};
}

DrawingTransform transform(std::string_view name, const std::vector<double> &args)
{
    const std::size_t count = args.size();
    if (name == "matrix" && count == 6)
    {
        return {args[0], args[1], args[2], args[3], args[4], args[5]};
    }
    if (name == "translate" && (count == 1 || count == 2))
    {
        return translation(args[0], count == 2 ? args[1] : 0);
    }
    if (name == "scale" && (count == 1 || count == 2))
    {
        return {args[0], 0, 0, count == 2 ? args[1] : args[0], 0, 0};
    }
    if (name == "rotate" && count == 1)
    {
        return rotation(args[0]);
    }
    if (name == "rotate" && count == 3)
    {
        return translation(-args[1], -args[2]).then(rotation(args[0])).then(translation(args[1], args[2]));
    }
    if ((name == "skewX" || name == "skewY") && count == 1)
    {
        const double shear = std::tan(std::fmod(args[0], 180) * pi / 180);
        return name == "skewX" ? DrawingTransform{1, 0, shear, 1, 0, 0}
            : DrawingTransform{1, shear, 0, 1, 0, 0};
    }
    throw invalid;
}
}

void gks::SvgNumbers::skipSpace()
{
    text = drawingTrim(text);
    if (!text.empty() && text.front() == ',')
    {
        text.remove_prefix(1);
        text = drawingTrim(text);
        if (text.empty() || text.front() == ',')
        {
            throw invalid;
        }
    }
}

bool gks::SvgNumbers::empty()
{
    skipSpace();
    return text.empty();
}

bool gks::SvgNumbers::nextIsNumber()
{
    skipSpace();
    return !text.empty() && (digit(text.front()) || text.front() == '+' || text.front() == '-'
        || text.front() == '.');
}

double gks::SvgNumbers::number()
{
    if (!nextIsNumber())
    {
        throw invalid;
    }
    std::size_t end = 0;
    if (text[end] == '+' || text[end] == '-')
    {
        ++end;
    }
    while (end < text.size() && digit(text[end]))
    {
        ++end;
    }
    if (end < text.size() && text[end] == '.')
    {
        ++end;
        while (end < text.size() && digit(text[end]))
        {
            ++end;
        }
    }
    if (end < text.size() && (text[end] == 'E' || text[end] == 'e'))
    {
        ++end;
        if (end < text.size() && (text[end] == '+' || text[end] == '-'))
        {
            ++end;
        }
        const std::size_t start = end;
        while (end < text.size() && digit(text[end]))
        {
            ++end;
        }
        if (end == start)
        {
            throw invalid;
        }
    }
    const double value = drawingNumber(text.substr(0, end));
    text.remove_prefix(end);
    return value;
}

bool gks::SvgNumbers::flag()
{
    const char value = take();
    if (value != '0' && value != '1')
    {
        throw invalid;
    }
    return value == '1';
}

char gks::SvgNumbers::take()
{
    if (empty())
    {
        throw invalid;
    }
    const char first = text.front();
    text.remove_prefix(1);
    return first;
}

void gks::SvgNumbers::require(char expected)
{
    if (take() != expected)
    {
        throw invalid;
    }
}

std::string_view gks::SvgNumbers::name()
{
    skipSpace();
    std::size_t count = 0;
    while (count < text.size() && letter(text[count]))
    {
        ++count;
    }
    if (count == 0)
    {
        throw invalid;
    }
    const std::string_view result = text.substr(0, count);
    text.remove_prefix(count);
    return result;
}

gks::SvgContours gks::readSvgPath(std::string_view source, double tolerance)
{
    return SvgPathParser(source, tolerance).parse();
}

void gks::appendSvgArc(SvgContour &points, DrawingPoint end, double rx, double ry,
    double angle, bool large, bool clockwise, double tolerance)
{
    const DrawingPoint start = points.back();
    if (same(start, end))
    {
        return;
    }
    rx = std::abs(rx);
    ry = std::abs(ry);
    if (rx == 0 || ry == 0)
    {
        append(points, end);
        return;
    }
    const DrawingTransform rot = rotation(angle);
    const double dx = (start.x - end.x) / 2;
    const double dy = (start.y - end.y) / 2;
    const double x = rot.a * dx + rot.b * dy;
    const double y = -rot.b * dx + rot.a * dy;
    const double radiusScale = std::hypot(x / rx, y / ry);
    if (!std::isfinite(radiusScale) || radiusScale <= 0)
    {
        throw invalid;
    }
    rx *= std::max(1.0, radiusScale);
    ry *= std::max(1.0, radiusScale);
    const double ux = x / rx;
    const double uy = y / ry;
    const double square = ux * ux + uy * uy;
    if (!std::isfinite(rx) || !std::isfinite(ry) || !std::isfinite(square) || square <= 0)
    {
        throw invalid;
    }
    const double multiplier = (large == clockwise ? -1 : 1)
        * std::sqrt(std::max(0.0, (1 - square) / square));
    const DrawingPoint center{multiplier * uy * rx, -multiplier * ux * ry};
    const double first = std::atan2((y - center.y) / ry, (x - center.x) / rx);
    const double last = std::atan2((-y - center.y) / ry, (-x - center.x) / rx);
    double delta = std::fmod(last - first, 2 * pi);
    if (clockwise && delta < 0)
    {
        delta += 2 * pi;
    }
    if (!clockwise && delta > 0)
    {
        delta -= 2 * pi;
    }
    const double step = std::clamp(2 * std::acos(std::clamp(1 - tolerance / std::max(rx, ry), 0.0, 1.0)),
        pi / 2048, pi / 8);
    const int count = std::max(1, static_cast<int>(std::ceil(std::abs(delta) / step)));
    const DrawingPoint mid = midpoint(start, end);
    for (int i = 1; i < count; ++i)
    {
        const double theta = first + delta * i / count;
        const DrawingPoint mapped = rot.map({center.x + rx * std::cos(theta), center.y + ry * std::sin(theta)});
        append(points, plus(mapped, mid));
    }
    append(points, end);
}

gks::DrawingTransform gks::readSvgTransform(std::string_view source)
{
    SvgNumbers values(source);
    DrawingTransform result;
    while (!values.empty())
    {
        const std::string_view name = values.name();
        values.require('(');
        std::vector<double> args;
        while (values.nextIsNumber() && args.size() < 6)
        {
            args.push_back(values.number());
        }
        values.require(')');
        result = transform(name, args).then(result);
    }
    return result;
}
