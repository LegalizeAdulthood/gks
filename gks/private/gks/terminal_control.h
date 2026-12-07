#pragma once

#include <gks/gks.h>

#include <string>
#include <vector>

namespace gks
{
class TerminalProtocol;
class Workstation;

TerminalProtocol *characterTerminalProtocol(Workstation &workstation);

class TerminalNativePolyline
{
public:
    virtual ~TerminalNativePolyline() = default;
    virtual bool tryNativePolyline(const std::vector<Gpoint> &points,
        const Gtran &transform, Gint lineType, Gint color, const Glimit *clip,
        std::string &output) = 0;
};
}
