#include <example.h>

#include <array>
#include <filesystem>

namespace
{
constexpr Gint source = 2;

struct Format
{
    std::string_view name;
    Gwstype workstation;
};

constexpr std::array<Format, 5> formats{{
    {"dxf", GWSTYPE_DXF_INPUT},
    {"svg", GWSTYPE_SVG_INPUT},
    {"cgm-binary", GWSTYPE_CGM_BINARY_INPUT},
    {"cgm-text", GWSTYPE_CGM_CLEAR_TEXT_INPUT},
    {"gksm", GWSTYPE_GKSM_INPUT}
}};

Gwstype inputType(std::string_view name)
{
    for (const Format &format : formats)
    {
        if (format.name == name)
        {
            return format.workstation;
        }
    }
    throw std::runtime_error("Unknown input format " + std::string(name));
}

void play(Gwstype type, const std::string &filename)
{
    example::check(gopenws(source, filename.c_str(), type));
    Ggksmit item{};
    std::vector<Gchar> data;
    do
    {
        example::check(ggetgksm(source, &item));
        data.resize(static_cast<std::size_t>(item.length));
        example::check(greadgksm(source, item.length, data.data()));
        example::check(ginterpret(&item, data.data()));
    } while (item.type != 0);
    example::check(gclosews(source));
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv,
        "metafile_viewer <dxf|svg|cgm-binary|cgm-text|gksm> <input-file> [output options]",
        [](const example::Output &output, const std::vector<std::string_view> &positional)
        {
            if (positional.size() != 2)
            {
                throw std::runtime_error("Specify an input format and filename. See --help.");
            }
            const Gwstype type = inputType(positional[0]);
            const std::string filename(positional[1]);
            std::error_code error;
            if (!output.interactive() && std::filesystem::equivalent(filename, output.connection, error))
            {
                throw std::runtime_error("Input and output must be different files.");
            }

            example::withOutput(output, [&]
            {
                play(type, filename);
                if (output.interactive())
                {
                    example::check(gupdatews(example::display, GPERFORM));
                    example::click();
                }
            });
        });
}
