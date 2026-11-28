#include <gks/character_terminal.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/tek4014.h>
#include <gks/tek_gin.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr char graphMode = '\x1d';
constexpr char pointPlotMode = '\x1c';
constexpr char alphaMode = '\x1f';
constexpr char solidVectors = '`';
constexpr char transientSolidVectors = 'p';

char vectorStyle(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DOTTED: return 'a';
    case GLN_DASHDOT: return 'b';
    case GLN_DASHED: return 'c';
    case GLN_LONG_DASHED: return 'd';
    default: return solidVectors;
    }
}

enum class TekStorageModel { tek4010, tek4014, enhanced4014, whizzard4014, enhancedWhizzard4014 };

class TekStorageProtocol : public gks::TerminalProtocol
{
public:
    TekStorageProtocol(TekStorageModel model, gks::TekGinTerminator terminator)
        : gin(terminator), model(model) {}

    void open(std::string &output) override
    {
        output.push_back(alphaMode);
        resetEnhancedVectorMode(output);
    }

    void outputCompleted(bool written) override { vectorMode.outputCompleted(written); }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return supportsRequests(); }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (!gks::usesGraphicsCursor(prompt.function) && prompt.function != GFN_REQUEST_VALUATOR)
        {
            output.push_back(alphaMode);
        }
        const Gfloat scale = isEnhanced() ? 4.0f : 1.0f;
        gin.begin(prompt.function, {scale, scale}, output);
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        return gin.decode(bytes, output);
    }

    void endInput(std::string &output) override
    {
        output.push_back(alphaMode);
        vectorMode = {};
    }

    void resynchronize(std::string &output) override
    {
        // Allow for an interrupted escape sequence before selecting alpha mode.
        output.append(2, alphaMode);
        if (hasNativeLineStyles() || usedWriteThrough)
        {
            appendVectorMode(solidVectors, output);
        }
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        // A 4010 and the Whizzard emulation lack write-through.
        if (colorIndex == 0 && !hasWriteThrough())
        {
            return;
        }
        if (hasNativeLineStyles())
        {
            if (vectorMode.current() != transientSolidVectors)
            {
                selectVectorMode(vectorStyle(lineType), output);
            }
            appendGraph(devicePoints, output);
            return;
        }
        gks::forEachDashedPolyline(devicePoints, lineType,
            [&](const std::vector<Gpoint> &run) { appendGraph(run, output); });
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT || colorIndex != 1)
        {
            return false;
        }

        if (isEnhanced())
        {
            if (hasNativeLineStyles())
            {
                selectVectorMode(solidVectors, output);
            }
            output.push_back(pointPlotMode);
            appendAddress(deviceCenter, output);
            output.push_back(alphaMode);
        }
        else
        {
            // The first address moves the dark beam. The second writes the dot.
            beginGraph(deviceCenter, output);
            appendAddress(deviceCenter, output);
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }

        const Gipoint raster = rasterSize();
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(
            transform, clip, scale, raster.x, raster.y);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        const int bottomRow = raster.y - 1;
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const Gint color = array.colorAt(column, row);
                // The 4010 has no write-through beam mode.
                if (color == 0 && !hasWriteThrough())
                {
                    continue;
                }
                const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                    array.cellRectangle(column, row), transform, scale, bottomRow, bounds);
                if (cell)
                {
                    if (hasNativeLineStyles() && color != 0)
                    {
                        selectVectorMode(solidVectors, output);
                    }
                    beginVectors(color, output);
                    appendCellSpans(*cell, bottomRow, output);
                    endVectors(color, output);
                }
            }
        }
    }

    Gint realizeFillColor(Gint colorIndex) const override { return colorIndex <= 1 ? colorIndex : 1; }

    bool supportsVectorFill() const override { return true; }

    bool supportsStrokeText() const override { return true; }

    void beginVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0 && hasWriteThrough())
        {
            selectVectorMode(transientSolidVectors, output);
            usedWriteThrough = true;
        }
    }

    void endVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0 && hasWriteThrough())
        {
            selectVectorMode(solidVectors, output);
        }
    }

    void clear(std::string &output) override
    {
        output.append("\x1b\x0c");
        resetEnhancedVectorMode(output);
    }

    void close(std::string &output) override
    {
        output.push_back(alphaMode);
    }

private:
    bool isEnhanced() const
    {
        return model == TekStorageModel::enhanced4014 || model == TekStorageModel::enhancedWhizzard4014;
    }


    bool hasNativeLineStyles() const { return model == TekStorageModel::enhanced4014; }

    bool hasWriteThrough() const
    {
        return model == TekStorageModel::tek4014 || model == TekStorageModel::enhanced4014;
    }

    void resetEnhancedVectorMode(std::string &output)
    {
        if (hasNativeLineStyles())
        {
            appendVectorMode(solidVectors, output);
        }
    }

    void selectVectorMode(char mode, std::string &output)
    {
        if (vectorMode.current() != mode)
        {
            appendVectorMode(mode, output);
        }
    }

    void appendVectorMode(char mode, std::string &output)
    {
        output.push_back('\x1b');
        output.push_back(mode);
        vectorMode.select(mode);
    }

    Gipoint rasterSize() const
    {
        if (isEnhanced())
        {
            return {gks::tek4014EnhancedWidth, gks::tek4014EnhancedHeight};
        }
        if (model == TekStorageModel::tek4010)
        {
            return {gks::tek4010Width, gks::tek4010Height};
        }
        return {gks::tek4014Width, gks::tek4014Height};
    }

    void appendAddress(const Gpoint &point, std::string &output) const
    {
        const bool enhanced = isEnhanced();
        const Gipoint raster = rasterSize();
        const int x = static_cast<int>(std::lround(
            std::clamp(point.x, 0.0f, static_cast<Gfloat>(raster.x - 1))));
        const int y = static_cast<int>(std::lround(
            std::clamp(point.y, 0.0f, static_cast<Gfloat>(raster.y - 1))));

        const int coarseX = enhanced ? x >> 2 : x;
        const int coarseY = enhanced ? y >> 2 : y;
        output.push_back(static_cast<char>(0x20 | (coarseY >> 5)));
        if (enhanced)
        {
            // Extra precedes Low Y and holds the two least significant bits of each axis.
            output.push_back(static_cast<char>(0x60 | ((y & 3) << 2) | (x & 3)));
        }
        output.push_back(static_cast<char>(0x60 | (coarseY & 0x1f)));
        output.push_back(static_cast<char>(0x20 | (coarseX >> 5)));
        output.push_back(static_cast<char>(0x40 | (coarseX & 0x1f)));
    }

    void appendCellSpans(const gks::CellPixelRect &cell, int bottomRow,
        std::string &output) const
    {
        for (int row = cell.top; row < cell.bottom; ++row)
        {
            const Gfloat y = static_cast<Gfloat>(bottomRow - row);
            beginGraph({static_cast<Gfloat>(cell.left), y}, output);
            appendAddress({static_cast<Gfloat>(cell.right - 1), y}, output);
        }
    }

    void beginGraph(const Gpoint &point, std::string &output) const
    {
        // The first address after GS moves the beam with the beam dark.
        output.push_back(graphMode);
        appendAddress(point, output);
    }

    void appendGraph(const std::vector<Gpoint> &points, std::string &output) const
    {
        beginGraph(points.front(), output);
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendAddress(points[i], output);
        }
    }

    gks::TekGin gin;
    TekStorageModel model;
    gks::TerminalAttribute<char> vectorMode;
    bool usedWriteThrough = false;
};
} // namespace

gks::FillFacilities gks::tek4014FillFacilities()
{
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12};
    return {3, interiors, {12, hatches}, 5};
}

std::unique_ptr<gks::Workstation> gks::openTek4010(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection), GWSTYPE_TEK4010);
}

std::unique_ptr<gks::Workstation> gks::openTek4014(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4014Enhanced(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection), GWSTYPE_TEK4014_ENHANCED);
}

static std::unique_ptr<gks::Workstation> openWhizzardEmulation(const Gconn *connection, Gwstype type)
{
    if (connection && std::string_view(connection).substr(0, 6) == "eotcr:")
    {
        return gks::openTek4014WithSink(gks::openTerminalByteStream(connection + 6), type,
            gks::TekGinTerminator::EotCr);
    }
    if (connection && std::string_view(connection).substr(0, 3) == "cr:")
    {
        return gks::openTek4014WithSink(gks::openTerminalByteStream(connection + 3), type,
            gks::TekGinTerminator::Cr);
    }
    return gks::openTek4014WithSink(gks::openTerminalByteStream(connection), type,
        gks::TekGinTerminator::None);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardTek4014(const Gconn *connection)
{
    return openWhizzardEmulation(connection, GWSTYPE_WHIZZARD1645_TEK4014);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardTek4014Enhanced(const Gconn *connection)
{
    return openWhizzardEmulation(connection, GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED);
}

std::unique_ptr<gks::Workstation> gks::openTek4014WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, Gwstype type, TekGinTerminator terminator)
{
    TekStorageModel model = TekStorageModel::tek4014;
    if (type == GWSTYPE_TEK4010)
    {
        model = TekStorageModel::tek4010;
    }
    else if (type == GWSTYPE_TEK4014_ENHANCED)
    {
        model = TekStorageModel::enhanced4014;
    }
    else if (type == GWSTYPE_WHIZZARD1645_TEK4014)
    {
        model = TekStorageModel::whizzard4014;
    }
    else if (type == GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED)
    {
        model = TekStorageModel::enhancedWhizzard4014;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<TekStorageProtocol>(model, terminator));
}
