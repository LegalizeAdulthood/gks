#pragma once

#include <gks/gks.h>

#include <chrono>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace example
{
inline constexpr Gint display = 1;

inline void check(Gint error)
{
    if (error != 0)
    {
        throw std::runtime_error("GKS error " + std::to_string(error));
    }
}

struct Output
{
#if defined(GKS_WIN32)
    Gwstype type = GWSTYPE_WIN32;
#elif defined(GKS_X11)
    Gwstype type = GWSTYPE_X11;
#elif defined(GKS_OPENGL)
    Gwstype type = GWSTYPE_OPENGL;
#elif defined(GKS_DIRECT2D)
    Gwstype type = GWSTYPE_DIRECT2D;
#else
    Gwstype type = 0;
#endif
    const char *connection = nullptr;

    bool interactive() const { return type != GWSTYPE_SVG; }
};

inline std::pair<Output, std::vector<std::string_view>> arguments(int argc, char **argv)
{
    Output output;
    std::vector<std::string_view> positional;
    for (int index = 1; index < argc; ++index)
    {
        const std::string_view argument = argv[index];
        if (argument == "--svg" && index + 1 < argc)
        {
            output = {GWSTYPE_SVG, argv[++index]};
        }
        else if (argument == "--win32")
        {
            output = {GWSTYPE_WIN32, nullptr};
        }
        else if (argument == "--x11")
        {
            output = {GWSTYPE_X11, nullptr};
        }
        else if (argument == "--opengl")
        {
            output = {GWSTYPE_OPENGL, nullptr};
        }
        else if (argument == "--direct2d")
        {
            output = {GWSTYPE_DIRECT2D, nullptr};
        }
        else if (!argument.empty() && argument.front() != '-')
        {
            positional.push_back(argument);
        }
        else
        {
            throw std::runtime_error("Unknown or incomplete option " + std::string(argument));
        }
    }
    if (!output.type)
    {
        throw std::runtime_error("No window workstation enabled. Use --svg output.svg.");
    }
    return {output, positional};
}

inline std::optional<Gpoint> click()
{
    Gqloc result{};
    check(greqloc(display, 1, &result));
    return result.status == GOK ? std::optional<Gpoint>(result.loc.position) : std::nullopt;
}

inline void frame(std::chrono::milliseconds pause)
{
    check(gupdatews(display, GPERFORM));
    std::this_thread::sleep_for(pause);
}

inline void clear()
{
    check(gclearws(display, GALWAYS));
}

inline void ink(Gint index, Gcobundl color)
{
    check(gsetcolorrep(display, index, &color));
}

inline void label(Gpoint position, const char *text, Gfloat height, Gint color = 1)
{
    check(gsetcharheight(height));
    check(gsettextcolorind(color));
    check(gtext(&position, text));
}

inline void line(std::initializer_list<Gpoint> points, Gint color = 1)
{
    std::vector<Gpoint> path(points);
    check(gsetlinecolorind(color));
    check(gpolyline(static_cast<Gint>(path.size()), path.data()));
}

inline void shape(std::initializer_list<Gpoint> points, Gint color)
{
    std::vector<Gpoint> path(points);
    check(gsetfillcolorind(color));
    check(gfillarea(static_cast<Gint>(path.size()), path.data()));
}

inline void box(Gfloat left, Gfloat bottom, Gfloat right, Gfloat top, Gint color)
{
    shape({{left, bottom}, {right, bottom}, {right, top}, {left, top}}, color);
}

template <typename Render>
void withOutput(const Output &output, Render render)
{
    check(gopengks(stderr, 0));
    check(gopenws(display, output.connection, output.type));
    check(gactivatews(display));

    Gasfs aspects{GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL,
        GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL,
        GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL, GINDIVIDUAL};
    check(gsetasf(&aspects));
    check(gsetfillstyle(GSOLID));
    render();

    check(gdeactivatews(display));
    check(gclosews(display));
    check(gclosegks());
}

template <typename Start>
int run(int argc, char **argv, const char *usage, Start start)
{
    if (argc == 2 && std::string_view(argv[1]) == "--help")
    {
        std::puts(usage);
        std::puts("Output: --win32 | --x11 | --opengl | --direct2d | --svg path.svg");
        return 0;
    }
    try
    {
        const auto [output, positional] = arguments(argc, argv);
        start(output, positional);
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        gemergencyclosegks();
        return 1;
    }
}

template <typename Render>
int run(int argc, char **argv, Render render)
{
    return run(argc, argv, "Select an output workstation.",
        [&](const Output &output, const std::vector<std::string_view> &positional)
        {
            if (!positional.empty())
            {
                throw std::runtime_error("Unexpected positional argument " + std::string(positional.front()));
            }
            withOutput(output, [&] { render(output); });
        });
}
}
