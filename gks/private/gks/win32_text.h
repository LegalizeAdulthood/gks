#pragma once

#include <gks/text.h>

#include <windows.h>

#include <optional>
#include <string_view>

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

private:
    LOGFONTW description{};
    HFONT font = nullptr;
    bool selected = false;
};

struct Win32DcAttributes
{
    std::optional<int> backgroundMode;
    std::optional<int> fillMode;
    std::optional<int> arcDirection;
    std::optional<UINT> textAlignment;
    std::optional<COLORREF> textColor;
    std::optional<COLORREF> backgroundColor;
    unsigned changes = 0;

    template<typename Value, typename Update>
    bool select(std::optional<Value> &active, Value desired, const Update &update)
    {
        if (active == desired)
        {
            return true;
        }
        ++changes;
        if (!update(desired))
        {
            return false;
        }
        active = desired;
        return true;
    }

    bool selectBackgroundMode(HDC target, int desired)
    {
        return select(backgroundMode, desired, [&](int mode) {
            return SetBkMode(target, mode) != 0;
        });
    }
};

// Return false when the native realization needs the shared stroke path.
bool drawWin32Text(HDC target, const Text &text, const Gtran &transform, int height,
    Win32FontCache &font, Win32DcAttributes &attributes);
bool win32TextExtent(HDC target, const Text &text, const Gtran &transform, Gextent &extent);
struct Win32MetafileLayout
{
    LOGFONTW font;
    Gpoint baseline;
    Gextent extent;
};

std::optional<Win32MetafileLayout> measureWin32MetafileText(HDC target, const Text &text,
    const Gtran &transform, std::wstring_view decoded);
Text win32StrokeText(const Text &text);
}
