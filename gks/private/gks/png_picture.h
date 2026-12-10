#pragma once

#include <gks/outline_path.h>
#include <gks/raster_cell.h>

#include <new>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace gks
{
struct PngFrame
{
    std::string samples;
    bool drawn = false;
};

class PngPicture
{
public:
    explicit PngPicture(Gipoint size) : dimensions(size) {}

    Gipoint size() const { return dimensions; }
    bool empty() const { return entries.empty(); }
    bool good() const { return !failed; }
    void clear() { entries.clear(); }

    void stroke(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint color, Gfloat width, const Glimit *clip);
    void dots(const Gpoint *centers, std::size_t count, const Gtran &transform,
        const Glimit *clip, Gint color);
    void fill(const FillArea &area, const Gtran &transform);
    void cells(const CellArray &array, const Gtran &transform);
    void outline(const OutlineShape &shape, const Gtran &transform, Gint color, const Glimit *clip);
    std::optional<PngFrame> rasterize(const std::vector<Gcobundl> &palette) const;

private:
    struct Stroke
    {
        std::vector<Gpoint> points;
        std::optional<Glimit> clip;
        Gint lineType;
        Gint color;
        Gfloat width;
    };

    struct Dots
    {
        Dots(const Gpoint *centers, std::size_t count, std::optional<Glimit> clip, Gint color)
            : points(centers, centers + count), clip(clip), color(color)
        {
        }

        std::vector<Gpoint> points;
        std::optional<Glimit> clip;
        Gint color;
    };

    struct Outline
    {
        OutlineShape shape;
        std::optional<Glimit> clip;
        Gint color;
    };

    struct Entry
    {
        Gtran transform;
        std::variant<Stroke, Dots, FillArea, CellArray, Outline> primitive;
    };

    class Renderer;

    template<typename Primitive, typename... Args>
    void record(const Gtran &transform, Args &&...args)
    {
        if (failed)
        {
            return;
        }
        try
        {
            entries.push_back({transform, Primitive{std::forward<Args>(args)...}});
        }
        catch (const std::bad_alloc &)
        {
            failed = true;
        }
    }

    Gipoint dimensions;
    // Keep color indices until frame write so palette changes also affect
    // coverage from earlier primitives in the same frame.
    std::vector<Entry> entries;
    bool failed = false;
};
}
