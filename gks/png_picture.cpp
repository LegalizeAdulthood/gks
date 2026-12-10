#include <gks/png_picture.h>

#include <gks/file_samples.h>
#include <gks/postscript.h>
#include <gks/raster_pattern.h>
#include <gks/raster_picture.h>

#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>

namespace
{
std::optional<Glimit> savedClip(const Glimit *clip)
{
    return clip ? std::optional<Glimit>(*clip) : std::nullopt;
}

const Glimit *clipPointer(const std::optional<Glimit> &clip)
{
    return clip ? &*clip : nullptr;
}

bool validScale(Gfloat scale)
{
    return scale > 0 && std::isfinite(scale);
}

std::vector<std::uint32_t> packedColors(const std::vector<Gcobundl> &palette)
{
    std::vector<std::uint32_t> colors;
    colors.reserve(palette.size());
    for (const Gcobundl &color : palette)
    {
        colors.push_back((static_cast<std::uint32_t>(gks::colorSample(color.red)) << 16)
            | (static_cast<std::uint32_t>(gks::colorSample(color.green)) << 8) | gks::colorSample(color.blue));
    }
    return colors;
}

std::uint32_t sample(const unsigned char *row, Gint column)
{
    std::uint32_t pixel;
    std::memcpy(&pixel, row + static_cast<std::size_t>(column) * sizeof(pixel), sizeof(pixel));
    return pixel;
}
}

class gks::PngPicture::Renderer
{
public:
    Renderer(Gipoint size, CellPixelRect tile, const std::vector<Gcobundl> &palette)
        : dimensions(size), tile(tile), colors(packedColors(palette)),
          surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tile.width(), tile.height()),
              cairo_surface_destroy),
          context(cairo_create(surface.get()), cairo_destroy)
    {
        cairo_translate(context.get(), -tile.left, -tile.top);
        cairo_set_antialias(context.get(), CAIRO_ANTIALIAS_GRAY);
        cairo_set_line_cap(context.get(), CAIRO_LINE_CAP_SQUARE);
        cairo_set_line_join(context.get(), CAIRO_LINE_JOIN_ROUND);
    }

    bool good() const
    {
        return cairo_status(context.get()) == CAIRO_STATUS_SUCCESS
            && cairo_surface_status(surface.get()) == CAIRO_STATUS_SUCCESS;
    }

    void draw(const Stroke &stroke, const Gtran &transform)
    {
        const Gfloat scale = workstationScale(transform);
        if (!validScale(scale) || !std::isfinite(stroke.width))
        {
            return;
        }
        const MarkerPixelClip bounds = clipBounds(transform, clipPointer(stroke.clip), scale);
        if (!hasPixels(bounds))
        {
            return;
        }

        cairo_save(context.get());
        clipTo(bounds);
        source(stroke.color);
        cairo_set_line_width(context.get(), std::round(std::clamp(stroke.width, 1.0f, 64.0f)));
        forEachDevicePolyline(stroke.points, transform, [&](const std::vector<Gpoint> &points) {
            forEachDashedPolyline(points, stroke.lineType, [&](const std::vector<Gpoint> &run) {
                appendPath(run);
            });
        });
        cairo_stroke(context.get());
        cairo_restore(context.get());
    }

    void draw(const Dots &dots, const Gtran &transform)
    {
        for (const Gpoint &point : dots.points)
        {
            const std::optional<CellPixelRect> dot =
                rasterDotPixel(point, transform, clipPointer(dots.clip), dimensions);
            if (dot)
            {
                paint(*dot, dots.color);
            }
        }
    }

    void draw(const FillArea &area, const Gtran &transform)
    {
        switch (area.interior)
        {
        case GHOLLOW:
        {
            std::vector<Gpoint> path = area.points;
            path.push_back(path.front());
            draw(Stroke{std::move(path), area.clip, GLN_SOLID, area.colorIndex, 1}, transform);
            return;
        }
        case GHATCH:
            forEachGliHatchSpan(area.points, transform.w, clipPointer(area.clip), area.styleIndex,
                [&](const std::vector<Gpoint> &path) {
                    draw(Stroke{path, area.clip, GLN_SOLID, area.colorIndex, 1}, transform);
                });
            return;
        case GPATTERN:
            if (fillPath(area, transform, true) || rasterPattern(area, transform))
            {
                return;
            }
            [[fallthrough]];
        case GSOLID:
            fillPath(area, transform, false);
            return;
        }
    }

    void draw(const CellArray &array, const Gtran &transform)
    {
        forEachRasterCell(array, transform, dimensions, [&](const CellPixelRect &cell, Gint color) {
            paint(cell, color);
        });
    }

    void draw(const Outline &outline, const Gtran &transform)
    {
        const Gfloat scale = workstationScale(transform);
        if (!validScale(scale))
        {
            return;
        }
        const MarkerPixelClip bounds = clipBounds(transform, clipPointer(outline.clip), scale);
        if (!hasPixels(bounds))
        {
            return;
        }

        cairo_save(context.get());
        clipTo(bounds);
        source(outline.color);
        cairo_set_fill_rule(context.get(), outline.shape.evenOdd ? CAIRO_FILL_RULE_EVEN_ODD
            : CAIRO_FILL_RULE_WINDING);
        for (const OutlineCommand &command : outline.shape.commands)
        {
            const Gpoint first = mapWorkstationPoint(command.points[0], transform, scale);
            switch (command.verb)
            {
            case OutlineVerb::Move:
                cairo_move_to(context.get(), first.x + 0.5, row(first.y));
                break;
            case OutlineVerb::Line:
                cairo_line_to(context.get(), first.x + 0.5, row(first.y));
                break;
            case OutlineVerb::Cubic:
            {
                const Gpoint second = mapWorkstationPoint(command.points[1], transform, scale);
                const Gpoint last = mapWorkstationPoint(command.points[2], transform, scale);
                cairo_curve_to(context.get(), first.x + 0.5, row(first.y),
                    second.x + 0.5, row(second.y), last.x + 0.5, row(last.y));
                break;
            }
            }
        }
        cairo_fill(context.get());
        cairo_restore(context.get());
    }

    void store(PngFrame &frame)
    {
        // Cairo initially supplies transparent pixels. Inspect coverage before
        // compositing the background, since an untouched picture has no frame
        // to commit on clear even when commands were fully clipped.
        cairo_surface_flush(surface.get());
        const unsigned char *data = cairo_image_surface_get_data(surface.get());
        const Gint stride = cairo_image_surface_get_stride(surface.get());
        for (Gint y = 0; y < tile.height() && !frame.drawn; ++y)
        {
            const unsigned char *scan = data + static_cast<std::size_t>(y) * stride;
            for (Gint x = 0; x < tile.width() && !frame.drawn; ++x)
            {
                frame.drawn = (sample(scan, x) >> 24) != 0;
            }
        }

        cairo_set_operator(context.get(), CAIRO_OPERATOR_DEST_OVER);
        source(0);
        cairo_paint(context.get());
        cairo_surface_flush(surface.get());
        for (Gint y = 0; y < tile.height(); ++y)
        {
            const unsigned char *scan = data + static_cast<std::size_t>(y) * stride;
            const std::size_t offset = (static_cast<std::size_t>(tile.top + y) * dimensions.x + tile.left) * 3;
            char *output = frame.samples.data() + offset;
            for (Gint x = 0; x < tile.width(); ++x)
            {
                const std::uint32_t pixel = sample(scan, x);
                *output++ = static_cast<char>((pixel >> 16) & 255);
                *output++ = static_cast<char>((pixel >> 8) & 255);
                *output++ = static_cast<char>(pixel & 255);
            }
        }
    }

private:
    using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;

    double row(Gfloat y) const { return dimensions.y - 0.5 - y; }

    MarkerPixelClip clipBounds(const Gtran &transform, const Glimit *clip, Gfloat scale) const
    {
        MarkerPixelClip bounds = markerPixelClip(transform, clip, scale, dimensions.x, dimensions.y);
        bounds.left = std::max(bounds.left, static_cast<double>(tile.left));
        bounds.right = std::min(bounds.right, static_cast<double>(tile.right - 1));
        bounds.top = std::max(bounds.top, static_cast<double>(tile.top));
        bounds.bottom = std::min(bounds.bottom, static_cast<double>(tile.bottom - 1));
        return bounds;
    }

    static bool hasPixels(const MarkerPixelClip &bounds)
    {
        return bounds.left <= bounds.right && bounds.top <= bounds.bottom;
    }

    void clipTo(const MarkerPixelClip &bounds)
    {
        cairo_rectangle(context.get(), bounds.left, bounds.top,
            bounds.right - bounds.left + 1, bounds.bottom - bounds.top + 1);
        cairo_clip(context.get());
    }

    void source(Gint index)
    {
        const std::uint32_t pixel = colors[index];
        cairo_set_source_rgb(context.get(), ((pixel >> 16) & 255) / 255.0,
            ((pixel >> 8) & 255) / 255.0, (pixel & 255) / 255.0);
    }

    void paint(const CellPixelRect &rect, Gint color)
    {
        source(color);
        cairo_rectangle(context.get(), rect.left, rect.top, rect.width(), rect.height());
        cairo_fill(context.get());
    }

    void appendPath(const std::vector<Gpoint> &points)
    {
        if (points.empty())
        {
            return;
        }
        cairo_move_to(context.get(), points.front().x + 0.5, row(points.front().y));
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            cairo_line_to(context.get(), points[index].x + 0.5, row(points[index].y));
        }
    }

    bool fillPath(const FillArea &area, const Gtran &transform, bool patterned)
    {
        const Gfloat scale = workstationScale(transform);
        if (!validScale(scale))
        {
            return true;
        }
        const MarkerPixelClip bounds = clipBounds(transform, clipPointer(area.clip), scale);
        if (!hasPixels(bounds))
        {
            return true;
        }
        std::vector<Gpoint> points = clipFillContour(area.points, transform.w);
        if (points.size() < 3)
        {
            return true;
        }
        for (Gpoint &point : points)
        {
            point = mapWorkstationPoint(point, transform, scale);
        }

        cairo_save(context.get());
        clipTo(bounds);
        cairo_set_fill_rule(context.get(), CAIRO_FILL_RULE_EVEN_ODD);
        appendPath(points);
        if (patterned)
        {
            const bool drawn = fillPattern(area, transform, scale);
            cairo_new_path(context.get());
            cairo_restore(context.get());
            return drawn;
        }
        source(area.colorIndex);
        cairo_fill(context.get());
        cairo_restore(context.get());
        return true;
    }

    Surface patternImage(const IndexedPattern &pattern, const AffinePattern &sampling, const CellPixelRect &area)
    {
        Surface image(cairo_image_surface_create(CAIRO_FORMAT_RGB24, area.width(), area.height()),
            cairo_surface_destroy);
        if (cairo_surface_status(image.get()) != CAIRO_STATUS_SUCCESS)
        {
            return Surface(nullptr, cairo_surface_destroy);
        }

        cairo_surface_flush(image.get());
        unsigned char *data = cairo_image_surface_get_data(image.get());
        const Gint stride = cairo_image_surface_get_stride(image.get());
        for (Gint y = 0; y < area.height(); ++y)
        {
            unsigned char *scan = data + static_cast<std::size_t>(y) * stride;
            const Gfloat deviceY = static_cast<Gfloat>(dimensions.y - 1 - area.top - y);
            for (Gint x = 0; x < area.width(); ++x)
            {
                const Gint index = sampling.colorAt(pattern, {static_cast<Gfloat>(area.left + x), deviceY});
                const std::uint32_t pixel = colors[index];
                std::memcpy(scan + static_cast<std::size_t>(x) * sizeof(pixel), &pixel, sizeof(pixel));
            }
        }
        cairo_surface_mark_dirty(image.get());
        return image;
    }

    bool fillPattern(const FillArea &area, const Gtran &transform, Gfloat scale)
    {
        const AffinePattern sampling(mapWorkstationPoint(area.patternReference, transform, scale),
            {area.patternWidth.x * scale, area.patternWidth.y * scale},
            {area.patternHeight.x * scale, area.patternHeight.y * scale});
        if (!sampling.valid())
        {
            return false;
        }

        // Sample the indexed tile at device pixel centers. Cairo supplies
        // coverage for the polygon boundary without filtering the cell colors.
        cairo_clip(context.get());
        double left, top, right, bottom;
        cairo_clip_extents(context.get(), &left, &top, &right, &bottom);
        const CellPixelRect box{
            std::max(tile.left, static_cast<Gint>(std::floor(left))),
            std::max(tile.top, static_cast<Gint>(std::floor(top))),
            std::min(tile.right, static_cast<Gint>(std::ceil(right))),
            std::min(tile.bottom, static_cast<Gint>(std::ceil(bottom)))};
        if (box.width() <= 0 || box.height() <= 0)
        {
            return true;
        }

        const IndexedPattern &indexed = area.indexedPattern ? *area.indexedPattern : fileDefaultPattern();
        const Surface image = patternImage(indexed, sampling, box);
        if (!image)
        {
            return false;
        }
        cairo_set_source_surface(context.get(), image.get(), box.left, box.top);
        cairo_pattern_set_filter(cairo_get_source(context.get()), CAIRO_FILTER_NEAREST);
        cairo_paint(context.get());
        return true;
    }

    bool rasterPattern(const FillArea &area, const Gtran &transform)
    {
        const Gfloat scale = workstationScale(transform);
        if (!validScale(scale))
        {
            return false;
        }
        const MarkerPixelClip bounds = clipBounds(transform, clipPointer(area.clip), scale);
        if (!hasPixels(bounds))
        {
            return true;
        }
        const IndexedPattern &pattern = area.indexedPattern ? *area.indexedPattern : fileDefaultPattern();
        return drawAffinePattern(area, pattern, transform, scale, dimensions.y - 1, bounds,
            [&](Gint x, Gint y, Gint count, Gint color) { paint({x, y, x + count, y + 1}, color); });
    }

    Gipoint dimensions;
    CellPixelRect tile;
    std::vector<std::uint32_t> colors;
    Surface surface;
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context;
};

void gks::PngPicture::stroke(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
    Gint color, Gfloat width, const Glimit *clip)
{
    record<Stroke>(transform, points, savedClip(clip), lineType, color, width);
}

void gks::PngPicture::dots(const Gpoint *centers, std::size_t count, const Gtran &transform,
    const Glimit *clip, Gint color)
{
    if (count)
    {
        record<Dots>(transform, centers, count, savedClip(clip), color);
    }
}

void gks::PngPicture::fill(const FillArea &area, const Gtran &transform)
{
    if (area.points.size() >= 3)
    {
        record<FillArea>(transform, area);
    }
}

void gks::PngPicture::cells(const CellArray &array, const Gtran &transform)
{
    record<CellArray>(transform, array);
}

void gks::PngPicture::outline(const OutlineShape &shape, const Gtran &transform, Gint color,
    const Glimit *clip)
{
    record<Outline>(transform, shape, savedClip(clip), color);
}

std::optional<gks::PngFrame> gks::PngPicture::rasterize(const std::vector<Gcobundl> &palette) const
{
    if (!good())
    {
        return std::nullopt;
    }
    PngFrame frame{std::string(static_cast<std::size_t>(dimensions.x) * dimensions.y * 3, '\0')};
    // Cairo image surfaces have a per-axis limit. Tile very wide or tall
    // pictures so the workstation retains its existing pixel-count limit.
    constexpr Gint tileLimit = 16384;
    for (Gint top = 0; top < dimensions.y; top += tileLimit)
    {
        for (Gint left = 0; left < dimensions.x; left += tileLimit)
        {
            const CellPixelRect tile{left, top, std::min(left + tileLimit, dimensions.x),
                std::min(top + tileLimit, dimensions.y)};
            Renderer renderer(dimensions, tile, palette);
            for (const Entry &entry : entries)
            {
                std::visit([&](const auto &primitive) { renderer.draw(primitive, entry.transform); },
                    entry.primitive);
            }
            if (!renderer.good())
            {
                return std::nullopt;
            }
            renderer.store(frame);
            if (!renderer.good())
            {
                return std::nullopt;
            }
        }
    }
    return frame;
}
