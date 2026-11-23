#pragma once

#include <gks/text.h>

#include <windows.h>

namespace gks
{
// Return false when the native realization needs the shared stroke path.
bool drawWin32Text(HDC target, const Text &text, const Gtran &transform, int height);
bool win32TextExtent(HDC target, const Text &text, const Gtran &transform, Gextent &extent);
Text win32StrokeText(const Text &text);
}
