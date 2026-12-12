#include <example.h>

#include <array>

namespace
{
constexpr Gint drawingTransform = 1;

void drawFrame()
{
    example::label({0.10f, 0.94f}, "Stroke samples", 0.060f);
    example::line({{0.15f, 0.16f}, {0.85f, 0.16f}, {0.85f, 0.86f},
        {0.15f, 0.86f}, {0.15f, 0.16f}}, 2);
}

void drawMarkers(Gint transform, Gpoint *samples, std::size_t count)
{
    example::check(gselntran(transform));
    example::check(gsetmarkertype(GMK_CIRCLE));
    example::check(gsetmarkercolorind(3));
    example::check(gsetmarkersize(1.8f));
    example::check(gpolymarker(static_cast<Gint>(count), samples));
    example::check(gselntran(0));
}

bool captureStroke(Gwstype workstation)
{
    Gdefstroke setup{};
    example::check(ginqdefstroke(workstation, 1, &setup));
    example::check(ginitstroke(example::display, 1, drawingTransform, nullptr, 0, &setup));
    std::vector<Gpoint> samples(setup.maxPoints);
    Gqstroke stroke{};
    example::check(greqstroke(example::display, 1, samples.data(), samples.size(), &stroke));
    if (stroke.status != GOK)
    {
        return false;
    }
    if (stroke.count)
    {
        drawMarkers(stroke.transform, samples.data(), stroke.count);
    }
    return true;
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.35f, 0.48f, 0.57f});
        example::ink(3, {0.12f, 0.57f, 0.74f});
        Glimit world{0, 100, 0, 100};
        Glimit view{0.15f, 0.85f, 0.16f, 0.86f};
        example::check(gsetwindow(drawingTransform, &world));
        example::check(gsetviewport(drawingTransform, &view));
        example::check(gsetviewportinputpri(drawingTransform, 0, GHIGHER));
        example::check(gsetclip(GCLIP));
        drawFrame();
        if (output.interactive())
        {
            example::label({0.15f, 0.099f}, "Move the pointer and click to sample. Esc closes.",
                0.024f);
            example::check(gupdatews(example::display, GPERFORM));
            while (captureStroke(output.type))
            {
                example::check(gupdatews(example::display, GPERFORM));
            }
        }
        else
        {
            std::array<Gpoint, 9> samples{{{12, 20}, {21, 28}, {31, 45},
                {40, 64}, {50, 77}, {59, 78}, {68, 63}, {76, 44}, {86, 36}}};
            drawMarkers(drawingTransform, samples.data(), samples.size());
        }
    });
}
