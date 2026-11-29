#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gipoint postScriptPage{613, 793};

std::unique_ptr<Workstation> openPostScript(const Gconn *connection);
}
