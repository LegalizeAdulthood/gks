#include <gks/png_workstation.h>

#include <gks/file_output.h>
#include <gks/png_codec.h>
#include <gks/raster_workstation.h>

#include <charconv>
#include <new>
#include <ostream>
#include <utility>

namespace
{
struct PngConnection
{
    std::string_view path;
    Gipoint size = gks::pngDefaultRaster;
};

bool parseDimension(std::string_view text, Gint &value)
{
    const std::from_chars_result result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::optional<PngConnection> pngConnection(const Gconn *connection)
{
    if (!connection || !*connection)
    {
        return std::nullopt;
    }
    PngConnection result{connection};
    constexpr std::string_view prefix = "size=";
    if (result.path.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = result.path.find(':', prefix.size());
        if (separator == std::string_view::npos)
        {
            return std::nullopt;
        }
        const std::string_view size = result.path.substr(prefix.size(), separator - prefix.size());
        const std::size_t middle = size.find('x');
        if (middle == std::string_view::npos || !parseDimension(size.substr(0, middle), result.size.x)
            || !parseDimension(size.substr(middle + 1), result.size.y))
        {
            return std::nullopt;
        }
        result.path.remove_prefix(separator + 1);
    }
    if (result.path.empty() || !gks::RasterPicture::supportsSize(result.size))
    {
        return std::nullopt;
    }
    return result;
}

class PngWorkstation : public gks::RasterWorkstation
{
public:
    PngWorkstation(gks::RasterPicture raster, std::unique_ptr<gks::FileOutput> output,
        gks::FileFrameFactory nextFrame, gks::PngEncoder encoder)
        : RasterWorkstation(std::move(raster)), output(std::move(output)), nextFrame(std::move(nextFrame)),
          encoder(encoder)
    {
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        return !failed && (picture.empty() || commit());
    }

    bool clearForRegeneration() override
    {
        if (failed)
        {
            return false;
        }
        picture.clear();
        return true;
    }

    bool update() override { return !failed; }

    bool close() override
    {
        return !failed && ((!output && picture.empty()) || commit());
    }

private:
    bool commit()
    {
        if (!output && nextFrame)
        {
            try
            {
                output = nextFrame(frame);
            }
            catch (const std::bad_alloc &)
            {
                failed = true;
                return false;
            }
        }
        if (!output)
        {
            failed = true;
            return false;
        }
        const bool written = output->stream() && writePicture();
        const bool closed = output->close();
        output.reset();
        if (!written || !closed)
        {
            failed = true;
            return false;
        }
        ++frame;
        picture.clear();
        return true;
    }

    bool writePicture()
    {
        try
        {
            const Gipoint size = picture.size();
            const std::optional<std::string> encoded =
                encoder(size.x, size.y, false, picture.rgbSamples(palette));
            if (encoded)
            {
                return static_cast<bool>(output->stream().write(encoded->data(), encoded->size()));
            }
        }
        catch (const std::bad_alloc &)
        {
            return false;
        }
        return false;
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::FileFrameFactory nextFrame;
    gks::PngEncoder encoder;
    unsigned frame = 1;
    bool failed = false;
};

std::unique_ptr<gks::Workstation> openPicture(gks::RasterPicture picture,
    std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame, gks::PngEncoder encoder)
{
    if (!output || !output->stream() || !encoder)
    {
        return {};
    }
    return std::make_unique<PngWorkstation>(std::move(picture), std::move(output),
        std::move(nextFrame), encoder);
}
}

std::unique_ptr<gks::Workstation> gks::openPng(const Gconn *connection)
{
    const std::optional<PngConnection> file = pngConnection(connection);
    if (!supportsPng() || !file)
    {
        return {};
    }
    try
    {
        RasterPicture picture(file->size);
        const std::string path(file->path);
        FileFrameFactory nextFrame = numberedFileFrames(path);
        return openPicture(std::move(picture), openBinaryFile(path), std::move(nextFrame), encodePng);
    }
    catch (const std::bad_alloc &)
    {
        return {};
    }
}

std::unique_ptr<gks::Workstation> gks::openPngOutput(Gipoint size, std::unique_ptr<FileOutput> output,
    FileFrameFactory nextFrame, PngEncoder encoder)
{
    if (!RasterPicture::supportsSize(size))
    {
        return {};
    }
    return openPicture(RasterPicture(size), std::move(output), std::move(nextFrame), encoder);
}
