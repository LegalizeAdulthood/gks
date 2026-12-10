#pragma once

#include <gks/gdp.h>
#include <gks/workstation.h>

#include <sstream>
#include <variant>

namespace gks
{
// Record IDs follow the GKSM item kinds. This file version stores
// normalized primitives in length-prefixed payloads. Segment primitives
// may carry their original aspect flags and bundle index.
enum class MetafileItem : Gint
{
    End = 0, Clear = 1, Redraw = 2, Update = 3, Deferral = 4, Message = 5,
    Polyline = 11, Polymarker = 12, Text = 13, Fill = 14, CellArray = 15,
    LineRepresentation = 51, MarkerRepresentation = 52, TextRepresentation = 53,
    FillRepresentation = 54, PatternRepresentation = 55, Color = 56,
    Window = 71, Viewport = 72, PhysicalViewport = 73, CreateSegment = 81,
    CloseSegment = 82, RenameSegment = 83, DeleteSegment = 84,
    SegmentTransform = 91, Visibility = 92, Highlight = 93, Priority = 94, Detectability = 95
};

struct RetainedPolyline
{
    std::vector<Gpoint> points;
    Gint lineType;
    Gint colorIndex;
    Gfloat widthScale;
    std::optional<Glimit> clip;
    bool widthInNdc = false;
    std::shared_ptr<const GdpPath> curve;
};

struct RetainedPolymarker
{
    std::vector<Gpoint> centers;
    std::optional<Glimit> clip;
    Gint type;
    Gfloat size;
    Gint colorIndex;
    Gpoint markerUp{0, 1};
    bool sizeInNdc = false;
};

using RetainedPrimitive =
    std::variant<RetainedPolyline, RetainedPolymarker, gks::Text, gks::FillArea, gks::CellArray>;

struct PrimitiveBinding
{
    Gasfs aspects;
    Gint index;
};

struct PrimitiveTransform
{
    Gfloat matrix[2][3];
};

struct MetafilePrimitive
{
    RetainedPrimitive value;
    std::optional<PrimitiveBinding> binding;
    std::optional<PrimitiveTransform> placement;
    Gint pickIdentifier = 0;
    std::vector<Gcobundl> colors;
};

struct MetafileItemData
{
    MetafileItem type;
    std::string payload;
};

MetafileItemData encodeMetafilePrimitive(const RetainedPrimitive &primitive,
    const std::optional<PrimitiveBinding> &binding,
    const std::optional<PrimitiveTransform> &placement, Gint pickIdentifier,
    const std::vector<Gcobundl> &colors = {});

bool writeMetafilePrimitive(Workstation &workstation, const RetainedPrimitive &primitive,
    const std::optional<PrimitiveBinding> &binding,
    const std::optional<PrimitiveTransform> &placement, Gint pickIdentifier);
std::optional<MetafilePrimitive> decodeMetafilePrimitive(MetafileItem type, std::string_view data);
std::optional<IndexedPattern> readMetafilePattern(std::istream &input, std::size_t limit);
bool metafileAtEnd(std::istream &input);
std::ostringstream metafilePayload();

template<typename... Values>
bool writeMetafileValues(Workstation &workstation, MetafileItem type, Values... values)
{
    std::ostringstream payload = metafilePayload();
    ((payload << values << ' '), ...);
    return workstation.writeMetafileItem(static_cast<Gint>(type), payload.str());
}

std::unique_ptr<Workstation> openMetafileInput(const Gconn *connection);
std::unique_ptr<Workstation> openMetafileOutput(const Gconn *connection);
}
