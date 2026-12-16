#pragma once

#include <gks/display_escapes.h>
#include <gks/text.h>
#include <gks/gkserror.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace gks
{
std::vector<Gcobundl> makeWorkstationColorTable(Gint capacity,
    const Gcobundl *defaults, Gint predefined);

struct FillFacilities
{
    Gint interiors;
    const Gflinter *styles;
    Gintlist hatches;
    Gint bundles;
};

struct IndexedPattern
{
    Gidim dimensions;
    std::vector<Gint> colors;
};

struct GdpPath;
struct GdpStroke;

struct FillArea
{
    std::vector<Gpoint> points;
    std::optional<Glimit> clip;
    Gflinter interior;
    Gint styleIndex;
    Gint colorIndex;
    Gpoint patternWidth;
    Gpoint patternHeight;
    Gpoint patternReference;
    std::shared_ptr<const IndexedPattern> indexedPattern;
    std::shared_ptr<const GdpPath> curve;
};

struct CellArray
{
    Grect rectangle;
    Gidim dimensions;
    std::size_t rowStride;
    std::vector<Gint> colors;
    std::optional<Glimit> clip;

    // Indices address the original grid. Clip the resulting cells, not the grid.
    Grect cellRectangle(Guint column, Guint row) const
    {
        const auto edge = [](Gfloat first, Gfloat last, Guint index, Guint count)
        {
            const double fraction = static_cast<double>(index) / count;
            return static_cast<Gfloat>((1.0 - fraction) * first + fraction * last);
        };
        return {
            {edge(rectangle.ul.x, rectangle.lr.x, column, dimensions.x_dim),
                edge(rectangle.ul.y, rectangle.lr.y, row, dimensions.y_dim)},
            {edge(rectangle.ul.x, rectangle.lr.x, column + 1, dimensions.x_dim),
                edge(rectangle.ul.y, rectangle.lr.y, row + 1, dimensions.y_dim)}
        };
    }

    Gint colorAt(Guint column, Guint row) const
    {
        return colors[row * rowStride + column];
    }
};

class RequestInput;
struct ResidentSegmentEdit;
class Workstation;
using SegmentMotionDraw = std::function<void(Workstation &target)>;

enum class ColorRead { Unavailable, Complete, Failed };

struct ResidentSegmentIdRange
{
    Gint first;
    Gint last;
};

class Workstation
{
public:
    virtual ~Workstation() = default;
    virtual void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) {}
    // Return false to request the shared vector rendering for this marker.
    virtual bool drawMarker([[maybe_unused]] const Gpoint &center,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] const Glimit *clip,
        [[maybe_unused]] Gint type, [[maybe_unused]] Gfloat size,
        [[maybe_unused]] Gint colorIndex, [[maybe_unused]] Gfloat deviceRadius) { return false; }
    virtual bool drawOrientedMarker(const Gpoint &center, const Gtran &transform,
        const Glimit *clip, Gint type, Gfloat size, Gint colorIndex, Gfloat deviceRadius,
        [[maybe_unused]] const Gpoint &markerUp)
    {
        return drawMarker(center, transform, clip, type, size, colorIndex, deviceRadius);
    }
    virtual std::size_t drawDotBatch([[maybe_unused]] const Gpoint *centers,
        [[maybe_unused]] std::size_t count, [[maybe_unused]] const Gtran &transform,
        [[maybe_unused]] const Glimit *clip, [[maybe_unused]] Gint colorIndex) { return 0; }
    virtual bool drawGdp([[maybe_unused]] const GdpPath &curve,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] const GdpStroke &stroke,
        [[maybe_unused]] const Glimit *clip) { return false; }
    virtual bool fillGdp([[maybe_unused]] const GdpPath &curve,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] const FillArea &area)
    {
        return false;
    }
    virtual void fillArea([[maybe_unused]] const FillArea &area,
        [[maybe_unused]] const Gtran &transform) {}
    virtual void cellArray([[maybe_unused]] const CellArray &array,
        [[maybe_unused]] const Gtran &transform) {}
    virtual void drawText([[maybe_unused]] const Text &text,
        [[maybe_unused]] const Gtran &transform) {}
    virtual bool textExtent([[maybe_unused]] const Text &text,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gextent &extent) const
    {
        return false;
    }
    virtual void setColor([[maybe_unused]] Gint index,
        [[maybe_unused]] const Gcobundl &color) {}
    virtual ColorRead readColors([[maybe_unused]] Gint first,
        [[maybe_unused]] std::size_t count, [[maybe_unused]] Gcobundl *colors) const
    {
        return ColorRead::Unavailable;
    }
    virtual std::optional<Gint> realizableColorCount() const { return std::nullopt; }
    virtual std::optional<Gipoint> rasterSize() const { return std::nullopt; }
    virtual bool supportsInteractiveInput() const { return false; }
    virtual Gint valuatorCount(Gint profileCount) const { return profileCount; }
    virtual RequestInput *requestInput() { return nullptr; }
    virtual GError exchangePlotterPen([[maybe_unused]] const Gcobundl &ink,
        [[maybe_unused]] Gibm7371penhandler handler, [[maybe_unused]] void *context)
    {
        return GERROR_INVALID_CONNID;
    }
    virtual bool supportsDevicePixelReadback([[maybe_unused]] Gpixelformat format) const
    {
        return false;
    }
    virtual bool readDevicePixels([[maybe_unused]] const Gpixelread &request,
        [[maybe_unused]] Gint *pixels) { return false; }
    virtual bool supportsPixelReadback() const { return false; }
    // The origin is in upward device coordinates. Rows run down the surface.
    virtual bool readPixels([[maybe_unused]] Gipoint upperLeft,
        [[maybe_unused]] Gipoint dimensions, [[maybe_unused]] Gint *colors,
        [[maybe_unused]] std::size_t stride) const { return false; }
    virtual bool schedulesSegmentMotion() const { return false; }
    virtual void drawSegmentMotion(const std::vector<SegmentMotionDraw> &draws)
    {
        for (const SegmentMotionDraw &draw : draws)
        {
            draw(*this);
        }
    }
    virtual bool supportsResidentSegments() const { return false; }
    virtual ResidentSegmentIdRange residentSegmentIdRange() const { return {1, 32767}; }
    // The segment name in attributes is a workstation-local ID.
    virtual bool beginResidentSegment([[maybe_unused]] const Gsegattr &attributes) { return false; }
    virtual bool endResidentSegment() { return false; }
    virtual bool redisplayResidentSegments() { return false; }
    virtual bool editResidentSegment([[maybe_unused]] const ResidentSegmentEdit &edit) { return false; }
    virtual void setViewport([[maybe_unused]] const Glimit &viewport) {}
    virtual bool clear(Gclrflag flag) { return true; }
    virtual bool clearForRegeneration() { return clear(GALWAYS); }
    // Report the new client size when a backing surface was resized.
    virtual bool prepareRegeneration([[maybe_unused]] Gipoint &newSize) { return true; }
    virtual GError inspectMetafileItem([[maybe_unused]] Ggksmit &item)
    {
        return GERROR_WS_NOT_MI;
    }
    virtual GError readMetafileItem([[maybe_unused]] Gint length, [[maybe_unused]] Gchar *data)
    {
        return GERROR_WS_NOT_MI;
    }
    virtual bool writeMetafileItem([[maybe_unused]] Gint type,
        [[maybe_unused]] std::string_view data) { return false; }
    virtual bool message([[maybe_unused]] const Gchar *text) { return true; }
    virtual bool update() { return true; }
    virtual bool close() { return true; }
};

// A null result means the backend could not open the connection.
using WorkstationFactory = std::function<std::unique_ptr<Workstation>(const Gconn *connection)>;

void setWorkstationFactoryForTest(WorkstationFactory factory);
}
