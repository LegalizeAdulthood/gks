#include <gks/stroke_text.h>

#include <gks/hp239x.h>
#include <gks/hp262x.h>
#include <gks/outline_font.h>
#include <gks/tek.h>

#include <algorithm>
#include <array>
#include <sstream>
#include <string_view>

#if defined(GKS_HERSHEY_FONTS)
#include <gks/hershey_fonts.h>

#include <hersheyfont.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#endif

// The stroke data and layout are adapted from Xgks. See the IBM notice
// in x11_stroke_fonts.inc.
namespace
{
#include <gks/x11_stroke_fonts.inc>
#include <gks/gli_fill_font.inc>

struct Glyph
{
    Glimit bounds{};
    std::vector<std::vector<Gpoint>> strokes;
    std::optional<Gfloat> advance;

    Gfloat horizontalAdvance() const { return advance.value_or(bounds.xmax); }

    void addPoint(char operation, Gpoint point)
    {
        if (strokes.empty())
        {
            bounds = {point.x, point.x, point.y, point.y};
        }
        else
        {
            bounds.xmin = std::min(bounds.xmin, point.x);
            bounds.xmax = std::max(bounds.xmax, point.x);
            bounds.ymin = std::min(bounds.ymin, point.y);
            bounds.ymax = std::max(bounds.ymax, point.y);
        }
        if (operation == 'm' || strokes.empty())
        {
            strokes.emplace_back();
        }
        strokes.back().push_back(point);
    }
};

struct Font
{
    std::array<Glyph, 256> glyphs;
    Gfloat width = 0;
    Gfloat height = 0;
    Gfloat top = 0;
    Gfloat bottom = 0;

    Font() = default;

    explicit Font(std::string_view source)
    {
        std::istringstream input{std::string(source)};
        Glyph *glyph = nullptr;
        for (std::string line; std::getline(input, line);)
        {
            if (line.size() >= 3 && line[0] == 'C')
            {
                const unsigned char code = line.size() == 3
                    ? static_cast<unsigned char>(line[2])
                    : static_cast<unsigned char>(128 + static_cast<unsigned char>(line[3]));
                glyph = &glyphs[code];
                *glyph = {};
            }
            else if (glyph && !line.empty() && (line[0] == 'm' || line[0] == 'n'))
            {
                std::istringstream coordinates(line.substr(2));
                Gpoint point{};
                if (coordinates >> point.x >> point.y)
                {
                    glyph->addPoint(line[0], point);
                }
            }
        }

        // Equivalents of mkfont.c's nominal metrics and synthesized space.
        for (const Glyph &entry : glyphs)
        {
            const Glimit &bounds = entry.bounds;
            width = std::max(width, bounds.xmax - bounds.xmin);
            height = std::max(height, bounds.ymax - bounds.ymin);
            top = std::max(top, bounds.ymax);
            bottom = std::min(bottom, bounds.ymin);
        }
        glyphs[' '].bounds = {0, glyphs['N'].bounds.xmax, 0, glyphs['N'].bounds.ymax};
    }

    const Glyph &get(unsigned char character) const
    {
        const Glyph &glyph = glyphs[character];
        return glyph.strokes.empty() ? glyphs[' '] : glyph;
    }
};

struct GliGlyphRecord
{
    int offset;
    int count;
    int width;
};

int unpackGliCoordinate(int coordinate)
{
    return coordinate > 64 ? 64 - coordinate : coordinate;
}

Font loadGliFilledFont()
{
    std::istringstream source(gliFillFontSource);
    std::string line;
    std::getline(source, line); // Number of character records.
    std::array<GliGlyphRecord, 95> records{};
    for (GliGlyphRecord &record : records)
    {
        std::getline(source, line);
        std::istringstream fields(line.substr(1));
        fields >> record.offset >> record.count >> record.width;
    }
    int packedCount = 0;
    source >> packedCount;
    std::vector<int> packed(packedCount);
    for (int &value : packed)
    {
        source >> value;
    }

    Font font;
    for (std::size_t i = 0; i < records.size(); ++i)
    {
        const GliGlyphRecord &record = records[i];
        Glyph &glyph = font.glyphs[' ' + i];
        for (int j = 0; j < record.count; ++j)
        {
            const int value = packed[record.offset - 1 + j];
            const int coordinates = value % 16384;
            glyph.addPoint(value < 16384 ? 'm' : 'n',
                {static_cast<Gfloat>(unpackGliCoordinate(coordinates / 128)),
                    static_cast<Gfloat>(unpackGliCoordinate(coordinates % 128))});
        }
        const Gfloat left = static_cast<int>((glyph.bounds.xmin + glyph.bounds.xmax) / 2)
            - record.width / 2;
        for (std::vector<Gpoint> &contour : glyph.strokes)
        {
            for (Gpoint &point : contour)
            {
                point.x -= left;
            }
        }
        glyph.bounds.xmin = std::min(0.0f, glyph.bounds.xmin - left);
        glyph.bounds.xmax = static_cast<Gfloat>(record.width);
    }

    const Gfloat baseline = font.glyphs['A'].bounds.ymin;
    font.height = font.glyphs['A'].bounds.ymax - baseline;
    font.width = font.height;
    font.top = font.glyphs['{'].bounds.ymax - baseline;
    font.bottom = font.glyphs['{'].bounds.ymin - baseline;
    for (Glyph &glyph : font.glyphs)
    {
        if (glyph.strokes.empty())
        {
            continue;
        }
        glyph.bounds.ymin -= baseline;
        glyph.bounds.ymax -= baseline;
        for (std::vector<Gpoint> &contour : glyph.strokes)
        {
            for (Gpoint &point : contour)
            {
                point.y -= baseline;
            }
        }
    }
    return font;
}

const Font &gliFilledFont()
{
    static const Font filled = loadGliFilledFont();
    return filled;
}

#if defined(GKS_HERSHEY_FONTS)
struct HersheyFace
{
    Gint index;
    hershey_embedded_font embedded;
    const char *filename;
};

constexpr std::array<HersheyFace, 15> hersheyFaces{{
    {GTXF_HERSHEY_FUTURAL, HERSHEY_FONT_FUTURAL, "futural.jhf"},
    {GTXF_HERSHEY_FUTURAM, HERSHEY_FONT_FUTURAM, "futuram.jhf"},
    {GTXF_HERSHEY_ROWMANS, HERSHEY_FONT_ROWMANS, "rowmans.jhf"},
    {GTXF_HERSHEY_ROWMAND, HERSHEY_FONT_ROWMAND, "rowmand.jhf"},
    {GTXF_HERSHEY_ROWMANT, HERSHEY_FONT_ROWMANT, "rowmant.jhf"},
    {GTXF_HERSHEY_TIMESR, HERSHEY_FONT_TIMESR, "timesr.jhf"},
    {GTXF_HERSHEY_TIMESRB, HERSHEY_FONT_TIMESRB, "timesrb.jhf"},
    {GTXF_HERSHEY_TIMESI, HERSHEY_FONT_TIMESI, "timesi.jhf"},
    {GTXF_HERSHEY_TIMESIB, HERSHEY_FONT_TIMESIB, "timesib.jhf"},
    {GTXF_HERSHEY_SCRIPTS, HERSHEY_FONT_SCRIPTS, "scripts.jhf"},
    {GTXF_HERSHEY_SCRIPTC, HERSHEY_FONT_SCRIPTC, "scriptc.jhf"},
    {GTXF_HERSHEY_CURSIVE, HERSHEY_FONT_CURSIVE, "cursive.jhf"},
    {GTXF_HERSHEY_GOTHICENG, HERSHEY_FONT_GOTHICENG, "gothiceng.jhf"},
    {GTXF_HERSHEY_GOTHICGER, HERSHEY_FONT_GOTHICGER, "gothicger.jhf"},
    {GTXF_HERSHEY_GOTHICITA, HERSHEY_FONT_GOTHICITA, "gothicita.jhf"},
}};

void normalizeHersheyGlyph(Glyph &glyph, Gfloat baseline, Font &font)
{
    if (glyph.strokes.empty())
    {
        return;
    }
    glyph.bounds.ymin -= baseline;
    glyph.bounds.ymax -= baseline;
    font.top = std::max(font.top, glyph.bounds.ymax);
    font.bottom = std::min(font.bottom, glyph.bounds.ymin);
    for (std::vector<Gpoint> &stroke : glyph.strokes)
    {
        for (Gpoint &point : stroke)
        {
            point.y -= baseline;
        }
    }
}

std::optional<Font> loadHersheyFace(const HersheyFace &face, const std::filesystem::path &overrideDirectory)
{
    const std::unique_ptr<hershey_font, decltype(&hershey_font_free)> source(
        overrideDirectory.empty() ? hershey_embedded_font_load(face.embedded)
            : hershey_jhf_font_load((overrideDirectory / face.filename).string().c_str()),
        &hershey_font_free);
    if (!source)
    {
        return std::nullopt;
    }

    Font font;
    for (std::size_t code = 0; code < font.glyphs.size(); ++code)
    {
        const hershey_glyph &entry = *hershey_font_glyph(source.get(),
            static_cast<unsigned char>(code));
        Glyph &glyph = font.glyphs[code];
        glyph.advance = static_cast<Gfloat>(entry.width);
        for (const hershey_path *outline = entry.paths; outline; outline = outline->next)
        {
            for (unsigned short vertex = 0; vertex < outline->nverts; ++vertex)
            {
                const hershey_vertex point = outline->verts[vertex];
                glyph.addPoint(vertex == 0 ? 'm' : 'n',
                    {static_cast<Gfloat>(point.x), static_cast<Gfloat>(point.y)});
            }
        }
    }

    const Glyph &capital = font.glyphs['A'];
    const Gfloat baseline = capital.bounds.ymin;
    font.height = capital.bounds.ymax - baseline;
    if (font.height <= 0 || font.glyphs[' '].horizontalAdvance() <= 0)
    {
        return std::nullopt;
    }
    font.width = font.height;
    for (Glyph &glyph : font.glyphs)
    {
        normalizeHersheyGlyph(glyph, baseline, font);
    }
    return font;
}

struct HersheyFonts
{
    std::array<std::optional<Font>, hersheyFaces.size()> loaded;
    std::vector<Gtxfp> available;
};

const HersheyFonts &hersheyFonts()
{
    static const HersheyFonts fonts = []
    {
        const char *overridePath = std::getenv("HERSHEY_FONTS_DIR");
        const std::filesystem::path overrideDirectory = overridePath ? overridePath : "";
        HersheyFonts result;
        for (std::size_t i = 0; i < hersheyFaces.size(); ++i)
        {
            const HersheyFace &face = hersheyFaces[i];
            result.loaded[i] = loadHersheyFace(face, overrideDirectory);
            if (result.loaded[i])
            {
                result.available.push_back({face.index, GP_STROKE});
            }
        }
        return result;
    }();
    return fonts;
}
#endif

const Font &strokeFont(Gint number)
{
    static const std::array<Font, 9> fonts{Font(fontSources[0]), Font(fontSources[1]),
        Font(fontSources[2]), Font(fontSources[3]), Font(fontSources[4]), Font(fontSources[5]),
        Font(fontSources[6]), Font(fontSources[7]), Font(fontSources[8])};
    return fonts[number >= 1 && number <= static_cast<Gint>(fonts.size()) ? number - 1 : 0];
}

const Font &textStrokeFont(const Gtxfp &selection)
{
#if defined(GKS_HERSHEY_FONTS)
    if (selection.prec == GP_STROKE)
    {
        const auto face = std::find_if(hersheyFaces.begin(), hersheyFaces.end(),
            [&](const HersheyFace &entry) { return entry.index == selection.font; });
        if (face != hersheyFaces.end())
        {
            const std::optional<Font> &font = hersheyFonts().loaded[face - hersheyFaces.begin()];
            if (font)
            {
                return *font;
            }
        }
    }
#endif
    return strokeFont(selection.font);
}

const Glyph &tekPoundGlyph()
{
    static const Glyph glyph = [] {
        const Font &font = strokeFont(1);
        const Gfloat width = font.glyphs['A'].bounds.xmax;
        const Gfloat height = font.glyphs['A'].bounds.ymax;
        Glyph pound;
        pound.addPoint('m', {0.85f * width, 0.82f * height});
        pound.addPoint('n', {0.68f * width, height});
        pound.addPoint('n', {0.35f * width, height});
        pound.addPoint('n', {0.22f * width, 0.8f * height});
        pound.addPoint('n', {0.38f * width, 0.3f * height});
        pound.addPoint('n', {0.10f * width, 0});
        pound.addPoint('n', {width, 0});
        pound.addPoint('m', {0.10f * width, 0.48f * height});
        pound.addPoint('n', {0.71f * width, 0.48f * height});
        return pound;
    }();
    return glyph;
}

Gfloat horizontalReference(const Glimit &box, Gtxhor alignment)
{
    switch (alignment)
    {
    case GAH_CENTER: return (box.xmin + box.xmax) / 2;
    case GAH_RIGHT: return box.xmax;
    default: return box.xmin;
    }
}

Gfloat fontAlignment(const gks::TextFontMetrics &font, Gtxver alignment)
{
    switch (alignment)
    {
    case GAV_TOP: return font.top;
    case GAV_CAP: return font.cap;
    case GAV_HALF: return font.half;
    case GAV_BOTTOM: return font.bottom;
    default: return 0;
    }
}

struct Placement
{
    unsigned char character;
    gks::GlyphMetrics glyph;
    Gpoint origin;
};

struct Layout
{
    const gks::Text &text;
    gks::TextFontMetrics font;
    std::vector<Placement> glyphs;
    Glimit box;
    Gpoint alignment;
    Gpoint concat;

    Gpoint map(Gpoint point) const
    {
        const Gfloat y = (point.y - alignment.y) / font.height;
        const Gfloat slant = text.font.font == GTXF_HP262X_SLANTED ? 1.0f
            : (text.font.font == GTXF_HP239X_SLANTED ? 0.50952545f
                : (text.font.font == GTXF_TEK_UK_SLANTED ? 0.577350269f : 0));
        const Gfloat shear = slant * y;
        const Gfloat x = (point.x - alignment.x) * text.expansion / font.width + shear;
        return {text.anchor.x + x * text.base.x + y * text.up.x,
            text.anchor.y + x * text.base.y + y * text.up.y};
    }
};

Gpoint nextOrigin(Gpoint point, const gks::GlyphMetrics &current, const gks::GlyphMetrics &next,
    Gtxpath path, Gfloat spacingX, Gfloat spacingY)
{
    switch (path)
    {
    case GTP_LEFT: point.x -= next.advance + spacingX; break;
    case GTP_UP: point.y += current.bounds.ymax - next.bounds.ymin + spacingY; break;
    case GTP_DOWN: point.y -= next.bounds.ymax - current.bounds.ymin + spacingY; break;
    default: point.x += current.advance + spacingX; break;
    }
    return point;
}

void alignHorizontal(Layout &layout, Gfloat length)
{
    const gks::Text &text = layout.text;
    const gks::GlyphMetrics &first = layout.glyphs.front().glyph;
    const bool left = text.path == GTP_LEFT;
    const Gfloat start = left ? first.advance : first.bounds.xmin;
    const Gfloat end = left ? start - length : length;
    Glimit alignmentBox = layout.box;
    alignmentBox.xmin = std::min(start, end);
    alignmentBox.xmax = std::max(start, end);
    const Gtxhor horizontal = text.alignment.hor == GAH_NORMAL
        ? (left ? GAH_RIGHT : GAH_LEFT) : text.alignment.hor;
    layout.alignment.x = horizontal == GAH_LEFT && !left
        ? 0 : horizontalReference(alignmentBox, horizontal);
    layout.alignment.y = fontAlignment(layout.font, text.alignment.ver);

    layout.concat = {end, layout.alignment.y};
    if (horizontal == GAH_CENTER)
    {
        layout.concat.x = layout.alignment.x;
    }
    else if (horizontal == (left ? GAH_LEFT : GAH_RIGHT))
    {
        layout.concat.x = start;
    }
    layout.box.xmin = std::min(layout.box.xmin, alignmentBox.xmin);
    layout.box.xmax = std::max(layout.box.xmax, alignmentBox.xmax);
}

void alignVertical(Layout &layout, Gfloat length, Gfloat spacingY)
{
    const gks::Text &text = layout.text;
    const Glimit &first = layout.glyphs.front().glyph.bounds;
    const bool up = text.path == GTP_UP;
    const Gfloat start = up ? first.ymin : first.ymax;
    const Gfloat end = up ? length : first.ymax - length;
    const Gtxhor horizontal = text.alignment.hor == GAH_NORMAL
        ? GAH_CENTER : text.alignment.hor;
    const Gtxver vertical = text.alignment.ver == GAV_NORMAL
        ? (up ? GAV_BASE : GAV_TOP) : text.alignment.ver;
    Glimit alignmentBox = layout.box;
    alignmentBox.xmin = 0;
    layout.alignment.x = horizontalReference(alignmentBox, horizontal);
    layout.concat = {layout.alignment.x, end};
    switch (vertical)
    {
    case GAV_TOP:
        layout.alignment.y = up ? length : layout.font.top;
        layout.concat.y = up ? start : end;
        break;
    case GAV_CAP:
        layout.alignment.y = up ? length + spacingY : fontAlignment(layout.font, GAV_CAP);
        layout.concat.y = up ? start : end;
        break;
    case GAV_HALF:
        layout.alignment.y = up ? length / 2 : first.ymax - length / 2;
        layout.concat.y = layout.alignment.y;
        break;
    case GAV_BOTTOM:
        layout.alignment.y = (up ? 0 : end) + layout.font.bottom;
        layout.concat.y = up ? end : start;
        break;
    default:
        layout.alignment.y = up ? 0 : end;
        layout.concat.y = up ? end : start;
        break;
    }
    layout.box.ymin = std::min(layout.box.ymin, std::min(start, end));
    layout.box.ymax = std::max(layout.box.ymax, std::max(start, end));
}

template<typename Measure>
Layout layoutText(const gks::Text &text, const gks::TextFontMetrics &font, const Measure &measure)
{
    Layout layout{text, font, {}, {}, {}, {}};
    if (text.string.empty())
    {
        return layout;
    }

    const Gfloat spacingX = font.width * text.spacing;
    const Gfloat spacingY = font.height * text.spacing;
    const bool vertical = text.path == GTP_UP || text.path == GTP_DOWN;
    Gfloat length = 0;
    Gpoint origin{};
    layout.glyphs.reserve(text.string.size());
    for (unsigned char character : text.string)
    {
        const gks::GlyphMetrics glyph = measure(character);
        const Glimit &bounds = glyph.bounds;
        if (!layout.glyphs.empty())
        {
            origin = nextOrigin(origin, layout.glyphs.back().glyph, glyph, text.path, spacingX, spacingY);
            layout.box.xmin = std::min(layout.box.xmin, origin.x + bounds.xmin);
            layout.box.xmax = std::max(layout.box.xmax, origin.x + bounds.xmax);
            layout.box.ymin = std::min(layout.box.ymin, origin.y + bounds.ymin);
            layout.box.ymax = std::max(layout.box.ymax, origin.y + bounds.ymax);
        }
        else
        {
            layout.box = bounds;
        }
        length += vertical ? bounds.ymax - bounds.ymin + spacingY
            : glyph.advance + spacingX;
        layout.glyphs.push_back({character, glyph, origin});
    }

    if (vertical)
    {
        alignVertical(layout, length, spacingY);
    }
    else
    {
        alignHorizontal(layout, length);
    }
    return layout;
}

const Glyph &strokeGlyph(const gks::Text &text, const Font &font, unsigned char character)
{
    const bool tekUk = text.font.font == GTXF_TEK_UK || text.font.font == GTXF_TEK_UK_SLANTED;
    return tekUk && character == '#' ? tekPoundGlyph() : font.get(character);
}

Layout layoutStrokes(const gks::Text &text, const Font &font)
{
    const gks::TextFontMetrics metrics{font.width, font.height, font.top,
        font.glyphs['A'].bounds.ymax, font.glyphs['a'].bounds.ymax, font.bottom};
    return layoutText(text, metrics, [&](unsigned char character) {
        const Glyph &glyph = strokeGlyph(text, font, character);
        return gks::GlyphMetrics{glyph.bounds, glyph.horizontalAdvance()};
    });
}

Layout layoutOutline(const gks::Text &text, const gks::OutlineFace &face)
{
    return layoutText(text, face.textMetrics(), [&](unsigned char character) {
        return face.glyphMetrics(character);
    });
}

Gextent layoutExtent(const Layout &layout)
{
    const Glimit &box = layout.box;
    return {layout.map(layout.concat), layout.map({box.xmin, box.ymin}),
        layout.map({box.xmax, box.ymin}), layout.map({box.xmax, box.ymax}),
        layout.map({box.xmin, box.ymax})};
}
} // namespace

bool gks::usesGliFilledFont(const Text &text)
{
    return text.font.prec == GP_STROKE && text.font.font == -51;
}

Gtxfac gks::terminalTextFacilities()
{
    static Gtxfp fonts[]{{1, GP_STROKE}, {2, GP_STROKE}, {3, GP_STROKE},
        {4, GP_STROKE}, {5, GP_STROKE}, {6, GP_STROKE}, {7, GP_STROKE},
        {8, GP_STROKE}, {9, GP_STROKE}, {-51, GP_STROKE}, {1, GP_STRING}, {1, GP_CHAR}};
    return {static_cast<Gint>(std::size(fonts)), fonts, 0, 0.01f, 1024.0f, 0, 0.001f, 1024.0f, 6};
}

bool gks::hasStrokePrecision(const Gtxfac &facilities)
{
    return facilities.fps > 0 && std::any_of(facilities.fp_list, facilities.fp_list + facilities.fps,
        [](Gtxfp entry) { return entry.prec == GP_STROKE; });
}

const std::vector<Gtxfp> &gks::hersheyStrokeFacilities([[maybe_unused]] const Gtxfac &facilities)
{
#if defined(GKS_HERSHEY_FONTS)
    if (hasStrokePrecision(facilities))
    {
        return hersheyFonts().available;
    }
#endif
    static const std::vector<Gtxfp> empty;
    return empty;
}

Gextent gks::strokeTextExtent(const Text &text, bool fill)
{
    const OutlineFace *face = !fill && text.font.prec == GP_STROKE
        ? findOutlineFont(text.font.font) : nullptr;
    return face ? layoutExtent(layoutOutline(text, *face))
        : layoutExtent(layoutStrokes(text, fill ? gliFilledFont() : textStrokeFont(text.font)));
}

bool gks::forEachOutlineGlyph(const Text &text, const OutlineVisitor &visit)
{
    const OutlineFace *face = text.font.prec == GP_STROKE ? findOutlineFont(text.font.font) : nullptr;
    if (!face)
    {
        return false;
    }
    const Layout layout = layoutOutline(text, *face);
    for (const Placement &placement : layout.glyphs)
    {
        OutlineShape shape = face->glyphOutline(placement.character);
        if (!shape.commands.empty())
        {
            mapOutline(shape, [&](Gpoint point) {
                return layout.map({point.x + placement.origin.x, point.y + placement.origin.y});
            });
            visit(shape);
        }
    }
    return true;
}

void gks::forEachTextStroke(const Text &text, const PolylineVisitor &visit, bool fill)
{
    const Font &font = fill ? gliFilledFont() : textStrokeFont(text.font);
    const Layout layout = layoutStrokes(text, font);
    for (const Placement &placement : layout.glyphs)
    {
        const Glyph &glyph = strokeGlyph(text, font, placement.character);
        for (const std::vector<Gpoint> &stroke : glyph.strokes)
        {
            std::vector<Gpoint> points;
            points.reserve(stroke.size());
            for (const Gpoint &point : stroke)
            {
                points.push_back(layout.map(
                    {point.x + placement.origin.x, point.y + placement.origin.y}));
            }
            visit(points);
        }
    }
}
