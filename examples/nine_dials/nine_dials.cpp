#include <example.h>

#include <array>
#include <chrono>
#include <charconv>
#include <cstdio>
#include <string_view>

namespace
{
constexpr Gint workstation = 1;
constexpr Gint dialsPerRow = 3;
constexpr Gint dialCount = 9;
using Measures = std::array<Gfloat, dialCount>;

bool parseNumber(std::string_view text, int &value)
{
    const char *end = text.data() + text.size();
    const std::from_chars_result parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

void draw(const Measures &measures)
{
    example::check(gclearws(workstation, GALWAYS));
    example::label({0.08f, 0.89f}, "Nine dial valuators", 0.06f);
    for (Gint index = 0; index < dialCount; ++index)
    {
        const Gfloat x = 0.08f + static_cast<Gfloat>(index % dialsPerRow) * 0.30f;
        const Gfloat y = 0.70f - static_cast<Gfloat>(index / dialsPerRow) * 0.22f;
        char label[32]{};
        std::snprintf(label, sizeof(label), "Dial %d", index + 1);
        example::label({x, y}, label, 0.042f);
        std::snprintf(label, sizeof(label), "%.2f", static_cast<double>(measures[index]));
        example::label({x, y - 0.07f}, label, 0.045f);
    }
    example::check(gupdatews(workstation, GPERFORM));
}
}

int main(int argc, char *argv[])
{
    int seconds = 30;
    int keyboardDial = 0;
    if (argc > 4 || (argc >= 3 && (!parseNumber(argv[2], seconds) || seconds < 0))
        || (argc == 4 && (!parseNumber(argv[3], keyboardDial) || keyboardDial < 1 || keyboardDial > dialCount)))
    {
        std::fprintf(stderr, "Usage: nine_dials [connection] [seconds] [keyboard-dial 1-9]\n");
        return 2;
    }

    example::check(gopengks(stderr, 0));
    example::check(gopenws(workstation, argc >= 2 ? argv[1] : nullptr, GWSTYPE_X11_DIALS));
    example::check(gactivatews(workstation));

    Measures measures{};
    measures.fill(50.0f);
    Gdspsize display{};
    example::check(ginqdisplaysize(GWSTYPE_X11_DIALS, &display));
    const Glimit echo{0, display.device.x, 0, display.device.y};
    for (Gint dial = 1; dial <= dialCount; ++dial)
    {
        const Gdefval defaults{1, echo, measures[dial - 1], 0, 100};
        example::check(ginitval(workstation, dial, &defaults));
    }
    draw(measures);

    if (keyboardDial != 0)
    {
        std::printf("Focus the GKS window and enter a value for dial %d. Enter accepts, Esc cancels.\n", keyboardDial);
        Gqval result{};
        example::check(greqval(workstation, keyboardDial, &result));
        if (result.status == GOK)
        {
            measures[keyboardDial - 1] = result.value;
            draw(measures);
        }
    }
    for (Gint dial = 1; dial <= dialCount; ++dial)
    {
        example::check(gsetvalmode(workstation, dial, GEVENT, GNOECHO));
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline)
    {
        Gevent event{};
        example::check(gawaitevent(0.1f, &event));
        if (event.inputClass == GVALUATOR)
        {
            example::check(ggetval(&measures[event.device - 1]));
            draw(measures);
        }
    }

    example::check(gdeactivatews(workstation));
    example::check(gclosews(workstation));
    example::check(gclosegks());
    return 0;
}
