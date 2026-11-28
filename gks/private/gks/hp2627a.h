#pragma once

#include <gks/hp2623a.h>

namespace gks
{
std::unique_ptr<Workstation> openHp2627a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2627aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {});
}
