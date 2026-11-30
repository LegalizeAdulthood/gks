#pragma once

#include <gks/file_output.h>
#include <gks/workstation.h>
#include <gks/wmf_writer.h>

namespace gks
{
inline constexpr Gipoint wmfRaster{wmfExtent + 1, wmfExtent + 1};
inline constexpr Gfloat wmfMetersPerUnit = 0.0254f / wmfUnitsPerInch;

std::unique_ptr<Workstation> openWmf(const Gconn *connection);
std::unique_ptr<Workstation> openWmfOutput(std::unique_ptr<FileOutput> output,
    FileFrameFactory nextFrame, bool grayscale = false);
}
