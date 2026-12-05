#pragma once

#include <gks/file_escapes.h>
#include <gks/file_output.h>
#include <gks/file_stroke_style.h>
#include <gks/workstation.h>

#include <array>
#include <iosfwd>

namespace gks
{
inline constexpr std::array<Gcobundl, 8> postScriptColors{{
    {1, 1, 1}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}
}};
inline constexpr Gint postScriptColorCount = 256;

std::optional<Glimit> setPostScriptPageSize(Workstation &workstation,
    const Gpagesize &size, const Glimit *viewport);
std::optional<Glimit> setPostScriptOrientation(Workstation &workstation,
    const Gpageorientation &orientation, const Glimit *viewport);
std::optional<Glimit> setPostScriptPlacement(Workstation &workstation,
    const Gpageplacement &placement, const Glimit *viewport);
bool setPostScriptBackground(Workstation &workstation, Gpagebackground background);
void selectPostScriptStrokeStyle(Workstation &workstation, const FileStrokeStyle &style);

inline constexpr Gint postScriptMargin = 18;
inline constexpr Gint letterWidth = 612;
inline constexpr Gint letterHeight = 792;
inline constexpr Gfloat metersPerPostScriptPoint = 0.0254f / 72;

inline constexpr Gipoint postScriptRaster(bool landscape)
{
    return { (landscape ? letterHeight : letterWidth) - 2 * postScriptMargin + 1,
        (landscape ? letterWidth : letterHeight) - 2 * postScriptMargin + 1 };
}

// Starlink WDT 2722/2723 drawable extents, rounded to PostScript points.
inline constexpr Gint epsShortExtent = 543;
inline constexpr Gint epsLongExtent = 790;

inline constexpr Gipoint epsRaster(bool landscape)
{
    return { (landscape ? epsLongExtent : epsShortExtent) + 1,
        (landscape ? epsShortExtent : epsLongExtent) + 1 };
}

using PostScriptOutput = FileOutput;

using PostScriptFrameFactory = FileFrameFactory;

std::unique_ptr<Workstation> openEpsOutput(std::unique_ptr<PostScriptOutput> output,
    PostScriptFrameFactory nextFrame, bool landscape = false, bool grayscale = false);

std::unique_ptr<Workstation> openPostScriptOutput(std::unique_ptr<PostScriptOutput> output,
    bool landscape = false, bool grayscale = false);

const IndexedPattern &fileDefaultPattern();
void postScriptPredefinedPattern(Gint index, Gint count, Gptbundl &pattern);
std::unique_ptr<Workstation> openPostScript(const Gconn *connection);
std::unique_ptr<Workstation> openEps(const Gconn *connection);
}
