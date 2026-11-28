#pragma once

#include <gks/hp2623a.h>

namespace gks
{
std::unique_ptr<Workstation> openHp2627a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2627aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {});

namespace hp2627a
{
enum class Report { Identity = 1, Display = 5, Capabilities = 6, Shading = 11 };

bool checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format = {});
}
}
