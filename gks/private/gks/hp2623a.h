#pragma once

#include <gks/hp2393a.h>
#include <gks/hp262x.h>

namespace gks
{
class TerminalByteSink;

std::shared_ptr<const IndexedPattern> hp2623aPresetPattern(Gint index);
void hp2623aPredefinedPattern(Gint index, Gint capacity, Gptbundl &value);

GError editHp262xRaster(Workstation &display, const Ghp262xrasterop &request, bool &changed);
GError setHp262xLinePattern(Workstation &display, const Ghp262xlinepattern &pattern, bool &changed);

inline constexpr Gint hp2623aWidth = 512;
inline constexpr Gint hp2623aHeight = 390;
inline constexpr Gint hp2623aMaxLineWidth = hp2623aWidth;

std::unique_ptr<Workstation> openHp2623a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2623aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {}, bool useTablet = false);

namespace hp2623a
{
enum class Report { Identity = 1, Display = 5, Shading = 11 };

bool checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format = {});
}
}
