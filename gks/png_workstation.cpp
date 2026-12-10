#include <gks/png_workstation.h>

#include <gks/file_output.h>
#include <gks/png_codec.h>

#ifdef GKS_HAVE_SVG_PNG
#include <gks/png_picture.h>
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

class PngWorkstation : public gks::IndexedRasterWorkstation, public gks::OutlineOutput
{
public:
    PngWorkstation(Gipoint size, std::unique_ptr<gks::FileOutput> output,
        gks::FileFrameFactory nextFrame, gks::PngEncoder encoder)
        : picture(size), output(std::move(output)), nextFrame(std::move(nextFrame)), encoder(encoder)
    {
    }

    std::optional<Gipoint> rasterSize() const override { return picture.size(); }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint color, Gfloat width, const Glimit *clip) override
    {
        picture.stroke(points, transform, lineType, color, width, clip);
    }

    std::size_t drawDotBatch(const Gpoint *centers, std::size_t count, const Gtran &transform,
        const Glimit *clip, Gint color) override
    {
        picture.dots(centers, count, transform, clip, color);
        return count;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        picture.fill(area, transform);
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        picture.cells(array, transform);
    }

    bool fillOutline(const gks::OutlineShape &shape, const Gtran &transform, Gint color,
        const Glimit *clip) override
    {
        picture.outline(shape, transform, color, clip);
        return true;
    }

    bool clear([[maybe_unused]] Gclrflag flag) override { return commit(false); }

    bool clearForRegeneration() override
    {
        if (failed || !picture.good())
        {
            return false;
        }
        picture.clear();
        return true;
    }

    bool update() override { return !failed && picture.good(); }

    bool close() override { return commit(output != nullptr); }

private:
    std::optional<gks::PngFrame> rasterize() const
    {
        try
        {
            return picture.rasterize(palette);
        }
        catch (const std::bad_alloc &)
        {
            return std::nullopt;
        }
    }

    bool commit(bool writeEmpty)
    {
        if (failed)
        {
            return false;
        }
        if (!writeEmpty && picture.empty() && picture.good())
        {
            return true;
        }

        const std::optional<gks::PngFrame> rasterized = rasterize();
        if (rasterized && !rasterized->drawn && !writeEmpty)
        {
            picture.clear();
            return true;
        }
        if (!output && nextFrame && rasterized)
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
        const bool written = rasterized && output->stream() && writePicture(rasterized->samples);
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

    bool writePicture(std::string_view samples)
    {
        try
        {
            const Gipoint size = picture.size();
            const std::optional<std::string> encoded = encoder(size.x, size.y, false, samples);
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

    gks::PngPicture picture;
    std::unique_ptr<gks::FileOutput> output;
    gks::FileFrameFactory nextFrame;
    gks::PngEncoder encoder;
    unsigned frame = 1;
    bool failed = false;
};

std::unique_ptr<gks::Workstation> openPicture(Gipoint size,
    std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame, gks::PngEncoder encoder)
{
    if (!output || !output->stream() || !encoder)
    {
        return {};
    }
    return std::make_unique<PngWorkstation>(size, std::move(output), std::move(nextFrame), encoder);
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
        const std::string path(file->path);
        FileFrameFactory nextFrame = numberedFileFrames(path);
        return openPicture(file->size, openBinaryFile(path), std::move(nextFrame), encodePng);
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
    return openPicture(size, std::move(output), std::move(nextFrame), encoder);
}

#else

std::unique_ptr<gks::Workstation> gks::openPng([[maybe_unused]] const Gconn *connection)
{
    return {};
}

std::unique_ptr<gks::Workstation> gks::openPngOutput([[maybe_unused]] Gipoint size,
    [[maybe_unused]] std::unique_ptr<FileOutput> output, [[maybe_unused]] FileFrameFactory nextFrame,
    [[maybe_unused]] PngEncoder encoder)
{
    return {};
}

#endif
