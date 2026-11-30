#pragma once

#include <gks/file_output.h>
#include <gks/workstation.h>

#include <cgm/cgm.h>

namespace gks
{
std::unique_ptr<Workstation> openCgmBinary(const Gconn *connection);
std::unique_ptr<Workstation> openCgmClearText(const Gconn *connection);
std::unique_ptr<Workstation> openCgmOutput(std::unique_ptr<FileOutput> output,
    cgm::Encoding encoding);
}
