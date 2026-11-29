#include <gks/file_output.h>

#include <cstdio>
#include <filesystem>
#include <ostream>
#include <streambuf>
#include <string_view>
#include <utility>

namespace
{
class BinaryFileOutput : public gks::FileOutput, private std::streambuf
{
public:
    explicit BinaryFileOutput(const std::string &path, bool exclusive = false)
        : file(std::fopen(path.c_str(), exclusive ? "wbx" : "wb")), output(this)
    {
        if (!file)
        {
            output.setstate(std::ios::failbit);
        }
    }

    ~BinaryFileOutput() override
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

bool consume(std::string_view &path, std::string_view prefix)
{
    if (path.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    path.remove_prefix(prefix.size());
    return true;
}

} // namespace

std::optional<gks::FileConnection> gks::fileConnection(const Gconn *connection)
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

std::unique_ptr<gks::FileOutput> gks::openBinaryFile(const std::string &path, bool exclusive)
{
    return std::make_unique<BinaryFileOutput>(path, exclusive);
}

Gcobundl gks::fileColor(Gcobundl color, bool grayscale)
{
    if (grayscale)
    {
        const Gfloat gray = 0.30f * color.red + 0.59f * color.green + 0.11f * color.blue;
        return {gray, gray, gray};
    }
    return color;
}

gks::FileFrameFactory gks::numberedFileFrames(const std::string &firstPath)
{
    return [path = std::filesystem::path(firstPath)](unsigned number)
    {
        const std::filesystem::path name = path.parent_path()
            / (path.stem().string() + "-" + std::to_string(number) + path.extension().string());
        return openBinaryFile(name.string(), true);
    };
}
