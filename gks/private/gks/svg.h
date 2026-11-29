#pragma once

#include <gks/file_output.h>
#include <gks/svg_png.h>
#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint svgCanvasSize = 500;
inline constexpr Gipoint svgRaster{svgCanvasSize + 1, svgCanvasSize + 1};

std::unique_ptr<Workstation> openSvg(const Gconn *connection);
std::unique_ptr<Workstation> openSvgOutput(std::unique_ptr<FileOutput> output, FileFrameFactory nextFrame,
    bool grayscale = false, SvgPngEncoder encoder = nullptr);
}
