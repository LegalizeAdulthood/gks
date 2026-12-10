#include <gks/outline_font.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>
#include <limits>
#include <map>
#include <vector>

#if defined(GKS_OUTLINE_FONTS)
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_BBOX_H
#endif

namespace
{
// Keep registered IDs outside the built-in and workstation-specific ranges.
constexpr Gint firstOutlineFont = -1000000;
Gint nextOutlineFont = firstOutlineFont;
std::map<Gint, std::unique_ptr<gks::OutlineFace>> outlineFonts;
}

struct gks::OutlineFace::Native
{
#if defined(GKS_OUTLINE_FONTS)
    ~Native()
    {
        if (face)
        {
            FT_Done_Face(face);
        }
        if (library)
        {
            FT_Done_FreeType(library);
        }
    }

    std::vector<FT_Byte> data;
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    std::array<std::optional<GlyphMetrics>, 256> metrics;
#endif
};

gks::OutlineFace::OutlineFace(std::unique_ptr<Native> native) : native(std::move(native)) {}
gks::OutlineFace::~OutlineFace() = default;

std::string_view gks::OutlineFace::familyName() const
{
#if defined(GKS_OUTLINE_FONTS)
    if (native->face->family_name)
    {
        return native->face->family_name;
    }
#endif
    return {};
}

Guint gks::OutlineFace::glyphIndex([[maybe_unused]] unsigned char character) const
{
#if defined(GKS_OUTLINE_FONTS)
    return native->face->charmap ? FT_Get_Char_Index(native->face, character) : 0;
#else
    return 0;
#endif
}

gks::GlyphMetrics gks::OutlineFace::glyphMetrics([[maybe_unused]] unsigned char character) const
{
#if defined(GKS_OUTLINE_FONTS)
    std::optional<GlyphMetrics> &cached = native->metrics[character];
    if (!cached)
    {
        FT_Face face = native->face;
        const Guint index = glyphIndex(character);
        constexpr FT_Int32 flags = FT_LOAD_NO_SCALE | FT_LOAD_IGNORE_TRANSFORM;
        if (FT_Load_Glyph(face, index, flags) != 0
            && (index == 0 || FT_Load_Glyph(face, 0, flags) != 0))
        {
            cached = GlyphMetrics{{}, face->units_per_EM * 0.5f};
        }
        else
        {
            FT_BBox box{};
            if (face->glyph->format == FT_GLYPH_FORMAT_OUTLINE)
            {
                FT_Outline_Get_BBox(&face->glyph->outline, &box);
            }
            cached = GlyphMetrics{{static_cast<Gfloat>(box.xMin), static_cast<Gfloat>(box.xMax),
                static_cast<Gfloat>(box.yMin), static_cast<Gfloat>(box.yMax)},
                static_cast<Gfloat>(face->glyph->metrics.horiAdvance)};
        }
    }
    return *cached;
#else
    return {};
#endif
}

gks::TextFontMetrics gks::OutlineFace::textMetrics() const
{
#if defined(GKS_OUTLINE_FONTS)
    const auto topOf = [&](unsigned char letter) {
        return glyphIndex(letter) == 0 ? 0.0f : glyphMetrics(letter).bounds.ymax;
    };
    Gfloat cap = topOf('H');
    if (cap <= 0)
    {
        cap = topOf('A');
    }
    if (cap <= 0)
    {
        cap = std::max(1.0f, static_cast<Gfloat>(native->face->ascender));
    }
    const Gfloat half = topOf('a');
    return {cap, cap, std::max(cap, static_cast<Gfloat>(native->face->ascender)),
        cap, half > 0 ? half : cap * 0.5f, std::min(0.0f, static_cast<Gfloat>(native->face->descender))};
#else
    return {1, 1, 1, 1, 0.5f, 0};
#endif
}

std::unique_ptr<gks::OutlineFace> gks::loadOutlineFace(
    [[maybe_unused]] const std::filesystem::path &path, [[maybe_unused]] int faceIndex)
{
#if defined(GKS_OUTLINE_FONTS)
    if (faceIndex < 0 || faceIndex > 0xffff)
    {
        return nullptr;
    }

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = file.tellg();
    if (size <= 0 || static_cast<std::uintmax_t>(size) > std::numeric_limits<FT_Long>::max()
        || static_cast<std::uintmax_t>(size) > std::numeric_limits<std::size_t>::max())
    {
        return nullptr;
    }

    std::unique_ptr<OutlineFace::Native> native = std::make_unique<OutlineFace::Native>();
    native->data.resize(static_cast<std::size_t>(size));
    if (!file.seekg(0).read(reinterpret_cast<char *>(native->data.data()), size)
        || FT_Init_FreeType(&native->library) != 0
        || FT_New_Memory_Face(native->library, native->data.data(), static_cast<FT_Long>(size),
            faceIndex, &native->face) != 0
        || !FT_IS_SCALABLE(native->face))
    {
        return nullptr;
    }
    // Prefer the Unicode map so GKS bytes select the matching Latin-1 code points.
    FT_Select_Charmap(native->face, FT_ENCODING_UNICODE);
    return std::unique_ptr<OutlineFace>(new OutlineFace(std::move(native)));
#else
    return nullptr;
#endif
}

Gint gks::registerOutlineFont(std::unique_ptr<OutlineFace> face)
{
    if (!face || nextOutlineFont == std::numeric_limits<Gint>::min())
    {
        return 0;
    }
    const Gint font = nextOutlineFont;
    outlineFonts.emplace(font, std::move(face));
    --nextOutlineFont;
    return font;
}

bool gks::isOutlineFontId(Gint font)
{
    return font <= firstOutlineFont;
}

const gks::OutlineFace *gks::findOutlineFont(Gint font)
{
    if (!isOutlineFontId(font))
    {
        return nullptr;
    }
    const auto entry = outlineFonts.find(font);
    return entry == outlineFonts.end() ? nullptr : entry->second.get();
}

Gint gks::listOutlineFonts(Gint capacity, Gtxfp *fonts)
{
    Gint count = 0;
    for (auto entry = outlineFonts.rbegin(); entry != outlineFonts.rend() && count < capacity; ++entry)
    {
        fonts[count++] = {entry->first, GP_STROKE};
    }
    return static_cast<Gint>(outlineFonts.size());
}

void gks::clearOutlineFonts()
{
    outlineFonts.clear();
}
