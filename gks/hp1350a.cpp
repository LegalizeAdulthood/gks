#include <gks/hp1350a.h>

#include <gks/character_terminal.h>
#include <gks/hp1350a_serial.h>
#include <gks/plotter_capture.h>
#include <gks/plotter_raster.h>
#include <gks/polyline.h>
#include <gks/raster_pattern.h>
#include <gks/resident_segment_edit.h>
#include <gks/stroke_text.h>

#include <array>
#include <bitset>
#include <charconv>
#include <cstdint>
#include <cmath>
#include <utility>

namespace
{
constexpr std::string_view startupPrefix = "\x03\x14:";
constexpr std::string_view resetMemory = "EM:EN:EX:SN:SX:";
constexpr std::array<Gcobundl, 4> hp1338aColors{{
    {0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}
}};

std::string startupCommands(bool stayBlank)
{
    std::string commands(startupPrefix);
    if (stayBlank)
    {
        commands += "BM:";
    }
    commands += resetMemory;
    if (!stayBlank)
    {
        commands += "UM:";
    }
    return commands;
}

std::string addressedCommand(std::string_view command, std::size_t address)
{
    return std::string(command) + std::to_string(address) + ",:";
}

struct WordSpan
{
    std::size_t first;
    std::size_t count;
    std::size_t refreshTicks;
};

struct DisplayState
{
    std::size_t words = 0;
    std::size_t refreshTicks = 0;
    std::size_t highestWord = 0;
    std::optional<bool> beam;
    std::optional<Gipoint> position;
    std::optional<Gint> characterSize;
    std::optional<Gint> auxiliary;
    std::optional<Gint> file;
    std::bitset<64> residentFiles;
    std::array<WordSpan, 64> allocations{};
    std::bitset<64> blankedFiles;
    std::array<std::bitset<3>, 16> residentGroups;
};

Gipoint nearestEndpoint(const Gpoint &point)
{
    return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
}

bool inside(const Gpoint &point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

struct NativeLabel
{
    Gipoint origin;
    Gint characterSize;
    Gextent extent;
};

std::optional<Gint> characterSizeFor(const gks::Text &text, Gfloat scale)
{
    const bool horizontal = text.base.x > 0 && text.base.y == 0
        && text.up.x == 0 && text.up.y > 0;
    const bool rotated = text.base.x == 0 && text.base.y > 0
        && text.up.x < 0 && text.up.y == 0;
    const Gfloat height = std::hypot(text.up.x, text.up.y) * scale;
    const Gfloat width = std::hypot(text.base.x, text.base.y) * scale;
    if ((!horizontal && !rotated) || std::abs(height - width) > 0.01f)
    {
        return std::nullopt;
    }

    // Chapter 3 gives the cell advances. The character generator is 8 by 12.
    constexpr std::array<Gfloat, 4> heights{12, 24, 48, 96};
    for (std::size_t index = 0; index < heights.size(); ++index)
    {
        if (std::abs(heights[index] - height) <= 0.01f)
        {
            return static_cast<Gint>(index) + (rotated ? 4 : 0);
        }
    }
    return std::nullopt;
}

bool matchesNativeGlyph(char value)
{
    // Exclude positions reassigned by the modified ASCII ROM.
    constexpr std::string_view punctuation = " !\"#$%&'()*+,-./:;<=>?@[]|";
    return (value >= '0' && value <= '9') || (value >= 'A' && value <= 'Z')
        || (value >= 'a' && value <= 'z') || punctuation.find(value) != std::string_view::npos;
}

std::optional<NativeLabel> realizeLabel(const gks::Text &text, const Gtran &transform,
    const Glimit &bounds, gks::Hp1351aRom rom)
{
    const bool modified = text.font.font == GTX_HP1351A_MODIFIED_ASCII
        && rom == gks::Hp1351aRom::AlternateAscii;
    if (rom == gks::Hp1351aRom::Unknown || (text.font.font != 1 && !modified)
        || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || (text.alignment.ver != GAV_BOTTOM && text.alignment.ver != GAV_BASE
            && text.alignment.ver != GAV_NORMAL)
        || text.expansion != 1 || text.spacing != 0 || text.string.empty()
        || !std::all_of(text.string.begin(), text.string.end(), [modified](unsigned char value)
            { return modified ? value >= 32 && value <= 127 : matchesNativeGlyph(value); }))
    {
        return std::nullopt;
    }

    const Gfloat scale = gks::workstationScale(transform);
    const std::optional<Gint> size = characterSizeFor(text, scale);
    if (!size)
    {
        return std::nullopt;
    }
    const Gint factor = 1 << (*size % 4);
    const Gfloat advance = 12.0f * factor * static_cast<Gfloat>(text.string.size());
    const Gfloat height = 12.0f * factor;
    const Gfloat aligned = text.alignment.hor == GAH_CENTER ? advance / 2
        : (text.alignment.hor == GAH_RIGHT ? advance : 0);
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gfloat dx = *size < 4 ? 1.0f : 0.0f;
    const Gfloat dy = *size < 4 ? 0.0f : 1.0f;
    const Gpoint origin{std::round(anchor.x - aligned * dx), std::round(anchor.y - aligned * dy)};
    const auto at = [&](Gfloat along, Gfloat above) -> Gpoint
    {
        return {origin.x + along * dx - above * dy, origin.y + along * dy + above * dx};
    };
    const std::array<Gpoint, 4> device{origin, at(advance, 0), at(advance, height), at(0, height)};
    std::array<Gpoint, 4> corners{};
    for (std::size_t index = 0; index < corners.size(); ++index)
    {
        const Gpoint &point = device[index];
        corners[index] = {transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
        if (!inside(point, bounds) || !inside(corners[index], transform.w)
            || (text.clip && !inside(corners[index], *text.clip)))
        {
            return std::nullopt;
        }
    }
    const Gint code = *size + (rom == gks::Hp1351aRom::AlternateAscii ? 8 : 0);
    return NativeLabel{nearestEndpoint(origin), code,
        {corners[1], corners[0], corners[1], corners[2], corners[3]}};
}

class HpVectorDisplay : public gks::Workstation
{
public:
    HpVectorDisplay(std::unique_ptr<gks::TerminalByteSink> sink, Gwstype model,
        gks::Hp1351aOptions options)
        : sink(std::move(sink)), serial(dynamic_cast<gks::Hp1350aSerialSink *>(this->sink.get())),
          serial52105(model == GWSTYPE_HP1351A ? dynamic_cast<gks::Hp1351aSerialSink *>(serial) : nullptr),
          model(model), options(options), raster(model == GWSTYPE_HP1351A ? gks::hp1351aRaster : gks::hp1350aRaster),
          bounds{0, raster.x - 1.0f, 0, raster.y - 1.0f},
          memoryWords(model == GWSTYPE_HP1351A ? 8192 : options.lineSync ? 2047 : 2048)
    {
        levels[1] = quantize({1, 1, 1});
    }

    bool open()
    {
        if (model == GWSTYPE_HP1351A && serial && (!serial52105 || !serial52105->resetInterface()))
        {
            return false;
        }
        return write(startupCommands(false));
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat width, const Glimit *clip) override
    {
        const Gint level = colorLevel(colorIndex);
        if (level == 0 || overflow)
        {
            return;
        }
        if (width >= 1.5f && gks::strokePlotterPolyline(points, transform, lineType, width,
                clip, raster, 1, gks::hp1350aMaxLineWidth,
                [&](const std::vector<Gpoint> &span) { encodePath(span, level); }))
        {
            return;
        }
        const gks::PolylineVisitor map = [&](const std::vector<Gpoint> &path)
        {
            gks::forEachDevicePolyline(path, transform, [&](const std::vector<Gpoint> &device)
            {
                gks::forEachClippedPolyline(device, bounds,
                    [&](const std::vector<Gpoint> &visible)
                    {
                        gks::forEachDashedPolyline(visible, lineType,
                            [&](const std::vector<Gpoint> &run) { encodePath(run, level); });
                    });
            });
        };
        if (clip)
        {
            gks::forEachClippedPolyline(points, *clip, map);
        }
        else
        {
            map(points);
        }
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        gks::plotIndexedCells(array, transform, raster, 1,
            [&](const std::vector<Gpoint> &span, Gint level) { encodePath(span, level); },
            [&](Gpoint point, Gint level) { encodePath({point, point}, level); },
            [&](Gint index) { return colorLevel(index); });
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        if (area.points.empty() || overflow)
        {
            return;
        }
        if (area.interior == GPATTERN && area.indexedPattern)
        {
            fillPattern(area, transform);
            return;
        }
        const Gint level = colorLevel(area.colorIndex);
        if (level == 0)
        {
            return;
        }
        if (area.interior == GSOLID)
        {
            gks::forEachPlotterFillSpan(area, transform, 1,
                [&](const std::vector<Gpoint> &span)
                {
                    gks::forEachClippedPolyline(span, bounds,
                        [&](const std::vector<Gpoint> &visible) { encodePath(visible, level); });
                });
            return;
        }
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const gks::PolylineVisitor draw = [&](const std::vector<Gpoint> &points)
        {
            polyline(points, transform, GLN_SOLID, area.colorIndex, 1, clip);
        };
        if (area.interior == GHATCH)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex, draw);
            return;
        }
        std::vector<Gpoint> outline = area.points;
        outline.push_back(outline.front());
        draw(outline);
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, Gfloat size, Gint colorIndex, Gfloat deviceRadius, const Gpoint &markerUp) override
    {
        const std::string_view symbol = markerSymbol(type);
        constexpr std::array<Gfloat, 4> scales{1, 2, 4, 8};
        const auto nativeSize = std::find(scales.begin(), scales.end(), size);
        const bool upright = markerUp.x == 0 && markerUp.y > 0;
        // The plotting symbols use the same counterclockwise CS rotation as text.
        const bool rotated = type < 0 && markerUp.x < 0 && markerUp.y == 0;
        if (symbol.empty() || nativeSize == scales.end() || (!upright && !rotated)
            || deviceRadius != gks::nominalMarkerRadius * size)
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        const Gpoint position = gks::mapWorkstationPoint(center, transform, scale);
        // Bound the whole centered glyph, including a quantized beam origin.
        const Gfloat radius = 6 * size + 0.5f;
        const Gfloat margin = radius / scale;
        const Gpoint lower{center.x - margin, center.y - margin};
        const Gpoint upper{center.x + margin, center.y + margin};
        if (!inside(lower, transform.w) || !inside(upper, transform.w)
            || (clip && (!inside(lower, *clip) || !inside(upper, *clip)))
            || !inside({position.x - radius, position.y - radius}, bounds)
            || !inside({position.x + radius, position.y + radius}, bounds))
        {
            return false;
        }
        if (const Gint level = colorLevel(colorIndex))
        {
            const Gint sizeCode = static_cast<Gint>(nativeSize - scales.begin()) + (rotated ? 4 : 0);
            encodeText(nearestEndpoint(position), sizeCode, symbol, level);
        }
        return true;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Gint level = colorLevel(text.colorIndex);
        if (level == 0 || overflow)
        {
            return;
        }
        if (const std::optional<NativeLabel> label = realizeLabel(text, transform, bounds, options.rom))
        {
            encodeText(label->origin, label->characterSize, text.string, level);
            return;
        }

        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const gks::PolylineVisitor draw = [&](const std::vector<Gpoint> &points)
        {
            polyline(points, transform, GLN_SOLID, text.colorIndex, 1, clip);
        };
        const bool filled = gks::usesGliFilledFont(text);
        gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &points)
        {
            if (filled)
            {
                gks::forEachFillSpan(points, transform, clip, draw);
            }
            draw(points);
        }, filled);
    }

    bool textExtent(const gks::Text &text, const Gtran &transform, Gextent &extent) const override
    {
        const std::optional<NativeLabel> label = realizeLabel(text, transform, bounds, options.rom);
        extent = label ? label->extent : gks::strokeTextExtent(text, gks::usesGliFilledFont(text));
        return true;
    }

    GError setPicture(const Ghp135xpicture &request)
    {
        const auto resident = [&](Gint id) {
            return id == -1 || (id >= 1
                && static_cast<std::size_t>(id) < queued.residentFiles.size()
                && queued.residentFiles.test(id));
        };
        if (request.blanked < -1 || request.blanked > 1
            || (request.hideFrame != -1 && request.hideFrame == request.showFrame)
            || !resident(request.hideFrame) || !resident(request.showFrame))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (request.hideFrame != -1)
        {
            editResidentSegment({gks::ResidentSegmentEditKind::Visibility,
                request.hideFrame, GINVISIBLE});
        }
        if (request.showFrame != -1)
        {
            editResidentSegment({gks::ResidentSegmentEditKind::Visibility,
                request.showFrame, GVISIBLE});
        }
        if (request.blanked != -1)
        {
            pictureBlanked = request.blanked != 0;
        }
        return update() ? GERROR_NONE : GERROR_IO_ERROR_WHILE_WRITING_WS;
    }

    Ghp135xpresentation currentPresentation() const { return presentation; }

    GError setPresentation(const Ghp135xpresentation &value)
    {
        if (value.displayMask < 0 || value.displayMask > 15
            || (value.blink != 0 && value.blink != 1) || !supportsPresentation(value))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        presentation = value;
        return GERROR_NONE;
    }

    std::optional<Gint> realizableColorCount() const override { return maxLevel() + 1; }

    Gcobundl realizedColor(Gint index, const Gcobundl &color) const
    {
        return levelColor(index == 0 ? 0 : quantize(color));
    }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        const std::size_t start = static_cast<std::size_t>(first);
        const std::size_t capacity = maxLevel() + 1;
        if (start > capacity || count > capacity - start)
        {
            return gks::ColorRead::Unavailable;
        }
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = levelColor(levels[start + index]);
        }
        return gks::ColorRead::Complete;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        if (index > 0 && index <= maxLevel())
        {
            levels[index] = quantize(color);
        }
    }

    bool supportsResidentSegments() const override { return true; }

    gks::ResidentSegmentIdRange residentSegmentIdRange() const override
    {
        if (usesGroupedFiles())
        {
            return {1, model == GWSTYPE_HP1351A ? 15 : 7};
        }
        return {1, model == GWSTYPE_HP1351A ? 63 : 31};
    }

    bool beginResidentSegment(const Gsegattr &attributes) override
    {
        const gks::ResidentSegmentIdRange range = residentSegmentIdRange();
        if ((deviceStateLost && !replacing) || !supportsResidentSegments()
            || residentId || attributes.seg < range.first
            || attributes.seg > range.last || queued.residentFiles.test(attributes.seg))
        {
            return false;
        }
        residentId = attributes.seg;
        residentBlanked = attributes.vis == GINVISIBLE;
        if (usesGroupedFiles())
        {
            stopNaming();
            queued.residentGroups[*residentId].reset();
        }
        else
        {
            selectFile(attributes.seg);
            queued.blankedFiles.set(attributes.seg, residentBlanked);
        }
        queued.position.reset();
        fileStart = queued.words;
        fileStartRefresh = queued.refreshTicks;
        return true;
    }

    bool endResidentSegment() override
    {
        if (!fileStart || overflow || queued.words == *fileStart)
        {
            return false;
        }
        queued.residentFiles.set(*residentId);
        queued.allocations[*residentId] = {*fileStart, queued.words - *fileStart,
            queued.refreshTicks - fileStartRefresh};
        stopNaming();
        queued.position.reset();
        fileStart.reset();
        residentId.reset();
        return true;
    }

    bool redisplayResidentSegments() override
    {
        // Refresh already reads the display memory continuously.
        return !deviceStateLost && queued.residentFiles.any();
    }

    bool editResidentSegment(const gks::ResidentSegmentEdit &edit) override
    {
        const gks::ResidentSegmentIdRange range = residentSegmentIdRange();
        if ((deviceStateLost && !replacing) || edit.id < range.first || edit.id > range.last
            || !queued.residentFiles.test(edit.id))
        {
            return false;
        }
        if (edit.kind == gks::ResidentSegmentEditKind::Visibility)
        {
            forResidentFiles(edit.id, [&](Gint file)
            {
                queued.blankedFiles.set(file, edit.visibility == GINVISIBLE);
            });
            return true;
        }
        if (edit.kind != gks::ResidentSegmentEditKind::Delete)
        {
            return false;
        }
        forResidentFiles(edit.id, [&](Gint file)
        {
            pending += addressedCommand("EF", file);
        });
        // EF leaves pen-off words and rewinds the device write pointer.
        const WordSpan allocation = queued.allocations[edit.id];
        if (allocation.first + allocation.count == queued.words)
        {
            // Only a trailing allocation can be reused without changing
            // the relative order of subsequent GKS output and live files.
            queued.words = allocation.first;
            queued.refreshTicks -= allocation.refreshTicks;
        }
        queued.residentFiles.reset(edit.id);
        queued.allocations[edit.id] = {};
        if (queued.words < memoryWords)
        {
            pending += addressedCommand("FL", queued.words);
        }
        queued.position.reset();
        queued.beam.reset();
        return true;
    }

    bool patchResidentImage(Gint id, const std::function<void(gks::Workstation &)> &draw)
    {
        if (deviceStateLost || overflow || replacing || queued.file || usesGroupedFiles()
            || options.refreshLimitUs != 0
            || id < residentSegmentIdRange().first || id > residentSegmentIdRange().last
            || !queued.residentFiles.test(id))
        {
            return false;
        }

        HpVectorDisplay image(nullptr, model, options);
        image.levels = levels;
        image.queued.auxiliary = queued.auxiliary;
        Gsegattr attributes{};
        attributes.seg = id;
        if (!image.beginResidentSegment(attributes))
        {
            return false;
        }
        draw(image);
        const WordSpan allocated = queued.allocations[id];
        if (image.overflow || image.queued.words > allocated.count)
        {
            return false;
        }

        if (image.queued.words < allocated.count)
        {
            // EF leaves the entire allocation addressable with pen-off words.
            pending += addressedCommand("EF", id);
        }
        if (image.queued.words && image.endResidentSegment())
        {
            pending += addressedCommand("FL", allocated.first);
            pending += image.pending;
        }
        if (queued.blankedFiles.test(id))
        {
            pending += addressedCommand("BF", id);
        }
        if (queued.words < memoryWords)
        {
            pending += addressedCommand("FL", queued.words);
        }
        queued.beam = image.queued.beam;
        queued.auxiliary = image.queued.auxiliary;
        queued.characterSize = image.queued.characterSize;
        queued.position.reset();
        return true;
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && committed.words == 0 && queued.words == 0
            && !deviceStateLost)
        {
            return true;
        }
        return clearForRegeneration() && update();
    }

    bool clearForRegeneration() override
    {
        clearPending();
        queued = {};
        queued.highestWord = committed.highestWord;
        fileStart.reset();
        residentId.reset();
        overflow = false;
        replacing = true;
        return true;
    }

    bool update() override
    {
        if (overflow)
        {
            clearPending();
            queued = committed;
            fileStart.reset();
            residentId.reset();
            overflow = false;
            replacing = false;
            return false;
        }
        if ((deviceStateLost && serial52105 && !serial52105->resetInterface())
            || !write(commandsForUpdate()))
        {
            deviceStateLost = true;
            return false;
        }
        if (replacing)
        {
            displayedCommands.clear();
        }
        displayedCommands += pending;
        committed = queued;
        committedPictureBlanked = pictureBlanked;
        clearPending();
        replacing = false;
        deviceStateLost = false;
        return true;
    }

    bool close() override
    {
        if (!overflow)
        {
            stopNaming();
        }
        return update();
    }

private:
    std::string_view markerSymbol(Gint type) const
    {
        if (type == GMK_PLUS)
        {
            return "\x0b\x0c";
        }
        if (type == GMK_DIAGONAL_CROSS)
        {
            return "\x0e";
        }
        if (options.rom == gks::Hp1351aRom::Unknown)
        {
            return {};
        }
        switch (type)
        {
        case GMK_HP135X_HORIZONTAL_TICK: return "\x0c";
        case GMK_HP135X_VERTICAL_TICK: return "\x0b";
        case GMK_HP135X_RECTANGLE: return "\x0f";
        case GMK_HP135X_DIAMOND: return "\x1e";
        case GMK_HP135X_LEFT_POINTER: return model == GWSTYPE_HP1351A ? "\x13" : "";
        default: return {};
        }
    }

    bool write(std::string_view bytes)
    {
        if (serial52105)
        {
            return gks::writeHp1351aSerialCommands(*serial52105, bytes);
        }
        return serial ? gks::writeHp1350aSerialCommands(*serial, bytes)
            : gks::writeTerminalBytes(*sink, bytes);
    }

    std::string changedFileVisibility(const std::bitset<64> &previous) const
    {
        const std::bitset<64> changed = queued.blankedFiles ^ previous;
        std::string commands;
        if (changed.any())
        {
            for (std::size_t id = 1; id < changed.size(); ++id)
            {
                if (changed.test(id))
                {
                    commands += addressedCommand(queued.blankedFiles.test(id) ? "BF" : "UF", id);
                }
            }
        }
        // UF with WX active can apply that routing to the unblanked file.
        if (queued.auxiliary && (changed & previous).any())
        {
            return "SX:" + commands + addressedCommand("WX", *queued.auxiliary);
        }
        return commands;
    }

    std::string commandsForUpdate() const
    {
        if (deviceStateLost)
        {
            const bool stayBlank = model == GWSTYPE_HP1351A;
            std::string commands = startupCommands(stayBlank);
            if (!stayBlank)
            {
                commands += "BM:";
            }
            if (!replacing)
            {
                commands += displayedCommands;
            }
            return commands + pending + changedFileVisibility({})
                + (pictureBlanked ? "" : "UM:");
        }
        if (!replacing)
        {
            std::string commands = pending + changedFileVisibility(committed.blankedFiles);
            if (pictureBlanked != committedPictureBlanked)
            {
                const std::string_view blanking = pictureBlanked ? "BM:" : "UM:";
                if (pictureBlanked)
                {
                    commands.insert(0, blanking);
                }
                else
                {
                    commands += blanking;
                }
            }
            return commands;
        }
        std::string reset = "BM:EM:";
        if (options.intensity == gks::Hp1351aIntensity::FileSpeed
            || options.color == gks::Hp135xColorMode::File || committed.residentFiles.any() || queued.residentFiles.any())
        {
            reset += "EN:SN:";
        }
        if (committed.auxiliary || options.color == gks::Hp135xColorMode::Auxiliary
            || options.intensity == gks::Hp1351aIntensity::BinaryZ
            || options.intensity == gks::Hp1351aIntensity::AuxiliarySpeed)
        {
            reset += "EX:SX:";
        }
        return reset + pending + changedFileVisibility({}) + (pictureBlanked ? "" : "UM:");
    }

    void fillPattern(const gks::FillArea &area, const Gtran &transform)
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }
        const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
        gks::forEachPlotterFillSpan(area, transform, 1, [&](const std::vector<Gpoint> &span)
        {
            encodePatternSpan(span, grid, *area.indexedPattern);
        });
    }

    void encodePatternSpan(const std::vector<Gpoint> &span, const gks::RasterPattern &grid,
        const gks::IndexedPattern &pattern)
    {
        const Gint left = static_cast<Gint>(std::ceil(std::max(bounds.xmin, span.front().x)));
        const Gint right = static_cast<Gint>(std::floor(std::min(bounds.xmax, span.back().x)));
        const Gint y = std::lround(span.front().y);
        if (y < bounds.ymin || y > bounds.ymax)
        {
            return;
        }
        const auto wrap = [](Gint value, Gint period) { return (value % period + period) % period; };
        const Gint row = wrap(-y - grid.yOrigin, grid.height);
        const auto levelAt = [&](Gint column)
        {
            return colorLevel(gks::indexedPatternColor(pattern, grid,
                wrap(column - grid.xOrigin, grid.width), row));
        };
        for (Gint start = left; start <= right && !overflow;)
        {
            const Gint level = levelAt(start);
            Gint stop = start + 1;
            while (stop <= right && levelAt(stop) == level)
            {
                ++stop;
            }
            if (level != 0)
            {
                encodePath({{static_cast<Gfloat>(start), static_cast<Gfloat>(y)},
                    {static_cast<Gfloat>(stop - 1), static_cast<Gfloat>(y)}}, level);
            }
            start = stop;
        }
    }

    Gint maxLevel() const
    {
        if (options.color != gks::Hp135xColorMode::Monochrome)
        {
            return 3;
        }
        switch (options.intensity)
        {
        case gks::Hp1351aIntensity::BinaryZ: return 7;
        case gks::Hp1351aIntensity::AuxiliarySpeed:
        case gks::Hp1351aIntensity::FileSpeed: return 3;
        default: return 1;
        }
    }

    Gint quantize(const Gcobundl &color) const
    {
        if (options.color != gks::Hp135xColorMode::Monochrome)
        {
            Gint best = 0;
            Gfloat nearest = 4;
            for (Gint level = 0; level < static_cast<Gint>(hp1338aColors.size()); ++level)
            {
                const Gcobundl &entry = hp1338aColors[level];
                const Gfloat r = color.red - entry.red;
                const Gfloat g = color.green - entry.green;
                const Gfloat b = color.blue - entry.blue;
                const Gfloat distance = r * r + g * g + b * b;
                if (distance < nearest)
                {
                    nearest = distance;
                    best = level;
                }
            }
            return best;
        }
        if (options.intensity == gks::Hp1351aIntensity::Monochrome)
        {
            return gks::realizeHp1350aColor(color).red != 0 ? 1 : 0;
        }
        const Gfloat average = std::clamp((color.red + color.green + color.blue) / 3.0f,
            0.0f, 1.0f);
        return static_cast<Gint>(std::lround(average * maxLevel()));
    }

    Gcobundl levelColor(Gint level) const
    {
        if (options.color != gks::Hp135xColorMode::Monochrome)
        {
            return hp1338aColors[level];
        }
        const Gfloat channel = static_cast<Gfloat>(level) / maxLevel();
        return {channel, channel, channel};
    }

    Gint colorLevel(Gint index) const
    {
        return levels[index >= 0 && index <= maxLevel() ? index : 1];
    }

    bool usesGroupedFiles() const
    {
        return options.color == gks::Hp135xColorMode::File
            || options.intensity == gks::Hp1351aIntensity::FileSpeed;
    }

    Gint groupedFile(Gint id, Gint level) const
    {
        if (options.intensity == gks::Hp1351aIntensity::FileSpeed)
        {
            // Service manual table 3-7 identifies both 16-31 and 48-63 as
            // half-speed. Keep the existing standalone names outside segments.
            constexpr std::array<Gint, 3> standalone{0, 63, 32};
            constexpr std::array<Gint, 3> groups{0, 16, 32};
            return id == 0 ? standalone[level - 1] : groups[level - 1] + id;
        }
        // The 1350A aliases red names 40-47 to physical files 8-15.
        constexpr std::array<Gint, 3> hp1350aGroups{0, 16, 40};
        // 1351A Appendix C and the service manual's 1338A interface test.
        constexpr std::array<Gint, 3> hp1351aGroups{0, 32, 48};
        const std::array<Gint, 3> &groups = model == GWSTYPE_HP1351A ? hp1351aGroups : hp1350aGroups;
        return groups[level - 1] + id;
    }

    Gint physicalFile(Gint name) const
    {
        return model == GWSTYPE_HP1351A ? name : name % 32;
    }

    template<class Visitor>
    void forResidentFiles(Gint id, Visitor visit) const
    {
        if (!usesGroupedFiles())
        {
            visit(id);
            return;
        }
        for (Gint level = 1; level <= 3; ++level)
        {
            if (queued.residentGroups[id].test(level - 1))
            {
                visit(physicalFile(groupedFile(id, level)));
            }
        }
    }

    void stopNaming()
    {
        if (queued.file)
        {
            pending += "SN:";
            queued.file.reset();
        }
    }

    void selectFile(Gint file)
    {
        // The file name is stored per word. The same file can have several runs.
        if (queued.file != file)
        {
            stopNaming();
            pending += addressedCommand("NF", file);
            queued.file = file;
        }
    }

    void selectGroupedFile(Gint level)
    {
        const Gint file = groupedFile(residentId.value_or(0), level);
        if (residentId && !queued.residentGroups[*residentId].test(level - 1))
        {
            queued.residentGroups[*residentId].set(level - 1);
            queued.blankedFiles.set(physicalFile(file), residentBlanked);
        }
        if (queued.file != file)
        {
            queued.position.reset();
        }
        selectFile(file);
    }

    void selectIntensity(Gint level)
    {
        if (options.color == gks::Hp135xColorMode::File)
        {
            selectGroupedFile(level);
            selectRouting();
            return;
        }
        if (options.color == gks::Hp135xColorMode::Auxiliary)
        {
            selectAuxiliary(4 * (level - 1));
            return;
        }
        if (options.intensity == gks::Hp1351aIntensity::FileSpeed)
        {
            if (residentId)
            {
                selectGroupedFile(level);
            }
            else
            {
                selectFile(groupedFile(0, level));
            }
            selectRouting();
            return;
        }
        if (options.intensity == gks::Hp1351aIntensity::Monochrome)
        {
            selectRouting();
            return;
        }
        const Gint code = options.intensity == gks::Hp1351aIntensity::BinaryZ
            ? (7 - level) | (presentation.blink ? 8 : 0) : 4 * (level - 1);
        selectAuxiliary(code);
    }

    bool supportsPresentation(const Ghp135xpresentation &value) const
    {
        const Gint mask = value.displayMask;
        if (options.intensity == gks::Hp1351aIntensity::BinaryZ)
        {
            return value.blink ? mask == 1 && (options.blinkOutputs & 1) != 0
                : mask == 1 || mask == 15;
        }
        if (options.color == gks::Hp135xColorMode::Auxiliary
            || options.intensity == gks::Hp1351aIntensity::AuxiliarySpeed)
        {
            return !value.blink && mask == 15;
        }
        if (value.blink)
        {
            return mask != 0 && (mask & ~options.blinkOutputs) == 0;
        }
        // WX 8-15 activates enabled blink switches and blanks output 4.
        return (mask & 8) != 0 || (mask & options.blinkOutputs) == 0;
    }

    void selectRouting()
    {
        const Gint mask = presentation.displayMask;
        selectAuxiliary(mask == 15 ? std::nullopt : std::optional<Gint>{15 ^ mask});
    }

    void selectAuxiliary(std::optional<Gint> code)
    {
        if (queued.auxiliary != code)
        {
            pending += code ? addressedCommand("WX", *code) : "SX:";
            queued.auxiliary = code;
        }
    }

    void selectBeam(bool enabled)
    {
        if (queued.beam != enabled)
        {
            pending += enabled ? "PE1,:" : "PE0,:";
            queued.beam = enabled;
        }
    }

    void clearPending()
    {
        pending.clear();
        drawCommandEnd = 0;
    }

    void appendEndpoint(const Gipoint &point)
    {
        pending += std::to_string(point.x);
        pending += ',';
        pending += std::to_string(point.y);
        pending += ';';
        queued.position = point;
    }

    void moveBeam(const Gipoint &point)
    {
        selectBeam(false);
        pending += "PA";
        appendEndpoint(point);
        pending += ':';
    }

    // The manual expresses refresh in microseconds. Use half-microsecond ticks.
    std::size_t endpointTicks(std::optional<Gipoint> start, Gipoint finish, bool blank) const
    {
        const bool fasterBlank = blank && model == GWSTYPE_HP1351A;
        if (!start)
        {
            return fasterBlank ? 12 : 96;
        }
        const double span = std::max(std::abs(start->x - finish.x), std::abs(start->y - finish.y))
            / static_cast<double>(raster.x - 1);
        std::size_t ticks = 3;
        for (double threshold = 1.0 / 32; span >= threshold && ticks < 96; threshold *= 2)
        {
            ticks *= 2;
        }
        return fasterBlank ? std::min<std::size_t>(ticks, 12) : ticks;
    }

    std::size_t openWords(std::size_t highest) const
    {
        if (model != GWSTYPE_HP1351A)
        {
            return 2048;
        }
        constexpr std::size_t first = 2560;
        constexpr std::size_t page = 512;
        return highest <= first ? first : first + (highest - first + page - 1) / page * page;
    }

    bool reserveWords(std::size_t count, std::size_t refreshTicks)
    {
        if (overflow || count > memoryWords - queued.words)
        {
            overflow = true;
            return false;
        }
        const std::size_t words = queued.words + count;
        const std::size_t highest = std::max(queued.highestWord, words);
        const std::size_t ticks = queued.refreshTicks + refreshTicks;
        if (options.refreshLimitUs != 0 && ticks + (openWords(highest) - words) * 3
                > static_cast<std::uint64_t>(options.refreshLimitUs) * 2)
        {
            overflow = true;
            return false;
        }
        queued.words = words;
        queued.highestWord = highest;
        queued.refreshTicks = ticks;
        return true;
    }

    void encodePath(const std::vector<Gpoint> &points, Gint level)
    {
        const std::optional<Gipoint> previous = queued.position;
        selectIntensity(level);
        const Gipoint start = nearestEndpoint(points.front());
        const bool move = !queued.position || queued.position->x != start.x
            || queued.position->y != start.y;
        std::size_t ticks = 0;
        if (options.refreshLimitUs != 0)
        {
            ticks = move ? endpointTicks(previous, start, true) : 0;
            const bool slower = options.intensity == gks::Hp1351aIntensity::FileSpeed
                || options.intensity == gks::Hp1351aIntensity::AuxiliarySpeed;
            for (std::size_t i = 1; i < points.size(); ++i)
            {
                ticks += endpointTicks(nearestEndpoint(points[i - 1]), nearestEndpoint(points[i]), false)
                    * (slower ? (1u << (level - 1)) : 1u);
            }
        }
        if (!reserveWords(points.size() - (move ? 0 : 1), ticks))
        {
            return;
        }
        if (move)
        {
            moveBeam(start);
        }
        selectBeam(true);
        if (drawCommandEnd && pending.size() == drawCommandEnd)
        {
            // With no intervening command, retain the preceding PA list.
            // The semicolons still write one display word per endpoint.
            pending.pop_back();
        }
        else
        {
            pending += "PA";
        }
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendEndpoint(nearestEndpoint(points[i]));
        }
        pending += ':';
        drawCommandEnd = pending.size();
    }

    void encodeText(const Gipoint &origin, Gint size, std::string_view text, Gint level)
    {
        const std::optional<Gipoint> previous = queued.position;
        selectIntensity(level);
        const bool move = options.refreshLimitUs == 0 || !queued.position
            || queued.position->x != origin.x || queued.position->y != origin.y;
        const bool slower = options.intensity == gks::Hp1351aIntensity::FileSpeed
            || options.intensity == gks::Hp1351aIntensity::AuxiliarySpeed;
        const std::size_t ticks = (move ? endpointTicks(previous, origin, true) : 0)
            + text.size() * 30 * (slower ? (1u << (level - 1)) : 1u);
        if (!reserveWords(text.size() + (move ? 1 : 0), ticks))
        {
            return;
        }
        if (move)
        {
            moveBeam(origin);
        }
        selectBeam(true);
        if (queued.characterSize != size)
        {
            pending.append("CS").append(std::to_string(size)).append(",:");
            queued.characterSize = size;
        }
        pending.append("TX").append(text).append("\x03:");
        queued.position.reset();
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    gks::Hp1350aSerialSink *serial;
    gks::Hp1351aSerialSink *serial52105;
    Gwstype model;
    gks::Hp1351aOptions options;
    Ghp135xpresentation presentation{15, 0};
    Gipoint raster;
    Glimit bounds;
    // Sequential writes enable the 1351A's optional refresh pages as needed.
    const std::size_t memoryWords;
    std::string pending;
    std::size_t drawCommandEnd = 0;
    std::string displayedCommands;
    DisplayState committed;
    DisplayState queued;
    std::optional<std::size_t> fileStart;
    std::size_t fileStartRefresh = 0;
    std::optional<Gint> residentId;
    bool residentBlanked = false;
    std::array<Gint, 8> levels{};
    bool overflow = false;
    bool replacing = false;
    bool deviceStateLost = false;
    bool pictureBlanked = false;
    bool committedPictureBlanked = false;
};

bool parseRefreshLimit(std::string_view option, gks::Hp1351aOptions &options)
{
    option.remove_prefix(std::string_view("refresh-us=").size());
    const char *end = option.data() + option.size();
    const std::from_chars_result result = std::from_chars(option.data(), end, options.refreshLimitUs);
    return result.ec == std::errc{} && result.ptr == end && options.refreshLimitUs != 0;
}

bool parseBlinkOutputs(std::string_view option, gks::Hp1351aOptions &options)
{
    if (option.size() != 7 || option.back() < '0' || option.back() > '7')
    {
        return false;
    }
    options.blinkOutputs = option.back() - '0';
    return true;
}

std::unique_ptr<gks::Workstation> openDisplay(std::unique_ptr<gks::TerminalByteSink> sink,
    Gwstype model, gks::Hp1351aOptions options = {})
{
    if (!sink)
    {
        return nullptr;
    }
    std::unique_ptr<HpVectorDisplay> display = std::make_unique<HpVectorDisplay>(std::move(sink), model, options);
    return display->open() ? std::move(display) : nullptr;
}
}

bool gks::patchHp135xResidentImage(Workstation &display, Gint id,
    const std::function<void(Workstation &)> &draw)
{
    HpVectorDisplay *hp = dynamic_cast<HpVectorDisplay *>(&display);
    return hp && hp->patchResidentImage(id, draw);
}

Gtxfac gks::hp1351aTextFacilities()
{
    const Gtxfac standard = terminalTextFacilities();
    static std::vector<Gtxfp> fonts = [&standard]
    {
        std::vector<Gtxfp> available(standard.fp_list, standard.fp_list + standard.fps);
        available.push_back({GTX_HP1351A_MODIFIED_ASCII, GP_STRING});
        return available;
    }();
    Gtxfac facilities = standard;
    facilities.fp_list = fonts.data();
    facilities.fps = static_cast<Gint>(fonts.size());
    return facilities;
}

Gcobundl gks::realizeHp1350aColor(const Gcobundl &color)
{
    const Gfloat level = color.red + color.green + color.blue >= 1.5f ? 1.0f : 0.0f;
    return {level, level, level};
}

std::optional<Ghp135xpresentation> gks::hp135xPresentation(const Workstation &display)
{
    const HpVectorDisplay *hp = dynamic_cast<const HpVectorDisplay *>(&display);
    return hp ? std::optional<Ghp135xpresentation>{hp->currentPresentation()} : std::nullopt;
}

GError gks::setHp135xPicture(Workstation &display, const Ghp135xpicture &request)
{
    HpVectorDisplay *hp = dynamic_cast<HpVectorDisplay *>(&display);
    return hp ? hp->setPicture(request) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::setHp135xPresentation(Workstation &display, const Ghp135xpresentation &presentation)
{
    HpVectorDisplay *hp = dynamic_cast<HpVectorDisplay *>(&display);
    return hp ? hp->setPresentation(presentation) : GERROR_ESCAPE_NOT_SUPPORTED;
}

Gcobundl gks::realizeHp135xOpenColor(const Workstation &display, Gint index, const Gcobundl &color)
{
    const HpVectorDisplay *const hp = dynamic_cast<const HpVectorDisplay *>(&display);
    return hp ? hp->realizedColor(index, color) : realizeHp1350aColor(color);
}

std::unique_ptr<gks::Workstation> gks::openHp1350a(const Gconn *connection)
{
    std::string_view address = connection ? connection : "";
    Hp1351aOptions options;
    for (std::size_t delimiter = address.find(':'); delimiter != std::string_view::npos;
         delimiter = address.find(':'))
    {
        const std::string_view option = address.substr(0, delimiter);
        if (option == "line-sync")
        {
            options.lineSync = true;
        }
        else if (option == "color=1338a-file")
        {
            options.color = Hp135xColorMode::File;
        }
        else if (option.substr(0, 11) == "refresh-us=")
        {
            if (!parseRefreshLimit(option, options))
            {
                return nullptr;
            }
        }
        else if (option.substr(0, 6) == "blink=")
        {
            if (!parseBlinkOutputs(option, options))
            {
                return nullptr;
            }
        }
        else
        {
            break;
        }
        address.remove_prefix(delimiter + 1);
    }
    constexpr std::string_view serialPrefix = "serial:";
    if (address.substr(0, serialPrefix.size()) == serialPrefix)
    {
        const std::string_view port = address.substr(serialPrefix.size());
        return port.empty() ? nullptr : openHp1350aWithSink(openHp1350aSerialPort(port), options);
    }
    return isPlotterCapturePath(address)
        ? openHp1350aWithSink(openTerminalByteStream(address.data()), options) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openHp1350aWithSink(
    std::unique_ptr<TerminalByteSink> sink, Hp1351aOptions options)
{
    return openDisplay(std::move(sink), GWSTYPE_HP1350A, options);
}

std::unique_ptr<gks::Workstation> gks::openHp1351a(const Gconn *connection)
{
    std::string_view address = connection ? connection : "";
    Hp1351aOptions options;
    for (std::size_t delimiter = address.find(':'); delimiter != std::string_view::npos;
         delimiter = address.find(':'))
    {
        const std::string_view option = address.substr(0, delimiter);
        if (option.substr(0, 4) == "rom=")
        {
            if (option == "rom=standard")
            {
                options.rom = Hp1351aRom::Standard;
            }
            else
            {
                options.rom = option == "rom=ascii" ? Hp1351aRom::AlternateAscii : Hp1351aRom::Unknown;
            }
        }
        else if (option.substr(0, 11) == "refresh-us=")
        {
            if (!parseRefreshLimit(option, options))
            {
                return nullptr;
            }
        }
        else if (option.substr(0, 6) == "blink=")
        {
            if (!parseBlinkOutputs(option, options))
            {
                return nullptr;
            }
        }
        else if (option == "color=1338a-file")
        {
            options.color = Hp135xColorMode::File;
        }
        else if (option == "color=1338a-aux")
        {
            options.color = Hp135xColorMode::Auxiliary;
        }
        else if (option == "intensity=binary-z")
        {
            options.intensity = Hp1351aIntensity::BinaryZ;
        }
        else if (option == "intensity=aux-speed")
        {
            options.intensity = Hp1351aIntensity::AuxiliarySpeed;
        }
        else if (option == "intensity=file-speed")
        {
            options.intensity = Hp1351aIntensity::FileSpeed;
        }
        else
        {
            break;
        }
        address.remove_prefix(delimiter + 1);
    }
    if (options.color != Hp135xColorMode::Monochrome && options.intensity != Hp1351aIntensity::Monochrome)
    {
        return nullptr;
    }
    if (options.blinkOutputs && (options.color == Hp135xColorMode::Auxiliary
            || options.intensity == Hp1351aIntensity::AuxiliarySpeed
            || (options.intensity == Hp1351aIntensity::BinaryZ && options.blinkOutputs != 1)))
    {
        return nullptr;
    }
    constexpr std::string_view serialPrefix = "serial:";
    if (address.substr(0, serialPrefix.size()) == serialPrefix)
    {
        const std::string_view port = address.substr(serialPrefix.size());
        return port.empty() ? nullptr : openHp1351aWithSink(openHp1351aSerialPort(port), options);
    }
    return isPlotterCapturePath(address)
        ? openHp1351aWithSink(openTerminalByteStream(address.data()), options) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openHp1351aWithSink(
    std::unique_ptr<TerminalByteSink> sink, Hp1351aOptions options)
{
    return openDisplay(std::move(sink), GWSTYPE_HP1351A, options);
}
