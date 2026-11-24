#pragma once

#include <gks/workstation.h>

#include <sstream>
#include <variant>

namespace gks
{
// Record IDs follow the GKSM item kinds. This file version stores
// self-contained normalized primitives in length-prefixed payloads.
enum class MetafileItem : Gint
{
    End = 0, Clear = 1, Redraw = 2, Update = 3, Deferral = 4, Message = 5,
    Polyline = 11, Polymarker = 12, Text = 13, Fill = 14, CellArray = 15,
    Color = 56, Window = 71, Viewport = 72, CreateSegment = 81,
    CloseSegment = 82, RenameSegment = 83, DeleteSegment = 84,
    SegmentTransform = 91, Visibility = 92, Highlight = 93, Priority = 94
};

struct RetainedPolyline
{
    std::vector<Gpoint> points;
    Gint lineType;
    Gint colorIndex;
    Gfloat widthScale;
    std::optional<Glimit> clip;
};

struct RetainedPolymarker
{
    std::vector<Gpoint> centers;
    std::optional<Glimit> clip;
    Gint type;
    Gfloat size;
    Gint colorIndex;
};

using RetainedPrimitive =
    std::variant<RetainedPolyline, RetainedPolymarker, gks::Text, gks::FillArea, gks::CellArray>;

std::optional<RetainedPrimitive> decodeMetafilePrimitive(MetafileItem type, std::string_view data);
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
