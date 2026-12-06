#pragma once

#include <gks/file_output.h>
#include <gks/png_codec.h>
#include <gks/workstation.h>

namespace gks
{
inline constexpr Gipoint pngDefaultRaster{1024, 768};

std::unique_ptr<Workstation> openPng(const Gconn *connection);
std::unique_ptr<Workstation> openPngOutput(Gipoint size, std::unique_ptr<FileOutput> output,
    FileFrameFactory nextFrame, PngEncoder encoder = encodePng);
}
