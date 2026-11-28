#include <gks/aed512.h>
#include <gks/aed_wire.h>
#include <gks/character_terminal.h>
#include <gks/terminal_stroke.h>

#include <algorithm>
#include <cmath>

namespace
{
using Rgb = std::array<unsigned char, 3>;
using Position = std::array<Gint, 2>;

bool appendDelta(std::string &output, Position first, Position last)
{
    const Gint dx = last[0] - first[0];
    const Gint dy = last[1] - first[1];
    if (dx < -128 || dx > 127 || dy < -128 || dy > 127 || (dx == 0 && dy == 0))
    {
        return false;
    }
    gks::aed::appendByte(output, static_cast<unsigned int>(dx));
    gks::aed::appendByte(output, static_cast<unsigned int>(dy));
    return true;
}

Rgb encodeColor(const Gcobundl &color)
{
    const auto convert = [](Gfloat component) {
        return static_cast<unsigned char>(std::lround(std::clamp(component, 0.0f, 1.0f) * 255));
    };
    return {convert(color.red), convert(color.green), convert(color.blue)};
}

class Aed512Protocol : public gks::TerminalProtocol
{
public:
    explicit Aed512Protocol(Gint rasterHeight)
        : height(rasterHeight), shadow(gks::aed512Width, height)
    {
        std::transform(gks::aed512Palette.begin(), gks::aed512Palette.end(), sent.begin(), encodeColor);
        desired = sent;
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index < 0 || index >= static_cast<Gint>(desired.size()))
        {
            return;
        }
        desired[static_cast<std::size_t>(index)] = encodeColor(color);
    }

    void prepareUpdate(std::string &output) override { appendPalette(output); }

    void outputCompleted(bool written) override
    {
        shadow.outputCompleted(written);
        cap.outputCompleted(written);
        graphicsColor.outputCompleted(written);
        lineStyle.outputCompleted(written);
        if (written)
        {
            sent = desired;
            dirty.fill(false);
        }
    }

    void open(std::string &output) override
    {
        output += "\x1bG1888NHS";
        output.append("-\0&E\x01\x01g", 7);
        gks::aed::appendPoint(output, {0, height - 1});
        output.append("[\0L\xffM\xff\xff\xff\xff", 9);
        selectLineStyle({255, 255}, output);
    }

    void resynchronize(std::string &output) override { open(output); }
    void close(std::string &output) override { output.push_back('\r'); }
    void clear(std::string &output) override
    {
        output.push_back('~');
        shadow.clear();
    }
    void polyline(const std::vector<Gpoint> &points, Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        if (points.size() < 2)
        {
            return;
        }
        const Glimit bounds{0, gks::aed512Width - 1.0f, 0, height - 1.0f};
        gks::forEachClippedPolyline(points, bounds, [&](const std::vector<Gpoint> &path) {
            selectColor(color, output);
            if (path.size() == 2 && lineType == GLN_DOTTED)
            {
                selectLineStyle({0xaa, 255}, output);
                drawPath(path, output);
            }
            else if (path.size() == 2 && lineType == GLN_DASHED)
            {
                selectLineStyle({0x0f, 85}, output);
                drawPath(path, output);
            }
            else
            {
                selectLineStyle({255, 255}, output);
                gks::forEachDashedPolyline(path, lineType,
                    [&](const std::vector<Gpoint> &run) { drawPath(run, output); });
            }
        });
    }

    bool drawMarker(const Gpoint &center, Gint type, Gint color, std::string &output) override
    {
        constexpr Gint radius = static_cast<Gint>(gks::nominalMarkerRadius);
        if (type != GMK_DOT && type != GMK_CIRCLE)
        {
            return false;
        }
        const Position position = point(center);
        const Gint margin = type == GMK_CIRCLE ? radius : 0;
        if (position[0] < margin || position[0] >= gks::aed512Width - margin
            || position[1] < margin || position[1] >= height - margin)
        {
            return false;
        }
        move(position, output);
        if (type == GMK_DOT)
        {
            output.push_back('T');
            gks::aed::appendByte(output, static_cast<unsigned int>(color));
            shadow.fill(position[0], position[1], position[0] + 1, position[1] + 1, color);
        }
        else
        {
            selectColor(color, output);
            selectLineStyle({255, 255}, output);
            output.push_back('O');
            gks::aed::appendByte(output, radius);
            shadow.forget(position[0] - radius, position[1] - radius,
                position[0] + radius + 1, position[1] + radius + 1);
        }
        return true;
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip,
            {gks::aed512Width, height}, gks::aed512MaxLineWidth,
            [&](const gks::CellPixelRect &span) {
                const Gfloat y = static_cast<Gfloat>(height - 1 - span.top);
                polyline({{static_cast<Gfloat>(span.left), y},
                    {static_cast<Gfloat>(span.right - 1), y}}, GLN_SOLID, color, output, 1.0f);
            });
    }

private:
    void selectLineStyle(std::array<unsigned int, 2> style, std::string &output)
    {
        if (lineStyle.select(style))
        {
            output.push_back('1');
            gks::aed::appendByte(output, style[0]);
            gks::aed::appendByte(output, style[1]);
        }
    }

    static Position point(const Gpoint &position)
    {
        return {static_cast<Gint>(std::lround(position.x)),
            static_cast<Gint>(std::lround(position.y))};
    }

    void selectColor(Gint color, std::string &output)
    {
        if (graphicsColor.select(color))
        {
            output.push_back('C');
            gks::aed::appendByte(output, static_cast<unsigned int>(color));
        }
    }

    void move(Position position, std::string &output)
    {
        if (cap.select(position))
        {
            output.push_back('Q');
            gks::aed::appendPoint(output, {position[0], position[1]});
        }
    }

    void drawPath(const std::vector<Gpoint> &path, std::string &output)
    {
        const Position start = point(path.front());
        move(start, output);
        std::string relative;
        if (path.size() >= 3)
        {
            Position previous = start;
            for (std::size_t index = 1; index < path.size(); ++index)
            {
                const Position next = point(path[index]);
                if (!appendDelta(relative, previous, next))
                {
                    relative.clear();
                    break;
                }
                previous = next;
            }
        }
        if (relative.empty())
        {
            for (std::size_t index = 1; index < path.size(); ++index)
            {
                const Position next = point(path[index]);
                output.push_back('A');
                gks::aed::appendPoint(output, {next[0], next[1]});
            }
        }
        else
        {
            output.push_back('m');
            output += relative;
            output.append(2, '\0');
        }
        cap.select(point(path.back()));
        shadow.invalidate();
    }

    void appendPalette(std::string &output)
    {
        std::size_t index = 0;
        while (index < desired.size())
        {
            const std::size_t start = index;
            while (index < desired.size() && (dirty[index] || desired[index] != sent[index])
                && index - start < 255)
            {
                dirty[index++] = true;
            }
            if (index == start)
            {
                ++index;
                continue;
            }
            output.push_back('K');
            gks::aed::appendByte(output, static_cast<unsigned int>(start));
            gks::aed::appendByte(output, static_cast<unsigned int>(index - start));
            for (std::size_t entry = start; entry < index; ++entry)
            {
                for (unsigned char component : desired[entry])
                {
                    gks::aed::appendByte(output, component);
                }
            }
        }
    }

    Gint height;
    gks::TerminalRasterShadow shadow;
    gks::TerminalAttribute<Position> cap;
    gks::TerminalAttribute<Gint> graphicsColor;
    gks::TerminalAttribute<std::array<unsigned int, 2>> lineStyle;
    std::array<Rgb, 256> desired{};
    std::array<Rgb, 256> sent{};
    std::array<bool, 256> dirty{};
};

class AedStream : public gks::TerminalByteSink
{
public:
    explicit AedStream(std::unique_ptr<gks::TerminalByteSink> stream) : sink(std::move(stream)) {}

    bool supportsRead() const override { return sink->supportsRead(); }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return sink->readSome(bytes, capacity);
    }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return sink->pollSome(bytes, capacity);
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        // Finish a previously interrupted command before writing a new one.
        while (!remaining.empty())
        {
            const gks::TerminalWriteResult result = sink->writeSome(remaining);
            if (result.count > remaining.size())
            {
                return {0, true};
            }
            remaining.erase(0, result.count);
            if (result.failed || result.count == 0)
            {
                return {0, true};
            }
        }
        const gks::TerminalWriteResult result = sink->writeSome(bytes);
        if (result.count <= bytes.size() && (result.failed || result.count == 0))
        {
            remaining.assign(bytes.substr(result.count));
        }
        return result;
    }

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
    std::string remaining;
};
}

Gcobundl gks::realizeAed512Color(const Gcobundl &color)
{
    const Rgb rgb = encodeColor(color);
    return {rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f};
}

std::unique_ptr<gks::Workstation> gks::openAed512(const Gconn *connection)
{
    constexpr std::string_view prefix = "ccir:";
    const bool ccir = connection && std::string_view(connection).substr(0, prefix.size()) == prefix;
    return openAed512WithSink(openTerminalByteStream(ccir ? connection + prefix.size() : connection),
        ccir ? aed512CcirHeight : aed512NtscHeight);
}

std::unique_ptr<gks::Workstation> gks::openAed512WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gint height)
{
    if (!sink)
    {
        return nullptr;
    }
    return openCharacterTerminal(std::make_unique<AedStream>(std::move(sink)),
        std::make_unique<Aed512Protocol>(height), Gipoint{aed512Width, height});
}
