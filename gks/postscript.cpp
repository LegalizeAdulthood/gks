#include <gks/courier_metrics.h>
#include <gks/postscript.h>
#include <gks/postscript_bounds.h>
#include <gks/polyline.h>
#include <gks/stroke_text.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace
{
const gks::IndexedPattern defaultPattern{{2, 2}, {1, 0, 0, 1}};

constexpr const char *markerProcedures = R"PS(
/gksDot { newpath 0 0 3 -1 roll 0 360 arc fill } bind def
/gksCircle { newpath 0 0 3 -1 roll 0 360 arc stroke } bind def
/gksPlusPath {
    dup neg 0 moveto dup 0 lineto
    0 1 index neg moveto 0 exch lineto
} bind def
/gksCrossPath {
    dup neg dup moveto dup dup lineto
    dup neg 1 index moveto dup neg lineto
} bind def
/gksPlus { newpath gksPlusPath stroke } bind def
/gksCross { newpath gksCrossPath stroke } bind def
/gksStar { newpath dup gksPlusPath gksCrossPath stroke } bind def
)PS";

constexpr const char *fontProcedure = R"PS(
/GksCourier /Courier findfont dup length dict begin
    {1 index /FID ne {def} {pop pop} ifelse} forall
    /Encoding ISOLatin1Encoding def
    currentdict
end definefont pop
)PS";

const char *markerProcedure(Gint type)
{
    switch (type)
    {
    case GMK_DOT: return "gksDot";
    case GMK_PLUS: return "gksPlus";
    case GMK_DIAGONAL_CROSS: return "gksCross";
    case GMK_STAR: return "gksStar";
    case GMK_CIRCLE: return "gksCircle";
    default: return nullptr;
    }
}

bool finitePoint(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool equalLimits(const Glimit &first, const Glimit &second)
{
    return first.xmin == second.xmin && first.xmax == second.xmax
        && first.ymin == second.ymin && first.ymax == second.ymax;
}

Glimit intersect(const Glimit &first, const Glimit &second)
{
    return {std::max(first.xmin, second.xmin), std::min(first.xmax, second.xmax),
        std::max(first.ymin, second.ymin), std::min(first.ymax, second.ymax)};
}

Glimit enclosing(const Glimit &first, const Glimit &second)
{
    return {std::min(first.xmin, second.xmin), std::max(first.xmax, second.xmax),
        std::min(first.ymin, second.ymin), std::max(first.ymax, second.ymax)};
}

void include(std::optional<Glimit> &total, const Glimit &bounds)
{
    total = total ? enclosing(*total, bounds) : bounds;
}

Glimit pointBounds(const std::vector<Gpoint> &points, Gfloat padding)
{
    Glimit bounds{points.front().x, points.front().x, points.front().y, points.front().y};
    for (const Gpoint &point : points)
    {
        bounds = enclosing(bounds, {point.x, point.x, point.y, point.y});
    }
    return {bounds.xmin - padding, bounds.xmax + padding,
        bounds.ymin - padding, bounds.ymax + padding};
}

void writeBounds(std::ostream &out, const Glimit &bounds)
{
    out << static_cast<Gint>(std::floor(bounds.xmin)) << ' '
        << static_cast<Gint>(std::floor(bounds.ymin)) << ' '
        << static_cast<Gint>(std::ceil(bounds.xmax)) << ' '
        << static_cast<Gint>(std::ceil(bounds.ymax));
}

bool nonempty(const Glimit &bounds)
{
    return bounds.xmin < bounds.xmax && bounds.ymin < bounds.ymax
        && finitePoint({bounds.xmin, bounds.ymin}) && finitePoint({bounds.xmax, bounds.ymax});
}

constexpr Gfloat courierCapHeight = 0.562f;
constexpr Gfloat courierAdvance = 0.600f;
constexpr Gfloat courierTop = 0.805f;
constexpr Gfloat courierBottom = -0.250f;

struct NativeText
{
    Gpoint origin;
    Gpoint x;
    Gpoint y;
    Gfloat advance;
    Gfloat concatenation;

    Gpoint map(Gfloat u, Gfloat v) const
    {
        return {origin.x + x.x * u + y.x * v, origin.y + x.y * u + y.y * v};
    }

    Gextent extent() const
    {
        return {map(concatenation, 0), map(0, courierBottom), map(advance, courierBottom),
            map(advance, courierTop), map(0, courierTop)};
    }
};

std::optional<NativeText> courierLayout(const gks::Text &text)
{
    if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.string.size() > 65535
        || text.spacing != 0 || !std::isfinite(text.expansion)
        || std::any_of(text.string.begin(), text.string.end(), [](unsigned char byte)
            { return byte < 32 || (byte >= 127 && byte < 160); }))
    {
        return std::nullopt;
    }

    const Gfloat advance = courierAdvance * static_cast<Gfloat>(text.string.size());
    Gfloat xOffset = 0;
    Gfloat concat = advance;
    if (text.alignment.hor == GAH_CENTER)
    {
        xOffset = advance / 2;
        concat = xOffset;
    }
    else if (text.alignment.hor == GAH_RIGHT)
    {
        xOffset = advance;
        concat = 0;
    }

    Gfloat yOffset = 0;
    switch (text.alignment.ver)
    {
    case GAV_TOP: yOffset = courierTop; break;
    case GAV_CAP: yOffset = courierCapHeight; break;
    case GAV_HALF: yOffset = 0.426f; break;
    case GAV_BOTTOM: yOffset = courierBottom; break;
    default: break;
    }
    const Gfloat widen = text.expansion / courierCapHeight;
    const Gpoint x{text.base.x * widen, text.base.y * widen};
    const Gpoint y{text.up.x / courierCapHeight, text.up.y / courierCapHeight};
    const Gpoint origin{text.anchor.x - xOffset * x.x - yOffset * y.x,
        text.anchor.y - xOffset * x.y - yOffset * y.y};
    if (!finitePoint(origin) || !finitePoint(x) || !finitePoint(y)
        || x.x * y.y == x.y * y.x)
    {
        return std::nullopt;
    }
    return NativeText{origin, x, y, advance, concat};
}

void writeLiteral(std::ostream &out, std::string_view text)
{
    out << '(';
    std::size_t column = 1;
    for (unsigned char byte : text)
    {
        const bool quote = byte == '(' || byte == ')' || byte == '\\';
        const bool octal = byte < 32 || byte > 126;
        const std::size_t length = octal ? 4 : quote ? 2 : 1;
        // Reserve space for a continuation or the closing ") show".
        if (column + length > 248)
        {
            out << "\\\n";
            column = 0;
        }
        column += length;
        if (quote)
        {
            out << '\\' << static_cast<char>(byte);
        }
        else if (octal)
        {
            out << '\\' << static_cast<char>('0' + (byte >> 6))
                << static_cast<char>('0' + ((byte >> 3) & 7))
                << static_cast<char>('0' + (byte & 7));
        }
        else
        {
            out << static_cast<char>(byte);
        }
    }
    out << ')';
}

class Ascii85
{
public:
    explicit Ascii85(std::ostream &out) : out(out) {}

    void write(unsigned char byte)
    {
        word = (word << 8) | byte;
        if (++count == 4)
        {
            writeTuple();
        }
    }

    void close()
    {
        if (count != 0)
        {
            word <<= (4 - count) * 8;
            writeTuple();
        }
        out << "~>\n";
    }

private:
    void put(char value)
    {
        if (column == 72)
        {
            out.put('\n');
            column = 0;
        }
        out.put(value);
        ++column;
    }

    void writeTuple()
    {
        if (word == 0 && count == 4)
        {
            put('z');
        }
        else
        {
            std::array<char, 5> digits{};
            for (auto digit = digits.rbegin(); digit != digits.rend(); ++digit)
            {
                *digit = static_cast<char>('!' + word % 85);
                word /= 85;
            }
            for (unsigned index = 0; index <= count; ++index)
            {
                put(digits[index]);
            }
        }
        word = 0;
        count = 0;
    }

    std::ostream &out;
    std::uint32_t word = 0;
    unsigned count = 0;
    unsigned column = 0;
};

class LzwImage
{
public:
    explicit LzwImage(std::ostream &out) : encoder(out)
    {
        code(clearCode);
    }

    void write(unsigned char byte)
    {
        if (!pending)
        {
            pending = byte;
            return;
        }

        const unsigned key = (*pending << 8) | byte;
        const auto match = dictionary.find(key);
        if (match != dictionary.end())
        {
            pending = match->second;
            return;
        }
        code(*pending);
        dictionary.emplace(key, nextCode++);
        if (nextCode == 4096)
        {
            code(clearCode);
            dictionary.clear();
            nextCode = 258;
            width = 9;
        }
        else if (nextCode == (1u << width))
        {
            ++width;
        }
        pending = byte;
    }

    void close()
    {
        if (pending)
        {
            code(*pending);
            // The decoder adds the last entry before it reads EOD.
            if (width < 12 && nextCode == (1u << width) - 1)
            {
                ++width;
            }
        }
        code(endCode);
        if (bits != 0)
        {
            encoder.write(static_cast<unsigned char>(buffer << (8 - bits)));
        }
        encoder.close();
    }

private:
    void code(unsigned value)
    {
        buffer = (buffer << width) | value;
        bits += width;
        while (bits >= 8)
        {
            bits -= 8;
            encoder.write(static_cast<unsigned char>(buffer >> bits));
        }
        buffer &= (1u << bits) - 1;
    }

    static constexpr unsigned clearCode = 256;
    static constexpr unsigned endCode = 257;
    Ascii85 encoder;
    std::unordered_map<unsigned, unsigned> dictionary;
    std::optional<unsigned> pending;
    unsigned nextCode = 258;
    unsigned width = 9;
    unsigned bits = 0;
    unsigned buffer = 0;
};

void writePoint(std::ostream &out, Gpoint point)
{
    out << point.x << ' ' << point.y;
}

std::vector<Gpoint> mapPath(const std::vector<Gpoint> &points, const Gtran &transform)
{
    const Gfloat scale = gks::workstationScale(transform);
    std::vector<Gpoint> path;
    path.reserve(points.size());
    for (Gpoint point : points)
    {
        const Gpoint mapped = gks::mapWorkstationPoint(point, transform, scale);
        if (!finitePoint(mapped))
        {
            return {};
        }
        path.push_back(mapped);
    }
    return path;
}

void writePath(std::ostream &out, const std::vector<Gpoint> &path)
{
    out << "newpath\n";
    writePoint(out, path.front());
    out << " moveto\n";
    for (std::size_t index = 1; index < path.size(); ++index)
    {
        writePoint(out, path[index]);
        out << " lineto\n";
    }
}

class FileOutput : public gks::PostScriptOutput, private std::streambuf
{
public:
    explicit FileOutput(const std::string &path, bool exclusive = false)
        : file(std::fopen(path.c_str(), exclusive ? "wbx" : "wb")), output(this)
    {
        if (!file)
        {
            output.setstate(std::ios::failbit);
        }
    }

    ~FileOutput() override
    {
        if (file)
        {
            close();
        }
    }

    std::ostream &stream() override { return output; }

    bool close() override
    {
        std::FILE *closing = std::exchange(file, nullptr);
        return closing && std::fclose(closing) == 0;
    }

private:
    std::streamsize xsputn(const char *data, std::streamsize size) override
    {
        return file ? static_cast<std::streamsize>(
            std::fwrite(data, 1, static_cast<std::size_t>(size), file)) : 0;
    }

    int_type overflow(int_type value) override
    {
        if (traits_type::eq_int_type(value, traits_type::eof()))
        {
            return traits_type::not_eof(value);
        }
        return file && std::fputc(traits_type::to_char_type(value), file) != EOF
            ? value : traits_type::eof();
    }

    int sync() override { return file && std::fflush(file) == 0 ? 0 : -1; }

    std::FILE *file;
    std::ostream output;
};

class PostScriptWorkstation : public gks::Workstation
{
public:
    PostScriptWorkstation(std::unique_ptr<gks::PostScriptOutput> output,
        bool landscape, bool grayscale, bool encapsulated = false,
        gks::PostScriptFrameFactory nextFrame = {})
        : output(std::move(output)), nextFrame(std::move(nextFrame)),
          palette(gks::makeWorkstationColorTable(gks::postScriptColorCount,
              gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()))),
          landscape(landscape), grayscale(grayscale), encapsulated(encapsulated)
    {
        this->output->stream().imbue(std::locale::classic());
        body.imbue(std::locale::classic());
        body << std::setprecision(std::numeric_limits<Gfloat>::max_digits10);
        if (!encapsulated)
        {
            std::ostream &stream = this->output->stream();
            stream << "%!PS-Adobe-3.0\n%%LanguageLevel: 2\n%%Pages: (atend)\n%%BoundingBox: (atend)\n"
                "%%EndComments\n%%BeginProlog\n" << markerProcedures << fontProcedure << "%%EndProlog\n";
        }
    }

    bool ready() const { return static_cast<bool>(output->stream()); }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        if (points.size() < 2)
        {
            return;
        }
        const std::vector<Gpoint> path = mapPath(points, transform);
        if (!path.empty() && selectClip(transform, clip))
        {
            selectColor(colorIndex);
            selectStroke(lineType, widthScale);
            if (encapsulated)
            {
                if (!includeInk(gks::epsStrokeBounds(path, lineType, *activeWidth, *activeClip)))
                {
                    return;
                }
            }
            else
            {
                includeMark(pointBounds(path, *activeWidth / 2));
            }
            writePath(body, path);
            body << "stroke\n";
        }
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform,
        const Glimit *clip, Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex,
        Gfloat deviceRadius, const Gpoint &markerUp) override
    {
        const char *procedure = markerProcedure(type);
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint position = gks::mapWorkstationPoint(center, transform, scale);
        const Gfloat factor = std::hypot(markerUp.x, markerUp.y);
        if (!procedure || !finitePoint(position) || !(factor > 0) || !std::isfinite(factor))
        {
            return false;
        }
        if (!selectClip(transform, clip))
        {
            return true;
        }

        const Gfloat radius = type == GMK_DOT ? 0.5f : std::min(64.0f, deviceRadius * factor);
        const double radians = std::atan2(-static_cast<double>(markerUp.x),
            static_cast<double>(markerUp.y));
        if (encapsulated)
        {
            if (!includeInk(gks::epsMarkerBounds(position, type, radius, radians, *activeClip)))
            {
                return true;
            }
        }
        else
        {
            const Gfloat reach = (type == GMK_STAR || type == GMK_DIAGONAL_CROSS)
                ? radius * std::sqrt(2.0f) : radius;
            includeMark({position.x - reach - 0.5f, position.x + reach + 0.5f,
                position.y - reach - 0.5f, position.y + reach + 0.5f});
        }

        selectColor(colorIndex);
        body << "gsave\n";
        writePoint(body, position);
        body << " translate\n";
        if (radians != 0)
        {
            constexpr double degreesPerRadian = 57.29577951308232;
            body << radians * degreesPerRadian << " rotate\n";
        }
        body << "1 setlinewidth\n[] 0 setdash\n" << radius << ' ' << procedure << "\ngrestore\n";
        return true;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (area.interior == GHATCH)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &span)
                {
                    polyline(span, transform, GLN_SOLID, area.colorIndex, 1, clip);
                });
            return;
        }
        const std::vector<Gpoint> path = mapPath(area.points, transform);
        if (path.size() < 3 || !selectClip(transform, clip))
        {
            return;
        }
        if (encapsulated)
        {
            const std::optional<Glimit> ink = area.interior == GHOLLOW
                ? gks::epsOutlineBounds(path, *activeClip) : gks::epsPolygonBounds(path, *activeClip);
            if (!includeInk(ink))
            {
                return;
            }
        }
        else
        {
            includeMark(pointBounds(path, area.interior == GHOLLOW ? 0.5f : 0));
        }
        if (area.interior == GPATTERN && paintPattern(area, transform, path))
        {
            return;
        }
        selectColor(area.colorIndex);
        if (area.interior == GHOLLOW)
        {
            selectStroke(GLN_SOLID, 1);
        }
        writePath(body, path);
        body << "closepath\n" << (area.interior == GHOLLOW ? "stroke\n" : "eofill\n");
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = gks::mapWorkstationPoint(array.rectangle.ul, transform, scale);
        const Gpoint last = gks::mapWorkstationPoint(array.rectangle.lr, transform, scale);
        const Gpoint span{last.x - first.x, last.y - first.y};
        const Guint width = array.dimensions.x_dim;
        const Guint height = array.dimensions.y_dim;
        if (!finitePoint(first) || !finitePoint(span) || span.x == 0 || span.y == 0
            || width == 0 || height == 0 || width > std::numeric_limits<Gint>::max()
            || height > std::numeric_limits<Gint>::max()
            || !selectClip(transform, array.clip ? &*array.clip : nullptr))
        {
            return;
        }

        const Glimit rectangle{std::min(first.x, last.x), std::max(first.x, last.x),
            std::min(first.y, last.y), std::max(first.y, last.y)};
        if (encapsulated)
        {
            const Glimit ink = intersect(rectangle, *activeClip);
            if (!nonempty(ink) || !includeInk(ink))
            {
                return;
            }
        }
        else
        {
            includeMark(rectangle);
        }
        body << "gsave\n";
        writePoint(body, first);
        body << " translate\n";
        writePoint(body, span);
        body << " scale\n/" << (grayscale ? "DeviceGray" : "DeviceRGB") << " setcolorspace\n"
            "{ 2 dict begin /encoded currentfile /ASCII85Decode filter def\n"
            "/samples encoded << /EarlyChange 1 >> /LZWDecode filter def\n"
            "<< /ImageType 1 /Width " << width << " /Height " << height
            << " /BitsPerComponent 8\n/Decode " << (grayscale ? "[0 1]" : "[0 1 0 1 0 1]")
            << " /ImageMatrix [" << width << " 0 0 " << height << " 0 0]\n"
            "/DataSource samples >> image\nsamples closefile encoded flushfile end } exec\n";

        LzwImage image(body);
        for (Guint row = 0; row < height; ++row)
        {
            for (Guint column = 0; column < width; ++column)
            {
                const Gcobundl color = realizedColor(array.colorAt(column, row));
                image.write(colorSample(color.red));
                if (!grayscale)
                {
                    image.write(colorSample(color.green));
                    image.write(colorSample(color.blue));
                }
            }
        }
        image.close();
        body << "grestore\n";
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const std::optional<NativeText> native = courierLayout(text);
        if (!native)
        {
            gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &path)
            {
                polyline(path, transform, GLN_SOLID, text.colorIndex, 1, clip);
            });
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = gks::mapWorkstationPoint(native->origin, transform, scale);
        const Gpoint x{native->x.x * scale, native->x.y * scale};
        const Gpoint y{native->y.x * scale, native->y.y * scale};
        if (!finitePoint(origin) || !finitePoint(x) || !finitePoint(y) || !selectClip(transform, clip))
        {
            return;
        }
        if (encapsulated)
        {
            if (!includeGlyphs(text.string, *native, transform))
            {
                return;
            }
        }
        else
        {
            const std::vector<Gpoint> textBounds = mapPath({
                native->map(-0.023f, courierBottom), native->map(native->advance + 0.115f, courierBottom),
                native->map(-0.023f, courierTop), native->map(native->advance + 0.115f, courierTop)
            }, transform);
            if (!textBounds.empty())
            {
                includeMark(pointBounds(textBounds, 0));
            }
        }
        selectColor(text.colorIndex);
        usesCourier = true;
        if (!courierSelected)
        {
            body << "/GksCourier findfont 1 scalefont setfont\n";
            courierSelected = true;
        }
        body << "gsave\n[";
        writePoint(body, x);
        body << ' ';
        writePoint(body, y);
        body << ' ';
        writePoint(body, origin);
        body << "] concat\n0 0 moveto\n";
        writeLiteral(body, text.string);
        body << " show\ngrestore\n";
    }

    bool textExtent(const gks::Text &text, [[maybe_unused]] const Gtran &transform,
        Gextent &extent) const override
    {
        const std::optional<NativeText> native = courierLayout(text);
        extent = native ? native->extent() : gks::strokeTextExtent(text);
        return true;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        palette[index] = color;
    }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = realizedColor(first + static_cast<Gint>(index));
        }
        return gks::ColorRead::Complete;
    }

    std::optional<Gipoint> rasterSize() const override
    {
        return canvasSize();
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (!encapsulated)
        {
            return completePage();
        }
        return pageBounds ? completeIllustration() : clearForRegeneration();
    }

    bool clearForRegeneration() override
    {
        if (failed)
        {
            return false;
        }
        resetPendingPage();
        return true;
    }

    bool update() override
    {
        if (!failed && output)
        {
            std::ostream &stream = output->stream();
            stream.flush();
            failed = !stream;
        }
        return !failed;
    }

    bool close() override
    {
        if (encapsulated)
        {
            return completeIllustration();
        }
        if (completePage())
        {
            std::ostream &stream = output->stream();
            stream << "%%Trailer\n%%BoundingBox: ";
            writeBounds(stream, documentBounds.value_or(Glimit{}));
            stream << "\n%%Pages: " << pages << "\n%%EOF\n";
            update();
        }
        const bool closed = output->close();
        return !failed && closed;
    }

private:
    bool paintPattern(const gks::FillArea &area, const Gtran &transform,
        const std::vector<Gpoint> &path)
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = gks::mapWorkstationPoint(area.patternReference, transform, scale);
        const Gpoint x{area.patternWidth.x * scale, area.patternWidth.y * scale};
        const Gpoint y{area.patternHeight.x * scale, area.patternHeight.y * scale};
        if (!finitePoint(origin) || !finitePoint(x) || !finitePoint(y)
            || x.x * y.y == x.y * y.x)
        {
            return false;
        }

        const gks::IndexedPattern &pattern = area.indexedPattern ? *area.indexedPattern : defaultPattern;
        const double width = 1.0 / pattern.dimensions.x_dim;
        const double height = 1.0 / pattern.dimensions.y_dim;
        body << "gsave\n<< /PatternType 1 /PaintType 1 /TilingType 1\n"
            "/BBox [0 0 1 1] /XStep 1 /YStep 1\n/PaintProc { pop\n";
        const std::optional<Gcobundl> savedColor = std::exchange(activeColor, std::nullopt);
        for (Guint row = 0; row < pattern.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < pattern.dimensions.x_dim; ++column)
            {
                const std::size_t index = static_cast<std::size_t>(row) * pattern.dimensions.x_dim + column;
                selectColor(pattern.colors[index]);
                body << column * width << ' ' << 1 - (row + 1) * height
                    << ' ' << width << ' ' << height << " rectfill\n";
            }
        }
        activeColor = savedColor;
        body << "} bind\n>> [";
        writePoint(body, x);
        body << ' ';
        writePoint(body, y);
        body << ' ';
        writePoint(body, origin);
        body << "] makepattern\n/Pattern setcolorspace setpattern\n";
        writePath(body, path);
        body << "closepath\neofill\ngrestore\n";
        return true;
    }

    void selectStroke(Gint lineType, Gfloat width)
    {
        width = std::isfinite(width) ? std::clamp(width, 1.0f, 64.0f) : 1.0f;
        if (activeWidth != width)
        {
            body << width << " setlinewidth\n";
        }
        if (activeLine != lineType || (lineType != GLN_SOLID && activeWidth != width))
        {
            body << '[';
            const char *spacing = "";
            for (Gint segment : gks::lineDashPattern(lineType))
            {
                body << spacing << segment * width;
                spacing = " ";
            }
            body << "] 0 setdash\n";
        }
        activeWidth = width;
        activeLine = lineType;
    }

    static unsigned char colorSample(Gfloat component)
    {
        return static_cast<unsigned char>(std::lround(component * 255.0f));
    }

    Gcobundl realizedColor(Gint index) const
    {
        const Gcobundl color = palette[index];
        if (grayscale)
        {
            const Gfloat gray = 0.30f * color.red + 0.59f * color.green + 0.11f * color.blue;
            return {gray, gray, gray};
        }
        return color;
    }

    void selectColor(Gint index)
    {
        const Gcobundl color = realizedColor(index);
        if (activeColor && activeColor->red == color.red && activeColor->green == color.green
            && activeColor->blue == color.blue)
        {
            return;
        }
        activeColor = color;
        writeColor(body, color);
    }

    void writeColor(std::ostream &out, const Gcobundl &color) const
    {
        out << color.red;
        if (grayscale)
        {
            out << " setgray\n";
        }
        else
        {
            out << ' ' << color.green << ' ' << color.blue << " setrgbcolor\n";
        }
    }

    void writeBackground(std::ostream &out) const
    {
        const Gipoint canvas = canvasSize();
        out << "0 0 " << canvas.x - 1 << ' ' << canvas.y - 1 << " rectfill\n";
    }

    bool includeGlyphs(std::string_view text, const NativeText &layout, const Gtran &transform)
    {
        bool visible = false;
        for (std::size_t index = 0; index < text.size(); ++index)
        {
            const gks::CourierInk glyph = gks::courierInk[static_cast<unsigned char>(text[index])];
            if (glyph.left == glyph.right || glyph.bottom == glyph.top)
            {
                continue;
            }
            const Gfloat origin = static_cast<Gfloat>(index) * courierAdvance;
            const Gfloat left = origin + glyph.left / 1000.0f;
            const Gfloat right = origin + glyph.right / 1000.0f;
            const Gfloat bottom = glyph.bottom / 1000.0f;
            const Gfloat top = glyph.top / 1000.0f;
            const std::vector<Gpoint> box = mapPath({
                layout.map(left, bottom), layout.map(right, bottom),
                layout.map(right, top), layout.map(left, top)
            }, transform);
            if (includeInk(gks::epsPolygonBounds(box, *activeClip)))
            {
                visible = true;
            }
        }
        return visible;
    }

    bool includeInk(const std::optional<Glimit> &bounds)
    {
        if (!bounds)
        {
            return false;
        }
        if (!pageBounds)
        {
            const Gcobundl color = realizedColor(0);
            if (color.red != 1 || color.green != 1 || color.blue != 1)
            {
                epsBackground = color;
                include(pageBounds, canvasBounds());
            }
        }
        include(pageBounds, *bounds);
        return true;
    }

    void includeMark(const Glimit &bounds)
    {
        const Glimit visible = intersect(bounds, *activeClip);
        if (nonempty(visible))
        {
            include(pageBounds, visible);
        }
    }

    Gipoint canvasSize() const
    {
        return encapsulated ? gks::epsRaster(landscape) : gks::postScriptRaster(landscape);
    }

    Glimit canvasBounds() const
    {
        const Gipoint canvas = canvasSize();
        return {0, static_cast<Gfloat>(canvas.x - 1), 0, static_cast<Gfloat>(canvas.y - 1)};
    }

    void paintBackground()
    {
        const Gcobundl color = realizedColor(0);
        if (color.red != 1 || color.green != 1 || color.blue != 1)
        {
            include(pageBounds, canvasBounds());
            selectColor(0);
            writeBackground(body);
        }
    }

    bool selectClip(const Gtran &transform, const Glimit *clip)
    {
        const Glimit window = clip ? intersect(*clip, transform.w) : transform.w;
        if (failed || !nonempty(window))
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint lower = gks::mapWorkstationPoint({window.xmin, window.ymin}, transform, scale);
        const Gpoint upper = gks::mapWorkstationPoint({window.xmax, window.ymax}, transform, scale);
        const Glimit bounds = intersect({lower.x, upper.x, lower.y, upper.y}, canvasBounds());
        if (!nonempty(bounds))
        {
            return false;
        }
        if (activeClip && equalLimits(*activeClip, bounds))
        {
            return true;
        }
        if (activeClip)
        {
            body << "grestore\n";
        }
        else if (!encapsulated)
        {
            paintBackground();
        }
        resetAttributes();
        activeClip = bounds;
        body << "gsave\n" << bounds.xmin << ' ' << bounds.ymin << ' '
            << bounds.xmax - bounds.xmin << ' ' << bounds.ymax - bounds.ymin << " rectclip\n";
        return true;
    }

    void writeDrawing(std::ostream &stream)
    {
        stream << body.str();
        if (activeClip)
        {
            stream << "grestore\n";
        }
    }

    Glimit illustrationBounds() const
    {
        const Glimit bounds = pageBounds.value_or(Glimit{});
        if (!landscape || !pageBounds)
        {
            return bounds;
        }
        return {gks::epsShortExtent - bounds.ymax, gks::epsShortExtent - bounds.ymin,
            bounds.xmin, bounds.xmax};
    }

    bool openIllustration()
    {
        if (failed || output)
        {
            return !failed;
        }
        output = nextFrame ? nextFrame(pages + 1) : nullptr;
        failed = !output || !output->stream();
        if (!failed)
        {
            output->stream().imbue(std::locale::classic());
        }
        return !failed;
    }

    bool completeIllustration()
    {
        if (!output && !pageBounds)
        {
            return !failed;
        }
        if (openIllustration())
        {
            std::ostream &stream = output->stream();
            const Glimit bounds = illustrationBounds();
            stream << "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: ";
            writeBounds(stream, bounds);
            stream << "\n%%LanguageLevel: 2\n%%HiResBoundingBox: "
                << std::setprecision(std::numeric_limits<Gfloat>::max_digits10)
                << bounds.xmin << ' ' << bounds.ymin << ' '
                << bounds.xmax << ' ' << bounds.ymax << '\n';
            if (usesCourier)
            {
                stream << "%%DocumentNeededResources: font Courier\n";
            }
            stream << "%%EndComments\n%%BeginProlog\nsave\n16 dict begin\n" << markerProcedures;
            if (usesCourier)
            {
                stream << "%%IncludeResource: font Courier\n" << fontProcedure;
            }
            stream << "%%EndProlog\n";
            if (pageBounds)
            {
                stream << "gsave\n0 setlinecap\n1 setlinejoin\n";
                if (landscape)
                {
                    stream << gks::epsShortExtent << " 0 translate\n90 rotate\n";
                }
                if (epsBackground)
                {
                    writeColor(stream, *epsBackground);
                    writeBackground(stream);
                }
                writeDrawing(stream);
                stream << "grestore\n";
            }
            stream << "end\nrestore\n%%EOF\n";
            update();
        }
        const bool closed = output && output->close();
        output.reset();
        failed = failed || !closed;
        if (failed)
        {
            return false;
        }
        ++pages;
        resetPendingPage();
        return true;
    }

    bool completePage()
    {
        if (failed)
        {
            return false;
        }
        std::ostream &stream = output->stream();
        if (!pageBounds)
        {
            resetPendingPage();
            return static_cast<bool>(stream);
        }
        constexpr Gfloat margin = gks::postScriptMargin;
        const Glimit bounds{pageBounds->xmin + margin, pageBounds->xmax + margin,
            pageBounds->ymin + margin, pageBounds->ymax + margin};
        include(documentBounds, bounds);
        ++pages;
        const Gint width = landscape ? gks::letterHeight : gks::letterWidth;
        const Gint height = landscape ? gks::letterWidth : gks::letterHeight;
        stream << "%%Page: " << pages << ' ' << pages << "\n%%PageBoundingBox: ";
        writeBounds(stream, bounds);
        stream << "\n%%PageOrientation: " << (landscape ? "Landscape" : "Portrait")
            << "\n%%BeginPageSetup\n<< /PageSize [" << width << ' ' << height
            << "] >> setpagedevice\ngsave\n" << gks::postScriptMargin << ' '
            << gks::postScriptMargin << " translate\n0 setlinecap\n1 setlinejoin\n%%EndPageSetup\n";
        writeDrawing(stream);
        stream << "grestore\nshowpage\n";
        if (!update())
        {
            return false;
        }
        resetPendingPage();
        return true;
    }

    void resetPendingPage()
    {
        body.str({});
        pageBounds.reset();
        epsBackground.reset();
        usesCourier = false;
        activeClip.reset();
        resetAttributes();
    }

    void resetAttributes()
    {
        activeColor.reset();
        activeWidth.reset();
        activeLine.reset();
        courierSelected = false;
    }

    std::unique_ptr<gks::PostScriptOutput> output;
    gks::PostScriptFrameFactory nextFrame;
    std::ostringstream body;
    std::optional<Glimit> activeClip;
    std::optional<Glimit> pageBounds;
    std::optional<Glimit> documentBounds;
    std::optional<Gcobundl> epsBackground;
    std::optional<Gcobundl> activeColor;
    std::optional<Gfloat> activeWidth;
    std::optional<Gint> activeLine;
    std::vector<Gcobundl> palette;
    unsigned pages = 0;
    bool landscape;
    bool grayscale;
    bool encapsulated;
    bool courierSelected = false;
    bool usesCourier = false;
    bool failed = false;
};
} // namespace

void gks::postScriptPredefinedPattern([[maybe_unused]] Gint index, Gint count, Gptbundl &pattern)
{
    pattern.dimensions = defaultPattern.dimensions;
    std::copy_n(defaultPattern.colors.begin(), std::min<Gint>(count, 4), pattern.colors);
}

namespace
{
struct FileConnection
{
    std::string path;
    bool landscape;
    bool grayscale;
};

bool consume(std::string_view &path, std::string_view prefix)
{
    if (path.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    path.remove_prefix(prefix.size());
    return true;
}

std::optional<FileConnection> fileConnection(const Gconn *connection)
{
    if (!connection)
    {
        return std::nullopt;
    }
    std::string_view path = connection;
    const bool landscape = consume(path, "landscape:");
    const bool grayscale = consume(path, "gray:");
    if (path.empty())
    {
        return std::nullopt;
    }
    return FileConnection{std::string(path), landscape, grayscale};
}
} // namespace

std::unique_ptr<gks::Workstation> gks::openPostScript(const Gconn *connection)
{
    const std::optional<FileConnection> file = fileConnection(connection);
    return file ? openPostScriptOutput(std::make_unique<FileOutput>(file->path),
        file->landscape, file->grayscale) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openEps(const Gconn *connection)
{
    const std::optional<FileConnection> file = fileConnection(connection);
    if (!file)
    {
        return {};
    }
    gks::PostScriptFrameFactory next = [path = std::filesystem::path(file->path)](unsigned number)
    {
        const std::filesystem::path name = path.parent_path()
            / (path.stem().string() + "-" + std::to_string(number) + path.extension().string());
        return std::make_unique<FileOutput>(name.string(), true);
    };
    return openEpsOutput(std::make_unique<FileOutput>(file->path), std::move(next),
        file->landscape, file->grayscale);
}

std::unique_ptr<gks::Workstation> gks::openEpsOutput(std::unique_ptr<PostScriptOutput> output,
    PostScriptFrameFactory nextFrame, bool landscape, bool grayscale)
{
    if (!output || !output->stream())
    {
        return {};
    }
    return std::make_unique<PostScriptWorkstation>(std::move(output), landscape,
        grayscale, true, std::move(nextFrame));
}

std::unique_ptr<gks::Workstation> gks::openPostScriptOutput(std::unique_ptr<PostScriptOutput> output,
    bool landscape, bool grayscale)
{
    if (!output || !output->stream())
    {
        return {};
    }
    std::unique_ptr<PostScriptWorkstation> workstation =
        std::make_unique<PostScriptWorkstation>(std::move(output), landscape, grayscale);
    if (!workstation->ready())
    {
        return {};
    }
    return workstation;
}
