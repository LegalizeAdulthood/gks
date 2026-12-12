#include <example.h>

#include <array>
#include <utility>

namespace
{
using namespace std::chrono_literals;
constexpr std::size_t size = 12;
using Values = std::array<int, size>;

void draw(const Values &values, std::optional<std::size_t> swapIndex)
{
    example::label({0.08f, 0.94f}, "Bubble sort", 0.052f);
    example::line({{0.08f, 0.14f}, {0.94f, 0.14f}, {0.94f, 0.86f}}, 1);
    example::check(gsetmarkertype(GMK_CIRCLE));
    example::check(gsetmarkersize(2.2f));
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        Gpoint point{0.12f + 0.068f * index, 0.18f + 0.054f * values[index]};
        const bool swapped = swapIndex && (index == *swapIndex || index == *swapIndex + 1);
        example::check(gsetmarkercolorind(swapped ? 3 : 2));
        example::check(gpolymarker(1, &point));
    }
    example::label({0.08f, 0.065f}, swapIndex ? "Exchange adjacent values" : "Click to close", 0.028f);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        Values values{7, 3, 10, 0, 5, 11, 2, 8, 4, 1, 9, 6};
        example::ink(2, {0.15f, 0.70f, 0.92f});
        example::ink(3, {0.99f, 0.63f, 0.22f});
        if (output.interactive())
        {
            draw(values, std::nullopt);
            example::frame(450ms);
        }
        for (std::size_t end = values.size(); end > 1; --end)
        {
            bool swapped = false;
            for (std::size_t index = 1; index < end; ++index)
            {
                if (values[index - 1] > values[index])
                {
                    std::swap(values[index - 1], values[index]);
                    swapped = true;
                    if (output.interactive())
                    {
                        example::clear();
                        draw(values, index - 1);
                        example::frame(80ms);
                    }
                }
            }
            if (!swapped)
            {
                break;
            }
        }
        if (output.interactive())
        {
            example::clear();
        }
        draw(values, std::nullopt);
        if (output.interactive())
        {
            example::click();
        }
    });
}
