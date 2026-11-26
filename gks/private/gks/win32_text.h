#pragma once

#include <gks/text.h>

#include <windows.h>

namespace gks
{
class Win32FontCache
{
public:
    Win32FontCache() = default;
    ~Win32FontCache();
    Win32FontCache(const Win32FontCache &) = delete;
    Win32FontCache &operator=(const Win32FontCache &) = delete;

    bool select(HDC target, const LOGFONTW &desired);
    void restoreSelection() { selected = false; }

private:
    LOGFONTW description{};
    HFONT font = nullptr;
    bool selected = false;
};

// Return false when the native realization needs the shared stroke path.
bool drawWin32Text(HDC target, const Text &text, const Gtran &transform, int height,
    Win32FontCache &font);
bool win32TextExtent(HDC target, const Text &text, const Gtran &transform, Gextent &extent);
Text win32StrokeText(const Text &text);
}
