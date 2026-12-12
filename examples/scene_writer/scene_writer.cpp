#include <ship.h>

#include <cmath>
#include <filesystem>

namespace
{
constexpr Gint fileWorkstation = 2;

constexpr char usage[] =
    "scene_writer <cgm-binary|cgm-text|gksm|svg|pdf|ps|eps|hpgl"
#if defined(GKS_WIN32)
    "|wmf"
#endif
    "> <output-file> [display options]";

struct Format
{
    std::string_view name;
    Gwstype type;
};

constexpr Format formats[]{
    {"cgm-binary", GWSTYPE_CGM_BINARY},
    {"cgm-text", GWSTYPE_CGM_CLEAR_TEXT},
    {"gksm", GWSTYPE_GKSM_OUTPUT},
    {"svg", GWSTYPE_SVG},
    {"pdf", GWSTYPE_PDF},
    {"ps", GWSTYPE_POSTSCRIPT},
    {"eps", GWSTYPE_EPS},
    {"hpgl", GWSTYPE_HPGL},
#if defined(GKS_WIN32)
    {"wmf", GWSTYPE_WMF},
#endif
};

Gwstype outputType(std::string_view name)
{
    for (const Format &format : formats)
    {
        if (format.name == name)
        {
            return format.type;
        }
    }
    throw std::runtime_error("Unknown output format " + std::string(name) + ". See --help.");
}

bool sameFile(const std::filesystem::path &first, const std::filesystem::path &second)
{
    std::error_code error;
    return std::filesystem::weakly_canonical(first) == std::filesystem::weakly_canonical(second) ||
        std::filesystem::equivalent(first, second, error);
}

void setPalette(Gint workstation)
{
    Gcobundl colors[]{
        {0.15f, 0.19f, 0.27f}, {0.25f, 0.50f, 0.50f}, {0.0f, 0.25f, 0.50f},
        {0.75f, 0.375f, 0.25f}, {1.0f, 0.875f, 0.625f}, {0.95f, 0.63f, 0.22f}
    };
    Gint index = 1;
    for (Gcobundl &color : colors)
    {
        example::check(gsetcolorrep(workstation, index++, &color));
    }
}

void drawSun()
{
    constexpr Gint points = 32;
    std::vector<Gpoint> outline;
    outline.reserve(points);
    for (Gint index = 0; index < points; ++index)
    {
        const Gfloat angle = 6.28318530718f * index / points;
        outline.push_back({0.76f + 0.075f * std::cos(angle), 0.69f + 0.075f * std::sin(angle)});
    }
    example::check(gsetfillcolorind(6));
    example::check(gfillarea(points, outline.data()));
}

void drawScene()
{
    example::line({{0.125f, 0.375f}, {0.875f, 0.375f}}, 2);
    drawSun();
    example::ship({0.10f, 0.32f}, 0.0079f, 3, 4, 5);
    example::line({{0.18f, 0.27f}, {0.31f, 0.27f}, {0.34f, 0.28f}, {0.47f, 0.28f}}, 2);
    example::line({{0.60f, 0.22f}, {0.71f, 0.22f}, {0.75f, 0.23f}, {0.85f, 0.23f}}, 2);
    example::label({0.125f, 0.895f}, "Harbor crossing", 0.058f, 1);
}

void writeScene(const example::Output &display, Gwstype type, const std::string &filename)
{
    example::withOutput(display, [&]
    {
        example::check(gopenws(fileWorkstation, filename.c_str(), type));
        example::check(gactivatews(fileWorkstation));
        setPalette(example::display);
        setPalette(fileWorkstation);

        drawScene();

        example::check(gdeactivatews(fileWorkstation));
        example::check(gclosews(fileWorkstation));
        if (display.interactive())
        {
            example::check(gupdatews(example::display, GPERFORM));
            example::click();
        }
    });
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, usage,
        [](const example::Output &display, const std::vector<std::string_view> &positional)
        {
            if (positional.size() != 2)
            {
                throw std::runtime_error("Specify an output format and filename. See --help.");
            }
            const Gwstype type = outputType(positional.front());
            const std::string filename(positional.back());
            if (!display.interactive() && sameFile(filename, display.connection))
            {
                throw std::runtime_error("The display capture and scene must use different files.");
            }
            writeScene(display, type, filename);
        });
}
