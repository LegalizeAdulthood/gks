#pragma once

#include <gks/text.h>

#include <array>
#include <functional>
#include <iosfwd>
#include <string_view>
#include <vector>

namespace gks
{
class Workstation;
struct FillArea;

enum class OutlineVerb { Move, Line, Cubic };

struct OutlineCommand
{
    OutlineVerb verb;
    std::array<Gpoint, 3> points{};
};

struct OutlineShape
{
    std::vector<OutlineCommand> commands;
    bool evenOdd = false;
};

class OutlineOutput
{
public:
    virtual ~OutlineOutput() = default;
    virtual bool fillOutline(const OutlineShape &shape, const Gtran &transform,
        Gint color, const Glimit *clip) = 0;
};

using OutlineFillVisitor = std::function<void(const FillArea &area)>;
using OutlineVisitor = std::function<void(const OutlineShape &shape)>;
using OutlinePointMap = std::function<Gpoint(Gpoint point)>;

struct OutlineOperators
{
    std::string_view move;
    std::string_view line;
    std::string_view cubic;
    std::string_view close;
    bool prefix;
};

void writeOutline(std::ostream &output, const OutlineShape &shape, const OutlineOperators &operators);
std::optional<Glimit> outlineControlBounds(const OutlineShape &shape);
void mapOutline(OutlineShape &shape, const OutlinePointMap &map);
bool forEachOutlineGlyph(const Text &text, const OutlineVisitor &visit);
bool forEachOutlineFill(const Text &text, double scale, const OutlineFillVisitor &visit);
bool drawOutlineText(Workstation &workstation, const Text &text, const Gtran &transform);
}
