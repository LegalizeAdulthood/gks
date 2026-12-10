#pragma once

#include <gks/gks.h>
#include <gks/outline_path.h>

#include <filesystem>
#include <memory>
#include <string_view>

namespace gks
{
struct GlyphMetrics
{
    Glimit bounds{};
    Gfloat advance = 0;
};

struct TextFontMetrics
{
    Gfloat width;
    Gfloat height;
    Gfloat top;
    Gfloat cap;
    Gfloat half;
    Gfloat bottom;
};

class OutlineFace
{
public:
    ~OutlineFace();
    std::string_view familyName() const;
    Guint glyphIndex(unsigned char character) const;
    GlyphMetrics glyphMetrics(unsigned char character) const;
    TextFontMetrics textMetrics() const;
    const OutlineShape &glyphOutline(unsigned char character) const;

private:
    struct Native;
    explicit OutlineFace(std::unique_ptr<Native> native);
    friend std::unique_ptr<OutlineFace> loadOutlineFace(const std::filesystem::path &path, int faceIndex);

    std::unique_ptr<Native> native;
};

std::unique_ptr<OutlineFace> loadOutlineFace(const std::filesystem::path &path, int faceIndex);
Gint registerOutlineFont(std::unique_ptr<OutlineFace> face);
bool isOutlineFontId(Gint font);
const OutlineFace *findOutlineFont(Gint font);
Gint listOutlineFonts(Gint capacity, Gtxfp *fonts);
void clearOutlineFonts();
}
