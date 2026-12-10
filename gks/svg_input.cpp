#include <gks/svg_input_geometry.h>

#include <tinyxml2.h>
#include <tesselator.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>

namespace
{
using gks::DrawingPoint;
using gks::DrawingTransform;
using gks::SvgContour;
using gks::SvgContours;
using tinyxml2::XMLElement;
constexpr GError invalid = GERROR_INVALID_ITEM_CONTENT_DATA;
constexpr GError unsupported = GERROR_CANT_INTERPRET_ITEM;
constexpr std::size_t maxPoints = 200000;

std::string_view value(const XMLElement &element, const char *name)
{
    const char *text = element.Attribute(name);
    return text ? gks::drawingTrim(text) : std::string_view{};
}

double length(std::string_view text, double reference, double fallback = 0)
{
    if (text.empty())
    {
        return fallback;
    }
    constexpr std::pair<std::string_view, double> units[]{
        {"px", 1}, {"in", 96}, {"cm", 96 / 2.54}, {"mm", 96 / 25.4},
        {"pt", 96.0 / 72}, {"pc", 16}, {"Q", 96 / 101.6}};
    if (text.back() == '%')
    {
        return gks::drawingNumber(text.substr(0, text.size() - 1)) * reference / 100;
    }
    for (const auto &[suffix, factor] : units)
    {
        if (text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix)
        {
            return gks::drawingNumber(text.substr(0, text.size() - suffix.size())) * factor;
        }
    }
    return gks::drawingNumber(text);
}

struct Rect
{
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;
};

Rect box(std::string_view text, Rect fallback)
{
    if (text.empty())
    {
        return fallback;
    }
    gks::SvgNumbers input(text);
    const Rect result{input.number(), input.number(), input.number(), input.number()};
    if (!input.empty() || !(result.width > 0 && result.height > 0))
    {
        throw invalid;
    }
    return result;
}

DrawingTransform viewTransform(const Rect &view, const Rect &port, std::string_view aspect)
{
    const double sx = port.width / view.width;
    const double sy = port.height / view.height;
    if (aspect == "none" || aspect == "none meet" || aspect == "none slice")
    {
        return {sx, 0, 0, sy, -view.x * sx, -view.y * sy};
    }
    const std::size_t end = aspect.find_first_of(" \r\t\n");
    const std::string_view align = aspect.empty() ? "xMidYMid" : aspect.substr(0, end);
    const std::string_view fit = end == aspect.npos ? std::string_view{}
        : gks::drawingTrim(aspect.substr(end));
    const auto axis = [](std::string_view word) {
        if (word == "Min") { return 0.0; }
        if (word == "Mid") { return 0.5; }
        if (word == "Max") { return 1.0; }
        throw invalid;
    };
    if (align.size() != 8 || align.front() != 'x' || align[4] != 'Y'
        || (!fit.empty() && fit != "meet" && fit != "slice"))
    {
        throw invalid;
    }
    const double scale = fit == "slice" ? std::max(sx, sy) : std::min(sx, sy);
    return {scale, 0, 0, scale,
        (port.width - view.width * scale) * axis(align.substr(1, 3)) - view.x * scale,
        (port.height - view.height * scale) * axis(align.substr(5, 3)) - view.y * scale};
}

std::map<std::string_view, std::string_view> properties(const XMLElement &element)
{
    std::map<std::string_view, std::string_view> values;
    for (const tinyxml2::XMLAttribute *attribute = element.FirstAttribute(); attribute;
         attribute = attribute->Next())
    {
        values[attribute->Name()] = gks::drawingTrim(attribute->Value());
    }
    std::string_view inlineStyle = value(element, "style");
    while (!inlineStyle.empty())
    {
        const std::size_t end = inlineStyle.find(';');
        const std::string_view declaration = gks::drawingTrim(inlineStyle.substr(0, end));
        inlineStyle.remove_prefix(end == inlineStyle.npos ? inlineStyle.size() : end + 1);
        if (declaration.empty())
        {
            continue;
        }
        const std::size_t delimiter = declaration.find(':');
        if (delimiter == declaration.npos)
        {
            throw invalid;
        }
        const std::string_view property = gks::drawingTrim(declaration.substr(0, delimiter));
        const std::string_view assignment = gks::drawingTrim(declaration.substr(delimiter + 1));
        if (assignment.find('!') != assignment.npos)
        {
            throw unsupported;
        }
        values[property] = assignment;
    }
    return values;
}

Gcobundl rgb(unsigned number)
{
    return {((number >> 16) & 255) / 255.0f, ((number >> 8) & 255) / 255.0f, (number & 255) / 255.0f};
}

unsigned hex(std::string_view text)
{
    unsigned result = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
    {
        throw invalid;
    }
    return result;
}

Gcobundl rgbFunction(std::string_view text)
{
    text = gks::drawingTrim(text);
    std::array<Gfloat, 3> channels{};
    for (Gfloat &channel : channels)
    {
        const std::size_t end = text.find_first_of(", \r\t\n");
        std::string_view entry = text.substr(0, end);
        text.remove_prefix(end == text.npos ? text.size() : end);
        text = gks::drawingTrim(text);
        if (!text.empty() && text.front() == ',')
        {
            text.remove_prefix(1);
            text = gks::drawingTrim(text);
        }
        const bool percent = !entry.empty() && entry.back() == '%';
        if (percent)
        {
            entry.remove_suffix(1);
        }
        channel = static_cast<Gfloat>(std::clamp(gks::drawingNumber(entry) / (percent ? 100 : 255), 0.0, 1.0));
    }
    if (!text.empty())
    {
        throw unsupported;
    }
    return {channels[0], channels[1], channels[2]};
}

std::optional<Gcobundl> paint(std::string_view text)
{
    std::string lowercase(text);
    for (char &character : lowercase)
    {
        if (character >= 'A' && character <= 'Z')
        {
            character = static_cast<char>(character + ('a' - 'A'));
        }
    }
    text = lowercase;
    if (text == "none" || text == "transparent")
    {
        return std::nullopt;
    }
    if (text.size() == 7 && text.front() == '#')
    {
        return rgb(hex(text.substr(1)));
    }
    if (text.size() == 4 && text.front() == '#')
    {
        const unsigned color = hex(text.substr(1));
        return {rgb(((color & 0xf00) << 8 | (color & 0xf0) << 4 | (color & 0xf)) * 17)};
    }
    if (text.size() > 5 && text.substr(0, 4) == "rgb(" && text.back() == ')')
    {
        return rgbFunction(text.substr(4, text.size() - 5));
    }
    // Names and sRGB values from CSS Color 4.
    constexpr std::pair<std::string_view, unsigned> named[]{
        {"aliceblue", 0xf0f8ff},
        {"antiquewhite", 0xfaebd7},
        {"aqua", 0x00ffff},
        {"aquamarine", 0x7fffd4},
        {"azure", 0xf0ffff},
        {"beige", 0xf5f5dc},
        {"bisque", 0xffe4c4},
        {"black", 0x000000},
        {"blanchedalmond", 0xffebcd},
        {"blue", 0x0000ff},
        {"blueviolet", 0x8a2be2},
        {"brown", 0xa52a2a},
        {"burlywood", 0xdeb887},
        {"cadetblue", 0x5f9ea0},
        {"chartreuse", 0x7fff00},
        {"chocolate", 0xd2691e},
        {"coral", 0xff7f50},
        {"cornflowerblue", 0x6495ed},
        {"cornsilk", 0xfff8dc},
        {"crimson", 0xdc143c},
        {"cyan", 0x00ffff},
        {"darkblue", 0x00008b},
        {"darkcyan", 0x008b8b},
        {"darkgoldenrod", 0xb8860b},
        {"darkgray", 0xa9a9a9},
        {"darkgreen", 0x006400},
        {"darkgrey", 0xa9a9a9},
        {"darkkhaki", 0xbdb76b},
        {"darkmagenta", 0x8b008b},
        {"darkolivegreen", 0x556b2f},
        {"darkorange", 0xff8c00},
        {"darkorchid", 0x9932cc},
        {"darkred", 0x8b0000},
        {"darksalmon", 0xe9967a},
        {"darkseagreen", 0x8fbc8f},
        {"darkslateblue", 0x483d8b},
        {"darkslategray", 0x2f4f4f},
        {"darkslategrey", 0x2f4f4f},
        {"darkturquoise", 0x00ced1},
        {"darkviolet", 0x9400d3},
        {"deeppink", 0xff1493},
        {"deepskyblue", 0x00bfff},
        {"dimgray", 0x696969},
        {"dimgrey", 0x696969},
        {"dodgerblue", 0x1e90ff},
        {"firebrick", 0xb22222},
        {"floralwhite", 0xfffaf0},
        {"forestgreen", 0x228b22},
        {"fuchsia", 0xff00ff},
        {"gainsboro", 0xdcdcdc},
        {"ghostwhite", 0xf8f8ff},
        {"gold", 0xffd700},
        {"goldenrod", 0xdaa520},
        {"gray", 0x808080},
        {"green", 0x008000},
        {"greenyellow", 0xadff2f},
        {"grey", 0x808080},
        {"honeydew", 0xf0fff0},
        {"hotpink", 0xff69b4},
        {"indianred", 0xcd5c5c},
        {"indigo", 0x4b0082},
        {"ivory", 0xfffff0},
        {"khaki", 0xf0e68c},
        {"lavender", 0xe6e6fa},
        {"lavenderblush", 0xfff0f5},
        {"lawngreen", 0x7cfc00},
        {"lemonchiffon", 0xfffacd},
        {"lightblue", 0xadd8e6},
        {"lightcoral", 0xf08080},
        {"lightcyan", 0xe0ffff},
        {"lightgoldenrodyellow", 0xfafad2},
        {"lightgray", 0xd3d3d3},
        {"lightgreen", 0x90ee90},
        {"lightgrey", 0xd3d3d3},
        {"lightpink", 0xffb6c1},
        {"lightsalmon", 0xffa07a},
        {"lightseagreen", 0x20b2aa},
        {"lightskyblue", 0x87cefa},
        {"lightslategray", 0x778899},
        {"lightslategrey", 0x778899},
        {"lightsteelblue", 0xb0c4de},
        {"lightyellow", 0xffffe0},
        {"lime", 0x00ff00},
        {"limegreen", 0x32cd32},
        {"linen", 0xfaf0e6},
        {"magenta", 0xff00ff},
        {"maroon", 0x800000},
        {"mediumaquamarine", 0x66cdaa},
        {"mediumblue", 0x0000cd},
        {"mediumorchid", 0xba55d3},
        {"mediumpurple", 0x9370db},
        {"mediumseagreen", 0x3cb371},
        {"mediumslateblue", 0x7b68ee},
        {"mediumspringgreen", 0x00fa9a},
        {"mediumturquoise", 0x48d1cc},
        {"mediumvioletred", 0xc71585},
        {"midnightblue", 0x191970},
        {"mintcream", 0xf5fffa},
        {"mistyrose", 0xffe4e1},
        {"moccasin", 0xffe4b5},
        {"navajowhite", 0xffdead},
        {"navy", 0x000080},
        {"oldlace", 0xfdf5e6},
        {"olive", 0x808000},
        {"olivedrab", 0x6b8e23},
        {"orange", 0xffa500},
        {"orangered", 0xff4500},
        {"orchid", 0xda70d6},
        {"palegoldenrod", 0xeee8aa},
        {"palegreen", 0x98fb98},
        {"paleturquoise", 0xafeeee},
        {"palevioletred", 0xdb7093},
        {"papayawhip", 0xffefd5},
        {"peachpuff", 0xffdab9},
        {"peru", 0xcd853f},
        {"pink", 0xffc0cb},
        {"plum", 0xdda0dd},
        {"powderblue", 0xb0e0e6},
        {"purple", 0x800080},
        {"rebeccapurple", 0x663399},
        {"red", 0xff0000},
        {"rosybrown", 0xbc8f8f},
        {"royalblue", 0x4169e1},
        {"saddlebrown", 0x8b4513},
        {"salmon", 0xfa8072},
        {"sandybrown", 0xf4a460},
        {"seagreen", 0x2e8b57},
        {"seashell", 0xfff5ee},
        {"sienna", 0xa0522d},
        {"silver", 0xc0c0c0},
        {"skyblue", 0x87ceeb},
        {"slateblue", 0x6a5acd},
        {"slategray", 0x708090},
        {"slategrey", 0x708090},
        {"snow", 0xfffafa},
        {"springgreen", 0x00ff7f},
        {"steelblue", 0x4682b4},
        {"tan", 0xd2b48c},
        {"teal", 0x008080},
        {"thistle", 0xd8bfd8},
        {"tomato", 0xff6347},
        {"turquoise", 0x40e0d0},
        {"violet", 0xee82ee},
        {"wheat", 0xf5deb3},
        {"white", 0xffffff},
        {"whitesmoke", 0xf5f5f5},
        {"yellow", 0xffff00},
        {"yellowgreen", 0x9acd32},
    };
    const auto found = std::lower_bound(std::begin(named), std::end(named), text,
        [](const std::pair<std::string_view, unsigned> &entry, std::string_view key) {
            return entry.first < key;
        });
    if (found != std::end(named) && found->first == text)
    {
        return rgb(found->second);
    }
    throw unsupported;
}

struct Style
{
    std::string_view fill = "black";
    std::string_view stroke = "none";
    std::string_view color = "black";
    std::string_view unsupportedStroke;
    std::string_view unsupportedFeature;
    double strokeWidth = 1;
    double fillOpacity = 1;
    double strokeOpacity = 1;
    bool evenOdd = false;
    bool visible = true;
};

bool active(const std::map<std::string_view, std::string_view> &attributes)
{
    const auto display = attributes.find("display");
    const auto opacity = attributes.find("opacity");
    return (display == attributes.end() || display->second != "none")
        && (opacity == attributes.end() || opacity->second == "inherit"
            || gks::drawingNumber(opacity->second) > 0);
}

Style styled(const std::map<std::string_view, std::string_view> &attributes, Style style, double reference)
{
    for (const auto &[name, entry] : attributes)
    {
        if (entry.empty() || entry == "inherit")
        {
            continue;
        }
        if (name == "fill") { style.fill = entry; }
        else if (name == "stroke") { style.stroke = entry; }
        else if (name == "color") { style.color = entry; }
        else if (name == "stroke-width") { style.strokeWidth = length(entry, reference); }
        else if (name == "fill-rule")
        {
            if (entry != "evenodd" && entry != "nonzero")
            {
                throw invalid;
            }
            style.evenOdd = entry == "evenodd";
        }
        else if (name == "visibility") { style.visible = entry != "hidden" && entry != "collapse"; }
        else if (name == "fill-opacity") { style.fillOpacity = gks::drawingNumber(entry); }
        else if (name == "stroke-opacity") { style.strokeOpacity = gks::drawingNumber(entry); }
        else if ((name == "opacity" && gks::drawingNumber(entry) != 1)
            || ((name == "mask" || name == "filter" || name == "marker-start" || name == "marker-mid"
                || name == "marker-end" || name == "vector-effect") && entry != "none")
            || (name == "paint-order" && entry != "normal"))
        {
            style.unsupportedFeature = entry;
        }
        else if ((name == "stroke-dasharray" && entry != "none")
            || (name == "stroke-linecap" && entry != "butt")
            || (name == "stroke-linejoin" && entry != "round" && entry != "miter"))
        {
            style.unsupportedStroke = entry;
        }
    }
    if (style.strokeWidth < 0)
    {
        throw invalid;
    }
    return style;
}

bool validClip(const Glimit &clip)
{
    return clip.xmin < clip.xmax && clip.ymin < clip.ymax;
}

Glimit intersection(const Glimit &a, const Glimit &b)
{
    return {std::max(a.xmin, b.xmin), std::min(a.xmax, b.xmax),
        std::max(a.ymin, b.ymin), std::min(a.ymax, b.ymax)};
}

Gpoint coordinate(DrawingPoint point)
{
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || std::abs(point.x) > 1e6 || std::abs(point.y) > 1e6)
    {
        throw invalid;
    }
    return {static_cast<Gfloat>(point.x), static_cast<Gfloat>(point.y)};
}

class SvgDrawing
{
public:
    SvgDrawing(const XMLElement &root, Rect port, Rect view)
        : root(root), view(view), span(std::max(port.width, port.height)),
        frame{0, static_cast<Gfloat>(port.width / span), 0, static_cast<Gfloat>(port.height / span)},
        viewport(viewTransform(view, port, value(root, "preserveAspectRatio")).then(
            {1 / span, 0, 0, -1 / span, 0, port.height / span}))
    {
        indexIds(root, 0);
    }

    gks::DrawingItems render()
    {
        visit(root, {}, viewport, frame, 0);
        return std::move(items);
    }

private:
    void indexIds(const XMLElement &element, unsigned depth)
    {
        if (depth > 64)
        {
            throw GERROR_GKS_STORAGE_OVERFLOW;
        }
        const std::string_view id = value(element, "id");
        if (!id.empty() && !ids.emplace(id, &element).second)
        {
            throw invalid;
        }
        for (const XMLElement *child = element.FirstChildElement(); child; child = child->NextSiblingElement())
        {
            indexIds(*child, depth + 1);
        }
    }

    double xLength(const XMLElement &element, const char *name) const
    {
        return length(value(element, name), view.width);
    }

    double yLength(const XMLElement &element, const char *name) const
    {
        return length(value(element, name), view.height);
    }

    Rect rectangle(const XMLElement &element) const
    {
        const Rect rect{xLength(element, "x"), yLength(element, "y"),
            xLength(element, "width"), yLength(element, "height")};
        if (rect.width < 0 || rect.height < 0)
        {
            throw invalid;
        }
        return rect;
    }

    Glimit clipped(const Glimit &current, const DrawingTransform &transform, std::string_view url) const
    {
        if (url.empty() || url == "none")
        {
            return current;
        }
        if (url.size() <= 6 || url.substr(0, 5) != "url(#" || url.back() != ')')
        {
            throw unsupported;
        }
        const auto entry = ids.find(url.substr(5, url.size() - 6));
        if (entry == ids.end())
        {
            throw invalid;
        }
        const XMLElement &definition = *entry->second;
        const std::string_view units = value(definition, "clipPathUnits");
        const XMLElement *shape = definition.FirstChildElement();
        if (std::string_view(definition.Name()) != "clipPath" || !shape || shape->NextSiblingElement()
            || std::string_view(shape->Name()) != "rect" || (!units.empty() && units != "userSpaceOnUse")
            || !value(definition, "clip-path").empty()
            || !value(*shape, "clip-path").empty()
            || xLength(*shape, "rx") != 0 || yLength(*shape, "ry") != 0)
        {
            throw unsupported;
        }
        const DrawingTransform local = gks::readSvgTransform(value(*shape, "transform"))
            .then(gks::readSvgTransform(value(definition, "transform"))).then(transform);
        const double tolerance = (std::abs(local.a) + std::abs(local.b)
            + std::abs(local.c) + std::abs(local.d)) * 1e-10;
        if (!((std::abs(local.b) <= tolerance && std::abs(local.c) <= tolerance)
            || (std::abs(local.a) <= tolerance && std::abs(local.d) <= tolerance)))
        {
            throw unsupported;
        }
        const Rect rect = rectangle(*shape);
        const Gpoint first = coordinate(local.map({rect.x, rect.y}));
        const Gpoint last = coordinate(local.map({rect.x + rect.width, rect.y + rect.height}));
        return intersection(current, {std::min(first.x, last.x), std::max(first.x, last.x),
            std::min(first.y, last.y), std::max(first.y, last.y)});
    }

    void visit(const XMLElement &element, Style style, const DrawingTransform &outer,
        Glimit clip, unsigned depth)
    {
        const std::string_view name = element.Name();
        if (name == "title" || name == "desc" || name == "metadata" || name == "defs")
        {
            return;
        }
        const std::map<std::string_view, std::string_view> attributes = properties(element);
        if (!active(attributes))
        {
            return;
        }
        style = styled(attributes, style, std::hypot(view.width, view.height) / std::sqrt(2.0));
        const auto local = attributes.find("transform");
        const DrawingTransform transform = local == attributes.end() ? outer
            : gks::readSvgTransform(local->second).then(outer);
        if (const auto attr = attributes.find("clip-path"); attr != attributes.end())
        {
            clip = clipped(clip, transform, attr->second);
        }
        if (!validClip(clip))
        {
            return;
        }
        if (name == "g" || (name == "svg" && depth == 0))
        {
            for (const XMLElement *child = element.FirstChildElement(); child; child = child->NextSiblingElement())
            {
                visit(*child, style, transform, clip, depth + 1);
            }
            return;
        }
        if (!style.visible)
        {
            return;
        }
        if (!style.unsupportedFeature.empty())
        {
            throw unsupported;
        }
        const double scale = std::hypot(transform.a, transform.b)
            + std::hypot(transform.c, transform.d);
        if (!std::isfinite(scale))
        {
            throw invalid;
        }
        if (scale <= 0)
        {
            return;
        }
        const double tolerance = 1.0 / (8192 * scale);
        const SvgContours contours = geometry(element, name, tolerance);
        paintContours(contours, style, transform, clip);
    }

    SvgContours geometry(const XMLElement &element, std::string_view name, double tolerance) const
    {
        if (name == "path")
        {
            return gks::readSvgPath(value(element, "d"), tolerance);
        }
        if (name == "rect")
        {
            return {rectanglePath(element, tolerance)};
        }
        if (name == "circle" || name == "ellipse")
        {
            const bool circle = name == "circle";
            const double rx = circle ? length(value(element, "r"), std::hypot(view.width, view.height) / std::sqrt(2.0))
                : xLength(element, "rx");
            const double ry = circle ? rx : yLength(element, "ry");
            return {ellipse({xLength(element, "cx"), yLength(element, "cy")}, rx, ry, tolerance)};
        }
        if (name == "line")
        {
            return {{{xLength(element, "x1"), yLength(element, "y1")},
                {xLength(element, "x2"), yLength(element, "y2")}}};
        }
        if (name == "polyline" || name == "polygon")
        {
            gks::SvgNumbers values(value(element, "points"));
            SvgContour path;
            while (!values.empty())
            {
                path.push_back({values.number(), values.number()});
                if (path.size() >= maxPoints)
                {
                    throw GERROR_GKS_STORAGE_OVERFLOW;
                }
            }
            if (name == "polygon" && !path.empty())
            {
                path.push_back(path.front());
            }
            return {std::move(path)};
        }
        throw unsupported;
    }

    static SvgContour ellipse(DrawingPoint center, double rx, double ry, double tolerance)
    {
        if (rx < 0 || ry < 0)
        {
            throw invalid;
        }
        if (rx == 0 || ry == 0)
        {
            return {};
        }
        SvgContour path{{center.x + rx, center.y}};
        gks::appendSvgArc(path, {center.x, center.y + ry}, rx, ry, 0, false, true, tolerance);
        gks::appendSvgArc(path, {center.x - rx, center.y}, rx, ry, 0, false, true, tolerance);
        gks::appendSvgArc(path, {center.x, center.y - ry}, rx, ry, 0, false, true, tolerance);
        gks::appendSvgArc(path, path.front(), rx, ry, 0, false, true, tolerance);
        return path;
    }

    SvgContour rectanglePath(const XMLElement &element, double tolerance) const
    {
        const Rect rect = rectangle(element);
        if (rect.width == 0 || rect.height == 0)
        {
            return {};
        }
        const double width = rect.x + rect.width;
        const double height = rect.y + rect.height;
        double rx = xLength(element, "rx");
        double ry = yLength(element, "ry");
        if (value(element, "rx").empty()) { rx = ry; }
        if (value(element, "ry").empty()) { ry = rx; }
        if (rx < 0 || ry < 0)
        {
            throw invalid;
        }
        rx = std::min(rx, rect.width / 2);
        ry = std::min(ry, rect.height / 2);
        if (rx == 0 || ry == 0)
        {
            return {{rect.x, rect.y}, {width, rect.y}, {width, height}, {rect.x, height}, {rect.x, rect.y}};
        }
        SvgContour path{{rect.x + rx, rect.y}, {width - rx, rect.y}};
        gks::appendSvgArc(path, {width, rect.y + ry}, rx, ry, 0, false, true, tolerance);
        path.push_back({width, height - ry});
        gks::appendSvgArc(path, {width - rx, height}, rx, ry, 0, false, true, tolerance);
        path.push_back({rect.x + rx, height});
        gks::appendSvgArc(path, {rect.x, height - ry}, rx, ry, 0, false, true, tolerance);
        path.push_back({rect.x, rect.y + ry});
        gks::appendSvgArc(path, path.front(), rx, ry, 0, false, true, tolerance);
        return path;
    }

    static std::optional<Gcobundl> paintWithOpacity(std::string_view selected,
        std::string_view currentColor, double opacity)
    {
        const std::optional<Gcobundl> color = opacity > 0 ? paint(selected == "currentColor" ? currentColor : selected)
            : std::nullopt;
        if (color && opacity < 1)
        {
            throw unsupported;
        }
        return color;
    }

    void paintContours(const SvgContours &contours, const Style &style, const DrawingTransform &transform,
        const Glimit &clip)
    {
        const std::optional<Gcobundl> fill = paintWithOpacity(style.fill, style.color, style.fillOpacity);
        const std::optional<Gcobundl> stroke = style.strokeWidth > 0
            ? paintWithOpacity(style.stroke, style.color, style.strokeOpacity) : std::nullopt;
        if (stroke && !style.unsupportedStroke.empty())
        {
            throw unsupported;
        }
        std::vector<std::vector<Gpoint>> paths;
        for (const SvgContour &contour : contours)
        {
            if (contour.size() < 2)
            {
                continue;
            }
            if (contour.size() > maxPoints - pointCount)
            {
                throw GERROR_GKS_STORAGE_OVERFLOW;
            }
            pointCount += contour.size();
            std::vector<Gpoint> &path = paths.emplace_back();
            path.reserve(contour.size());
            for (DrawingPoint point : contour)
            {
                path.push_back(coordinate(transform.map(point)));
            }
        }
        if (fill)
        {
            fillPaths(paths, clip, *fill, style.evenOdd);
        }
        if (stroke)
        {
            const double x = std::hypot(transform.a, transform.b);
            const double y = std::hypot(transform.c, transform.d);
            const double dot = transform.a * transform.c + transform.b * transform.d;
            if (std::abs(x - y) > std::max(x, y) * 1e-7 || std::abs(dot) > x * y * 1e-7)
            {
                strokeAreas(contours, transform, clip, *stroke, style.strokeWidth / 2);
                return;
            }
            const double cross = transform.a * transform.d - transform.b * transform.c;
            const Gfloat width = static_cast<Gfloat>(style.strokeWidth * std::sqrt(std::abs(cross)));
            if (!std::isfinite(width))
            {
                throw invalid;
            }
            if (width > 0)
            {
                for (std::vector<Gpoint> &path : paths)
                {
                    gks::RetainedPolyline line{std::move(path), GLN_SOLID, 0, width, clip, true};
                    queue(line, *stroke);
                }
            }
        }
    }

    void strokeAreas(const SvgContours &contours, const DrawingTransform &transform,
        const Glimit &clip, const Gcobundl &color, double radius)
    {
        std::vector<std::vector<Gpoint>> pieces;
        const double stretch = std::hypot(transform.a, transform.b) + std::hypot(transform.c, transform.d);
        std::size_t vertices = 0;
        const auto add = [&](const SvgContour &source) {
            if (source.size() > maxPoints - vertices)
            {
                throw GERROR_GKS_STORAGE_OVERFLOW;
            }
            vertices += source.size();
            std::vector<Gpoint> &path = pieces.emplace_back();
            path.reserve(source.size());
            for (DrawingPoint point : source)
            {
                path.push_back(coordinate(transform.map(point)));
            }
        };
        for (const SvgContour &contour : contours)
        {
            if (contour.size() < 2)
            {
                continue;
            }
            const bool closed = contour.front().x == contour.back().x && contour.front().y == contour.back().y;
            for (std::size_t i = 1; i < contour.size(); ++i)
            {
                const DrawingPoint a = contour[i - 1];
                const DrawingPoint b = contour[i];
                const double dx = b.x - a.x;
                const double dy = b.y - a.y;
                const double side = std::hypot(dx, dy);
                if (side <= 0)
                {
                    continue;
                }
                const DrawingPoint offset{-dy / side * radius, dx / side * radius};
                add({{a.x + offset.x, a.y + offset.y}, {a.x - offset.x, a.y - offset.y},
                    {b.x - offset.x, b.y - offset.y}, {b.x + offset.x, b.y + offset.y}});
                if (closed || i + 1 < contour.size())
                {
                    add(ellipse(b, radius, radius, 1.0 / (8192 * stretch)));
                }
            }
        }
        fillPaths(pieces, clip, color, false);
    }

    void fillPaths(const std::vector<std::vector<Gpoint>> &paths, const Glimit &clip,
        const Gcobundl &color, bool evenOdd)
    {
        const std::unique_ptr<TESStesselator, decltype(&tessDeleteTess)> tess(tessNewTess(nullptr), tessDeleteTess);
        if (!tess)
        {
            throw GERROR_GKS_STORAGE_OVERFLOW;
        }
        bool any = false;
        for (const std::vector<Gpoint> &path : paths)
        {
            if (path.size() < 3)
            {
                continue;
            }
            std::vector<std::array<TESSreal, 2>> vertices;
            vertices.reserve(path.size());
            for (Gpoint point : path)
            {
                vertices.push_back({static_cast<TESSreal>(point.x), static_cast<TESSreal>(point.y)});
            }
            tessAddContour(tess.get(), 2, vertices.data(), sizeof(vertices.front()), static_cast<int>(vertices.size()));
            any = true;
        }
        if (!any)
        {
            return;
        }
        if (!tessTesselate(tess.get(), evenOdd ? TESS_WINDING_ODD : TESS_WINDING_NONZERO,
                TESS_POLYGONS, 3, 2, nullptr))
        {
            throw invalid;
        }
        const TESSreal *vertices = tessGetVertices(tess.get());
        const TESSindex *triangles = tessGetElements(tess.get());
        for (int i = 0; i < tessGetElementCount(tess.get()); ++i)
        {
            gks::FillArea area{{}, clip, GSOLID, 1, 0};
            for (int edge = 0; edge < 3; ++edge)
            {
                const TESSindex index = triangles[3 * i + edge];
                if (index != TESS_UNDEF)
                {
                    area.points.push_back({vertices[2 * index], vertices[2 * index + 1]});
                }
            }
            if (area.points.size() == 3)
            {
                queue(area, color);
            }
        }
    }

    void queue(const gks::RetainedPrimitive &primitive, const Gcobundl &color)
    {
        if (items.size() >= maxPoints)
        {
            throw GERROR_GKS_STORAGE_OVERFLOW;
        }
        items.push_back(gks::encodeMetafilePrimitive(primitive, {}, {}, 0, {color}));
    }

    const XMLElement &root;
    const Rect view;
    const double span;
    const Glimit frame;
    const DrawingTransform viewport;
    std::map<std::string_view, const XMLElement *> ids;
    gks::DrawingItems items;
    std::size_t pointCount = 0;
};

gks::DrawingItems readSvg(std::string_view contents)
{
    tinyxml2::XMLDocument document;
    if (contents.find('\0') != contents.npos || document.Parse(contents.data(), contents.size()) != tinyxml2::XML_SUCCESS)
    {
        throw invalid;
    }
    const XMLElement *root = document.RootElement();
    if (!root || root->NextSiblingElement() || std::string_view(root->Name()) != "svg")
    {
        throw invalid;
    }
    for (const tinyxml2::XMLNode *node = document.FirstChild(); node; node = node->NextSibling())
    {
        if (node->ToUnknown())
        {
            throw unsupported;
        }
    }
    const Rect view = box(value(*root, "viewBox"), {0, 0, 300, 150});
    const Rect port{0, 0, length(value(*root, "width"), view.width, view.width),
        length(value(*root, "height"), view.height, view.height)};
    if (!(std::isfinite(port.width) && std::isfinite(port.height) && port.width > 0 && port.height > 0))
    {
        throw invalid;
    }
    const Rect coordinates = value(*root, "viewBox").empty() ? port : view;
    return SvgDrawing(*root, port, coordinates).render();
}
}

std::unique_ptr<gks::Workstation> gks::openSvgInput(const Gconn *connection)
{
    return openDrawingInput(connection, readSvg);
}
