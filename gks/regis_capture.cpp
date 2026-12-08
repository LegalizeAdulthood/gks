#include <gks/regis_capture.h>

#include <gks/character_terminal.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

namespace
{
class HardcopyStream
{
public:
    HardcopyStream(gks::TerminalByteSink &sink, std::string &queuedInput, std::size_t limit)
        : sink(sink), queuedInput(queuedInput), remaining(limit) {}

    std::optional<std::string> frame()
    {
        std::string prefix;
        while (const std::optional<char> byte = next())
        {
            if (*byte == '\x18' || *byte == '\x1a' || *byte == '\x03')
            {
                return std::nullopt;
            }
            if (*byte == '\x1b' || *byte == '\x90')
            {
                const std::optional<char> code = *byte == '\x90' ? std::optional<char>{'P'} : next();
                if (code == 'P')
                {
                    appendInput(prefix);
                    return readFrame();
                }
                if (!code)
                {
                    break;
                }
                if (*code != '\\' && *code != 'K')
                {
                    prefix += *byte;
                    prefix += *code;
                }
                continue;
            }
            if (*byte != '\f' && *byte != '\x9c')
            {
                prefix += *byte;
            }
            if (prefix.size() >= 4096)
            {
                return std::nullopt;
            }
        }
        appendInput(prefix);
        return std::nullopt;
    }

    void preserveTail()
    {
        std::string_view tail(bytes.data() + position, available - position);
        if (tail.substr(0, 2) == "\x1bK")
        {
            tail.remove_prefix(2);
        }
        while (!tail.empty() && (tail.front() == '\r' || tail.front() == '\n' || tail.front() == '\f'))
        {
            tail.remove_prefix(1);
        }
        appendInput(tail);
    }

private:
    void appendInput(std::string_view input)
    {
        // A DECwriter descriptor can start with a carriage return and margin.
        constexpr std::string_view margin = "\r    ";
        // VT300 announces its printer size units just before the first DCS.
        constexpr std::string_view sizeUnit = "\x1b[2 I";
        for (std::size_t index = 0; index < input.size() && queuedInput.size() < 4096;)
        {
            const std::string_view rest = input.substr(index);
            if (rest.substr(0, margin.size()) == margin)
            {
                index += margin.size();
            }
            else if (rest.substr(0, sizeUnit.size()) == sizeUnit)
            {
                index += sizeUnit.size();
            }
            else if (rest.front() == '\n' && rest.substr(1, sizeUnit.size()) == sizeUnit)
            {
                index += 1 + sizeUnit.size();
            }
            else
            {
                queuedInput += input[index++];
            }
        }
    }

    std::optional<char> next()
    {
        if (!remaining)
        {
            return std::nullopt;
        }
        for (int idle = 0; position == available; ++idle)
        {
            if (idle == 20)
            {
                return std::nullopt;
            }
            const gks::TerminalReadResult result = sink.readSome(bytes.data(), bytes.size());
            if (result.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (result.status != gks::TerminalReadStatus::Data
                || result.count == 0 || result.count > bytes.size())
            {
                return std::nullopt;
            }
            position = 0;
            available = result.count;
        }
        --remaining;
        return bytes[position++];
    }

    std::optional<std::string> readFrame()
    {
        std::optional<char> header = next();
        for (int count = 0; header && (*header == ';' || (*header >= '0' && *header <= '9')); ++count)
        {
            if (count == 32)
            {
                return std::nullopt;
            }
            header = next();
        }
        if (header != 'q')
        {
            return std::nullopt;
        }
        std::string payload;
        while (const std::optional<char> byte = next())
        {
            if (*byte == '\x9c' || (*byte == '\x1b' && next() == '\\'))
            {
                return payload;
            }
            if (*byte == '\x1b' || *byte == '\x18' || *byte == '\x1a' || *byte == '\x03')
            {
                return std::nullopt;
            }
            payload += *byte;
        }
        return std::nullopt;
    }

    gks::TerminalByteSink &sink;
    std::string &queuedInput;
    std::size_t remaining;
    std::array<char, 512> bytes{};
    std::size_t position = 0;
    std::size_t available = 0;
};

bool takeNumber(std::string_view &text, Gint &number)
{
    if (text.empty() || text.front() < '0' || text.front() > '9')
    {
        return false;
    }
    const std::from_chars_result result = std::from_chars(text.data(), text.data() + text.size(), number);
    if (result.ec != std::errc{})
    {
        return false;
    }
    text.remove_prefix(result.ptr - text.data());
    return true;
}

template<std::size_t N>
bool takeParameters(std::string_view &text, std::array<Gint, N> &values)
{
    for (Gint &value : values)
    {
        if (text.empty() || text.front() != ';')
        {
            return false;
        }
        text.remove_prefix(1);
        if (!takeNumber(text, value))
        {
            return false;
        }
    }
    return true;
}

class SixelRaster
{
public:
    explicit SixelRaster(const Gpixelread &request)
        : size(request.dimensions), rgb(request.format == GPIXEL_RGB),
          stride(size.x + defaultPrintMargin),
          pixels(static_cast<std::size_t>(stride) * size.y)
    {
        palette.fill(-1);
    }

    bool complete() const { return rows >= size.y; }

    bool decode(std::string_view text)
    {
        while (!text.empty())
        {
            char code = text.front();
            text.remove_prefix(1);
            Gint repeat = 1;
            switch (code)
            {
            case '"':
                if (!rasterAttributes(text))
                {
                    return false;
                }
                continue;
            case '#':
                if (!selectColor(text))
                {
                    return false;
                }
                continue;
            case '$':
                left = 0;
                continue;
            case '-':
                if (!finishBand())
                {
                    return false;
                }
                continue;
            case '\r':
            case '\n':
            case ' ':
                continue;
            case '!':
                if (!takeNumber(text, repeat) || text.empty() || repeat == 0)
                {
                    return false;
                }
                code = text.front();
                text.remove_prefix(1);
                break;
            default:
                break;
            }
            if (!writeSixels(code, repeat))
            {
                return false;
            }
        }
        return !bandWidth || finishBand();
    }

    bool hasRasterAttributes() const { return attributes; }

    std::vector<Gint> takePixels()
    {
        const Gint margin = encodedWidth - size.x;
        for (Gint row = margin == 0 ? 1 : 0; row < size.y; ++row)
        {
            std::copy_n(pixels.begin() + row * stride + margin, size.x,
                pixels.begin() + row * size.x);
        }
        pixels.resize(static_cast<std::size_t>(size.x) * size.y);
        return std::move(pixels);
    }

private:
    bool rasterAttributes(std::string_view &text)
    {
        Gint aspect = 0;
        std::array<Gint, 3> parameters{};
        attributes = takeNumber(text, aspect) && takeParameters(text, parameters)
            && aspect == parameters[0] && aspect > 0
            && validWidth(parameters[1]) && parameters[2] == size.y;
        return attributes;
    }

    bool selectColor(std::string_view &text)
    {
        if (!takeNumber(text, color) || color >= static_cast<Gint>(palette.size()))
        {
            return false;
        }
        if (text.empty() || text.front() != ';')
        {
            return true;
        }
        std::array<Gint, 4> values{};
        if (!takeParameters(text, values) || values[0] != 2
            || std::max({values[1], values[2], values[3]}) > 100)
        {
            return false;
        }
        const auto channel = [](Gint percentage) { return (percentage * 255 + 50) / 100; };
        palette[color] = (channel(values[1]) << 16) | (channel(values[2]) << 8) | channel(values[3]);
        return true;
    }

    bool writeSixels(char code, Gint count)
    {
        if (code < '?' || code > '~' || complete() || count > stride - left)
        {
            return false;
        }
        const Gint mask = code - '?';
        const Gint value = rgb ? palette[color] : 1;
        if (mask && value < 0)
        {
            return false;
        }
        for (Gint bit = 0; bit < 6 && rows + bit < size.y; ++bit)
        {
            if (mask & (1 << bit))
            {
                std::fill_n(pixels.begin() + (rows + bit) * stride + left, count, value);
            }
        }
        left += count;
        bandWidth = std::max(bandWidth, left);
        return true;
    }

    bool validWidth(Gint width) const { return width == size.x || width == stride; }

    bool finishBand()
    {
        if (complete() || !validWidth(bandWidth) || (encodedWidth && bandWidth != encodedWidth))
        {
            return false;
        }
        encodedWidth = bandWidth;
        rows += 6;
        left = bandWidth = 0;
        return true;
    }

    // The standard DEC printer offset can be encoded as blank columns.
    static constexpr Gint defaultPrintMargin = 50;
    const Gipoint size;
    const bool rgb;
    const Gint stride;
    std::vector<Gint> pixels;
    std::array<Gint, 256> palette;
    Gint color = 0;
    Gint rows = 0;
    Gint left = 0;
    Gint bandWidth = 0;
    Gint encodedWidth = 0;
    bool attributes = false;
};
}

std::optional<std::vector<Gint>> gks::readRegisHardcopy(TerminalByteSink &sink,
    const Gpixelread &request, RegisHardcopyEncoding encoding, std::string &queuedInput)
{
    // Bound encoded graphics, even if the port keeps delivering data after a bad reply.
    const std::size_t limit = 8192 + static_cast<std::size_t>(request.dimensions.x)
        * (request.dimensions.y + 6) * 32;
    HardcopyStream stream(sink, queuedInput, limit);
    SixelRaster raster(request);
    do
    {
        const std::optional<std::string> payload = stream.frame();
        if (!payload || !raster.decode(*payload))
        {
            return std::nullopt;
        }
    } while (encoding == RegisHardcopyEncoding::Decwriter && !raster.complete());

    stream.preserveTail();
    if (!raster.complete() || (encoding == RegisHardcopyEncoding::SixelLevel2
            && !raster.hasRasterAttributes()))
    {
        return std::nullopt;
    }
    return raster.takePixels();
}
