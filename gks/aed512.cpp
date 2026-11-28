#include <gks/aed512.h>
#include <gks/aed_wire.h>
#include <gks/character_terminal.h>
#include <gks/raster_cell.h>

#include <algorithm>
#include <cmath>

namespace
{
using Rgb = std::array<unsigned char, 3>;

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
    }

    void resynchronize(std::string &output) override { open(output); }
    void close(std::string &output) override { output.push_back('\r'); }
    void clear(std::string &output) override
    {
        output.push_back('~');
        shadow.clear();
    }
    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}

private:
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
