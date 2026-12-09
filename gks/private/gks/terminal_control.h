#pragma once

#include <gks/gks.h>
#include <gks/gkserror.h>

#include <functional>
#include <string>
#include <vector>

struct Gdisplayview;

namespace gks
{
class TerminalByteSink;
class TerminalProtocol;
class Workstation;

TerminalProtocol *characterTerminalProtocol(Workstation &workstation);
void selectTerminalResidentPickId(Workstation &workstation, Gint id);
Gint terminalResidentPickIdLimit(Workstation &workstation);
GError writeCharacterTerminalControl(Workstation &workstation,
    const std::function<GError(std::string &output)> &control);
GError exchangeCharacterTerminalControl(Workstation &workstation,
    const std::function<GError(TerminalByteSink &sink, std::string &queuedInput)> &exchange);
GError setCharacterTerminalDisplayView(Workstation &workstation, const Gdisplayview &view);

class TerminalDisplayView
{
public:
    virtual ~TerminalDisplayView() = default;
    virtual GError setDisplayView(const Gdisplayview &view, std::string &output) = 0;
};

class TerminalNativePolyline
{
public:
    virtual ~TerminalNativePolyline() = default;
    virtual bool tryNativePolyline(const std::vector<Gpoint> &points,
        const Gtran &transform, Gint lineType, Gint color, const Glimit *clip,
        std::string &output) = 0;
};
}
