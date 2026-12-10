#include <gks/outline_font.h>

#include <fstream>
#include <limits>
#include <map>
#include <vector>

#if defined(GKS_OUTLINE_FONTS)
#include <ft2build.h>
#include FT_FREETYPE_H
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

const gks::OutlineFace *gks::findOutlineFont(Gint font)
{
    if (font > firstOutlineFont)
    {
        return nullptr;
    }
    const auto entry = outlineFonts.find(font);
    return entry == outlineFonts.end() ? nullptr : entry->second.get();
}

void gks::clearOutlineFonts()
{
    outlineFonts.clear();
}
