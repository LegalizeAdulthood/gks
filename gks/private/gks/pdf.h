#pragma once

#include <gks/file_output.h>
#include <gks/workstation.h>

namespace gks
{
std::unique_ptr<Workstation> openPdf(const Gconn *connection);
std::unique_ptr<Workstation> openPdfOutput(std::unique_ptr<FileOutput> output,
    bool landscape = false, bool grayscale = false, bool compression = false);
}
