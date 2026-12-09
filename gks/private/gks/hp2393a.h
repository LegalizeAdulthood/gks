#pragma once

#include <gks/hp239x.h>

#include <gks/workstation.h>

#include <string>
#include <string_view>

namespace gks
{
class TerminalByteSink;

GError writeHp239xRaster(Workstation &display, const Ghp239xrasterwrite &request, bool &changed);
GError setHp239xLayers(Workstation &display, const Ghp239xlayers &request);
GError setHp239xLinePattern(Workstation &display, const Ghp239xlinepattern &pattern, bool &changed);

inline constexpr Gint hp2393aWidth = 512;
inline constexpr Gint hp2393aHeight = 390;

namespace hp2393a
{
struct StatusFormat
{
    std::string_view terminator = "\r";
    bool dc1 = true;
};

struct CursorStatus
{
    Gpoint position;
    Gint key;
};

void appendStatusRequest(int parameter, StatusFormat format, std::string &output);
std::optional<std::string> takeStatus(std::string &bytes, StatusFormat format);
void releaseStatusEcho(std::string &output);
GError copyGraphicsToPrinter(TerminalByteSink &sink, Gint unit,
    std::string &queuedInput, StatusFormat format);
GError completeDeviceOperation(TerminalByteSink &sink, std::string commands,
    std::string &queuedInput, StatusFormat format = {});
StatusFormat parseStatusFormat(const Gconn *&connection);
std::optional<std::string> readStatus(TerminalByteSink &sink, int parameter, StatusFormat format,
    bool releaseOnFailure = false);
std::optional<CursorStatus> decodeCursorStatus(std::string_view reply, bool withKey);
}

std::shared_ptr<const IndexedPattern> hp2393aDefaultPattern();
std::shared_ptr<const IndexedPattern> hp239xPresetPattern(Gint index);
void hp2393aPredefinedPattern(Gint index, Gint capacity, Gptbundl &value);
std::unique_ptr<Workstation> openHp2393a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2393aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2393aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {}, bool useAccessory = false);
}
