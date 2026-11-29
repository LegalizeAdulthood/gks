#pragma once

#include <gks/file_output.h>
#include <gks/workstation.h>

namespace gks
{
std::unique_ptr<Workstation> openPdf(const Gconn *connection);
}
