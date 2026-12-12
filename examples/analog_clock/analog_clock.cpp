#include <example.h>

#include <array>
#include <cmath>
#include <ctime>

namespace
{
constexpr Gpoint center{0.5f, 0.51f};
constexpr Gfloat turn = 6.28318530718f;

Gpoint polar(Gfloat fraction, Gfloat radius, Gfloat tangent = 0.0f)
{
    const Gfloat x = std::sin(turn * fraction);
    const Gfloat y = std::cos(turn * fraction);
    return {center.x + radius * x + tangent * y, center.y + radius * y - tangent * x};
}

void dial()
{
    constexpr std::array<const char *, 12> numerals{
        "XII", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X", "XI"
    };
    std::array<Gpoint, 61> rim{};
    for (std::size_t tick = 0; tick < 60; ++tick)
    {
        const Gfloat angle = static_cast<Gfloat>(tick) / 60.0f;
        rim[tick] = polar(angle, 0.43f);
        const bool hourTick = tick % 5 == 0;
        example::line({polar(angle, hourTick ? 0.395f : 0.411f), polar(angle, 0.423f)}, 2);
    }
    rim.back() = rim.front();
    example::check(gsetlinecolorind(2));
    example::check(gpolyline(static_cast<Gint>(rim.size()), rim.data()));
    Gtxalign alignment{GAH_CENTER, GAV_HALF};
    example::check(gsettextalign(&alignment));
    for (std::size_t hour = 0; hour < numerals.size(); ++hour)
    {
        example::label(polar(static_cast<Gfloat>(hour) / 12.0f, 0.35f), numerals[hour], 0.049f);
    }
}

void hand(Gfloat angle, Gfloat length, Gfloat width, Gint sleeve)
{
    example::shape({polar(angle, -0.025f, -width / 2), polar(angle, length - 0.06f, -width / 2),
        polar(angle, length - 0.06f, width / 2), polar(angle, -0.025f, width / 2)}, sleeve);
    const Gfloat palm = length - 0.046f;
    example::shape({polar(angle, palm - 0.022f, -width / 2),
        polar(angle, palm - 0.004f, -width * 0.88f), polar(angle, palm + 0.014f, -width * 0.72f),
        polar(angle, palm + 0.014f, -width * 0.32f), polar(angle, length, -width * 0.27f),
        polar(angle, length + 0.012f, 0), polar(angle, length, width * 0.30f),
        polar(angle, palm + 0.020f, width * 0.33f), polar(angle, palm + 0.016f, width * 0.68f),
        polar(angle, palm - 0.006f, width * 0.71f), polar(angle, palm - 0.022f, width / 2)}, 1);
    example::line({polar(angle, palm - 0.017f, -width / 2),
        polar(angle, palm - 0.017f, width / 2)}, sleeve);
}

void draw(int hour, int minute, int second, const char *instruction)
{
    dial();
    hand((hour % 12 + minute / 60.0f) / 12.0f, 0.19f, 0.052f, 3);
    hand((minute + second / 60.0f) / 60.0f, 0.29f, 0.044f, 4);
    const Gfloat seconds = second / 60.0f;
    example::line({polar(seconds, -0.075f), polar(seconds, 0.36f)}, 3);
    Gpoint pivot = center;
    example::check(gsetmarkertype(GMK_DOT));
    example::check(gsetmarkersize(3.0f));
    example::check(gsetmarkercolorind(1));
    example::check(gpolymarker(1, &pivot));
    example::label({0.5f, 0.028f}, instruction, 0.022f);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.36f, 0.48f, 0.57f});
        example::ink(3, {0.93f, 0.36f, 0.25f});
        example::ink(4, {0.15f, 0.70f, 0.88f});
        if (!output.interactive())
        {
            draw(10, 8, 32, "10:08:32");
            return;
        }

        example::check(gsetlocmode(example::display, 1, GEVENT, GNOECHO));
        std::time_t shown = -1;
        Gevent event{};
        do
        {
            const std::time_t now = std::time(nullptr);
            if (now != shown)
            {
                const std::tm *local = std::localtime(&now);
                if (!local)
                {
                    throw std::runtime_error("Unable to read local time");
                }
                example::clear();
                draw(local->tm_hour, local->tm_min, local->tm_sec, "Click to close");
                example::check(gupdatews(example::display, GPERFORM));
                shown = now;
            }
            example::check(gawaitevent(0.1f, &event));
        } while (event.inputClass != GLOCATOR);
    });
}
