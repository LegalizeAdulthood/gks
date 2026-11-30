#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <gks/win32_text.h>

#include <gks/polyline.h>
#include <gks/win32_workstation.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace
{
struct FontFamily
{
    std::wstring_view name;
    double capFraction;
};

// The GLI GDI driver's font numbering and requested cap-height ratios.
constexpr FontFamily families[]{
    {L"Times", 0.72}, {L"Helvetica", 0.76}, {L"Courier", 0.60},
    {L"Symbol", 0.76}, {L"ITC Bookman", 0.76}, {L"NewCenturySchlbk", 0.76},
    {L"AvantGarde", 0.76}, {L"Palatino", 0.76}
};
constexpr int gliFonts[]{
    22, 9, 5, 14, 18, 26, 13, 1, 24, 11, 7, 16, 20, 28, 13, 3,
    23, 10, 6, 15, 19, 27, 13, 2, 25, 12, 8, 17, 21, 29, 13, 4
};

long long fontMagnitude(Gint font)
{
    return std::abs(static_cast<long long>(font));
}

int gliFontNumber(Gint font)
{
    const long long index = fontMagnitude(font);
    if (index >= 101 && index <= 129)
    {
        return static_cast<int>(index - 100);
    }
    if (index >= 1 && index <= 32)
    {
        return gliFonts[index - 1];
    }
    return 9;
}

LOGFONTW fontDescription(Gint font, double capHeight, LONG angle)
{
    const int number = gliFontNumber(font);
    const int variant = number > 13 ? number + 3 : number;
    const int style = (variant - 1) % 4;
    const FontFamily &family = families[(variant - 1) / 4];
    LOGFONTW description{};
    description.lfHeight = -std::max(1L, std::lround(capHeight / family.capFraction));
    description.lfEscapement = angle;
    description.lfOrientation = angle;
    description.lfWeight = style < 2 ? FW_NORMAL : FW_BOLD;
    description.lfItalic = (style % 2) != 0;
    description.lfCharSet = number == 13 ? SYMBOL_CHARSET : DEFAULT_CHARSET;
    description.lfOutPrecision = OUT_TT_PRECIS;
    description.lfQuality = NONANTIALIASED_QUALITY;
    std::copy(family.name.begin(), family.name.end(), description.lfFaceName);
    return description;
}

class SelectedFont
{
public:
    SelectedFont(HDC target, const LOGFONTW &description) : target(target),
        font(CreateFontIndirectW(&description)),
        previous(font ? SelectObject(target, font) : nullptr)
    {
    }

    ~SelectedFont()
    {
        if (previous)
        {
            SelectObject(target, previous);
        }
        if (font)
        {
            DeleteObject(font);
        }
    }

    SelectedFont(const SelectedFont &) = delete;
    SelectedFont &operator=(const SelectedFont &) = delete;

    explicit operator bool() const { return previous != nullptr; }

private:
    HDC target;
    HFONT font;
    HGDIOBJ previous;
};

struct NativeLayout
{
    LOGFONTW font{};
    Gpoint anchor{};
    Gpoint base{};
    Gpoint up{};
    Gfloat baselineX = 0;
    Gfloat baselineY = 0;
    LONG advance = 0;
    LONG left = 0;
    LONG right = 0;
    LONG ascent = 0;
    LONG descent = 0;

    Gpoint map(Gfloat x, Gfloat y) const
    {
        return {anchor.x + x * base.x + y * up.x, anchor.y + x * base.y + y * up.y};
    }
};

Gfloat horizontalAlignment(Gtxhor alignment, LONG advance)
{
    if (alignment == GAH_CENTER)
    {
        return advance / 2.0f;
    }
    return alignment == GAH_RIGHT ? static_cast<Gfloat>(advance) : 0.0f;
}

Gfloat verticalAlignment(Gtxver alignment, LONG ascent, LONG descent, Gfloat capHeight)
{
    switch (alignment)
    {
    case GAV_TOP: return static_cast<Gfloat>(ascent);
    case GAV_CAP: return capHeight;
    case GAV_HALF: return capHeight / 2;
    case GAV_BOTTOM: return -static_cast<Gfloat>(descent);
    default: return 0;
    }
}

bool measureNativeText(HDC target, const gks::Text &text, const Gtran &transform,
    NativeLayout &layout, gks::Win32FontCache *cache = nullptr, std::wstring_view decoded = {})
{
    // GLI uses GDI for string precision and portable strokes for other
    // precisions. Keep strokes for text attributes GDI cannot realize here.
    if (text.font.prec != GP_STRING || text.path != GTP_RIGHT || text.expansion != 1
        || text.spacing != 0 || text.string.empty() || text.string.size() > 8192)
    {
        return false;
    }

    const double baseLength = std::hypot(static_cast<double>(text.base.x), text.base.y);
    const double upLength = std::hypot(static_cast<double>(text.up.x), text.up.y);
    const Gfloat scale = gks::workstationScale(transform);
    const double capHeight = upLength * scale;
    constexpr double tolerance = 1e-5;
    const double dot = static_cast<double>(text.base.x) * text.up.x
        + static_cast<double>(text.base.y) * text.up.y;
    if (!(capHeight > 0 && capHeight <= std::numeric_limits<short>::max())
        || std::abs(baseLength - upLength) > tolerance * upLength
        || std::abs(dot) > tolerance * baseLength * upLength)
    {
        return false;
    }

    constexpr double tenthsOfDegreesPerRadian = 1800.0 / 3.14159265358979323846;
    const LONG angle = std::lround(std::atan2(text.base.y, text.base.x)
        * tenthsOfDegreesPerRadian);
    layout.font = fontDescription(text.font.font, capHeight, angle);
    if (!decoded.empty())
    {
        if (layout.font.lfCharSet == SYMBOL_CHARSET)
        {
            return false;
        }
        layout.font.lfCharSet = ANSI_CHARSET;
    }
    std::optional<SelectedFont> temporary;
    if (cache ? !cache->select(target, layout.font)
              : !static_cast<bool>(temporary.emplace(target, layout.font)))
    {
        return false;
    }
    SIZE size{};
    TEXTMETRICW metrics{};
    const int count = static_cast<int>(text.string.size());
    const BOOL measured = decoded.empty() ? GetTextExtentPoint32A(target, text.string.data(), count, &size)
        : GetTextExtentPoint32W(target, decoded.data(), static_cast<int>(decoded.size()), &size);
    if (!GetTextMetricsW(target, &metrics) || !measured)
    {
        return false;
    }
    if (!decoded.empty() && (metrics.tmCharSet != ANSI_CHARSET
        || GetTextFaceW(target, LF_FACESIZE, layout.font.lfFaceName) == 0))
    {
        return false;
    }

    // GDI measures in local baseline coordinates even for a rotated font.
    // Include the endpoint bearings when italics overhang the advance.
    ABC first{};
    ABC last{};
    const UINT firstCharacter = static_cast<unsigned char>(text.string.front());
    const UINT lastCharacter = static_cast<unsigned char>(text.string.back());
    if (decoded.empty())
    {
        GetCharABCWidthsA(target, firstCharacter, firstCharacter, &first);
        GetCharABCWidthsA(target, lastCharacter, lastCharacter, &last);
    }
    else
    {
        GetCharABCWidthsW(target, decoded.front(), decoded.front(), &first);
        GetCharABCWidthsW(target, decoded.back(), decoded.back(), &last);
    }
    layout.advance = size.cx;
    layout.left = std::min(0L, static_cast<LONG>(first.abcA));
    layout.right = size.cx - std::min(0L, static_cast<LONG>(last.abcC));
    layout.ascent = metrics.tmAscent;
    layout.descent = metrics.tmDescent;

    const double radians = angle / tenthsOfDegreesPerRadian;
    const Gfloat x = static_cast<Gfloat>(std::cos(radians) / scale);
    const Gfloat y = static_cast<Gfloat>(std::sin(radians) / scale);
    layout.anchor = text.anchor;
    layout.base = {x, y};
    layout.up = {-y, x};
    layout.baselineX = -horizontalAlignment(text.alignment.hor, size.cx);
    layout.baselineY = -verticalAlignment(text.alignment.ver, layout.ascent, layout.descent,
        static_cast<Gfloat>(std::round(capHeight)));
    return true;
}

Gextent extentFor(const NativeLayout &layout, const gks::Text &text)
{
    const Gfloat l = layout.baselineX + layout.left;
    const Gfloat r = layout.baselineX + layout.right;
    const Gfloat b = layout.baselineY - layout.descent;
    const Gfloat t = layout.baselineY + layout.ascent;
    const Gfloat advance = text.alignment.hor == GAH_CENTER || text.alignment.hor == GAH_RIGHT
        ? 0.0f : static_cast<Gfloat>(layout.advance);
    return {layout.map(advance, 0), layout.map(l, b), layout.map(r, b),
        layout.map(r, t), layout.map(l, t)};
}
} // namespace

Gtxfac gks::win32TextFacilities()
{
    static std::array<Gtxfp, 42> fonts = []
    {
        std::array<Gtxfp, 42> entries{};
        for (Gint i = 0; i < 32; ++i)
        {
            entries[i] = {i + 1, GP_STRING};
        }
        for (Gint i = 0; i < 9; ++i)
        {
            entries[32 + i] = {i + 1, GP_STROKE};
        }
        entries.back() = {1, GP_CHAR};
        return entries;
    }();
    return {static_cast<Gint>(fonts.size()), fonts.data(), 0, 0.01f, 1024.0f,
        0, 0.001f, 1024.0f, 6};
}

gks::Win32FontCache::~Win32FontCache()
{
    if (font)
    {
        DeleteObject(font);
    }
}

bool gks::Win32FontCache::select(HDC target, const LOGFONTW &desired)
{
    // The other description fields are constants in fontDescription.
    const bool same = font && description.lfHeight == desired.lfHeight
        && description.lfEscapement == desired.lfEscapement
        && description.lfWeight == desired.lfWeight && description.lfItalic == desired.lfItalic
        && description.lfCharSet == desired.lfCharSet
        && std::wstring_view(description.lfFaceName) == std::wstring_view(desired.lfFaceName);
    if (same && selected)
    {
        return true;
    }
    const HFONT next = same ? font : CreateFontIndirectW(&desired);
    if (!next || !SelectObject(target, next))
    {
        if (next && !same)
        {
            DeleteObject(next);
        }
        return false;
    }
    if (!same)
    {
        if (font)
        {
            DeleteObject(font);
        }
        font = next;
        description = desired;
    }
    selected = true;
    return true;
}

bool gks::drawWin32Text(HDC target, const Text &text, const Gtran &transform, int height,
    Win32FontCache &font, Win32DcAttributes &attributes)
{
    NativeLayout layout;
    if (!measureNativeText(target, text, transform, layout, &font))
    {
        return false;
    }

    const Gpoint baseline = layout.map(layout.baselineX, layout.baselineY);
    const Gpoint device = mapWorkstationPoint(baseline, transform, workstationScale(transform));
    constexpr double positionLimit = std::numeric_limits<LONG>::max() - 1.0;
    if (!(std::abs(static_cast<double>(device.x)) <= positionLimit
        && std::abs(static_cast<double>(height - 1) - device.y) <= positionLimit))
    {
        return false;
    }

    const COLORREF color = text.colorIndex == 0 ? RGB(0, 0, 0) : RGB(255, 255, 255);
    if (!attributes.select(attributes.textAlignment,
            static_cast<UINT>(TA_LEFT | TA_BASELINE | TA_NOUPDATECP), [&](UINT alignment) {
                return SetTextAlign(target, alignment) != GDI_ERROR;
            })
        || !attributes.select(attributes.textColor, color, [&](COLORREF desired) {
                return SetTextColor(target, desired) != CLR_INVALID;
            })
        || !attributes.selectBackgroundMode(target, TRANSPARENT))
    {
        return false;
    }
    return ExtTextOutA(target, std::lround(device.x), std::lround(height - 1.0 - device.y),
        0, nullptr, text.string.data(), static_cast<UINT>(text.string.size()), nullptr) != FALSE;
}

bool gks::win32TextExtent(HDC target, const Text &text, const Gtran &transform, Gextent &extent)
{
    NativeLayout layout;
    if (!measureNativeText(target, text, transform, layout))
    {
        return false;
    }

    extent = extentFor(layout, text);
    return true;
}

std::optional<gks::Win32MetafileLayout> gks::measureWin32MetafileText(HDC target, const Text &text,
    const Gtran &transform, std::wstring_view decoded)
{
    NativeLayout layout;
    if (decoded.empty() || !measureNativeText(target, text, transform, layout, nullptr, decoded))
    {
        return std::nullopt;
    }
    return Win32MetafileLayout{layout.font, layout.map(layout.baselineX, layout.baselineY),
        extentFor(layout, text)};
}

gks::Text gks::win32StrokeText(const Text &text)
{
    Text stroke = text;
    if (stroke.font.prec != GP_STROKE)
    {
        // Follow GR's hardware-to-stroke family/style selection using
        // the equivalent families from the shared Xgks stroke database.
        constexpr Gint roman[]{1, 3, 5, 6};
        const long long index = std::max(1LL, fontMagnitude(stroke.font.font)) - 1;
        const bool symbol = index % 8 == 6 || gliFontNumber(stroke.font.font) == 13;
        stroke.font.font = symbol ? 9 : roman[std::min(index / 8, 3LL)];
        stroke.font.prec = GP_STROKE;
    }
    return stroke;
}
