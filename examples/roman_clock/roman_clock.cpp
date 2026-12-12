#include <example.h>

#include <array>
#include <cmath>

namespace
{
constexpr Gpoint center{0.50f, 0.47f};
constexpr Gfloat revolution = 6.28318530718f;

Gpoint direction(Gfloat turn)
{
    return {std::sin(turn * revolution), std::cos(turn * revolution)};
}

void drawDial()
{
    constexpr std::array<const char *, 12> numerals{
        "XII", "I", "II", "III", "IIII", "V", "VI", "VII", "VIII", "IX", "X", "XI"
    };
    Gtxalign centered{GAH_CENTER, GAV_HALF};
    example::check(gsettextalign(&centered));
    example::check(gsetcharexpan(0.65f));
    std::array<Gpoint, 73> rim{};
    for (std::size_t index = 0; index + 1 < rim.size(); ++index)
    {
        const Gpoint unit = direction(static_cast<Gfloat>(index) / (rim.size() - 1));
        rim[index] = {center.x + 0.405f * unit.x, center.y + 0.405f * unit.y};
    }
    rim.back() = rim.front();
    example::check(gsetlinecolorind(2));
    example::check(gpolyline(static_cast<Gint>(rim.size()), rim.data()));
    for (std::size_t hour = 0; hour < numerals.size(); ++hour)
    {
        Gpoint up = direction(static_cast<Gfloat>(hour) / numerals.size());
        example::check(gsetcharup(&up));
        example::label({center.x + 0.34f * up.x, center.y + 0.34f * up.y},
            numerals[hour], 0.052f);
    }
}

void drawHand(Gfloat turn, const char *text, Gfloat height, Gint color)
{
    const Gpoint forward = direction(turn);
    Gpoint up{-forward.y, forward.x};
    example::check(gsetcharup(&up));
    example::label({center.x + 0.023f * forward.x, center.y + 0.023f * forward.y},
        text, height, color);
}

void drawHands()
{
    constexpr Gfloat minute = 8;
    constexpr Gfloat hour = 10;
    Gtxalign handAlignment{GAH_LEFT, GAV_HALF};
    example::check(gsettextalign(&handAlignment));
    example::check(gsetcharexpan(1.0f));
    drawHand((hour + minute / 60.0f) / 12.0f, "HOURS", 0.033f, 3);
    drawHand(minute / 60.0f, "MINUTES", 0.041f, 4);
    Gpoint hub = center;
    example::check(gsetmarkertype(GMK_DOT));
    example::check(gsetmarkersize(2.7f));
    example::check(gpolymarker(1, &hub));
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.38f, 0.49f, 0.60f});
        example::ink(3, {0.12f, 0.55f, 0.71f});
        example::ink(4, {0.81f, 0.37f, 0.24f});
        example::label({0.095f, 0.94f}, "Roman-numeral clock", 0.047f);
        drawDial();
        drawHands();
        if (output.interactive())
        {
            example::click();
        }
    });
}
