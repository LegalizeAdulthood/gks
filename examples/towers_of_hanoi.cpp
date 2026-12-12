#include <example.h>

#include <array>

namespace
{
using namespace std::chrono_literals;
constexpr std::array<Gfloat, 3> pegX{0.21f, 0.50f, 0.79f};
constexpr Gfloat base = 0.21f;
constexpr Gfloat height = 0.060f;
constexpr Gfloat lift = 0.74f;
using Pegs = std::array<std::vector<int>, 3>;

struct Transfer
{
    Gpoint source;
    Gpoint destination;
};

void disk(Gpoint center, int size)
{
    const Gfloat halfWidth = 0.035f + 0.018f * size;
    const Gfloat left = center.x - halfWidth;
    const Gfloat right = center.x + halfWidth;
    example::shape({{left, center.y}, {left + 0.012f, center.y + 0.024f},
        {right - 0.012f, center.y + 0.024f}, {right, center.y},
        {right - 0.012f, center.y - 0.024f}, {left + 0.012f, center.y - 0.024f}}, 3 + size);
}

Gpoint location(std::size_t peg, std::size_t level)
{
    return {pegX[peg], base + (static_cast<Gfloat>(level) + 0.5f) * height};
}

std::array<Gpoint, 4> route(const Transfer &move)
{
    return {move.source, {move.source.x, lift}, {move.destination.x, lift}, move.destination};
}

void draw(const Pegs &pegs, const std::optional<Transfer> &move)
{
    example::label({0.08f, 0.93f}, "Towers of Hanoi", 0.061f);
    example::box(0.07f, 0.17f, 0.93f, base, 2);
    for (std::size_t peg = 0; peg < pegs.size(); ++peg)
    {
        example::box(pegX[peg] - 0.010f, base, pegX[peg] + 0.010f, 0.56f, 2);
        const char label[]{static_cast<char>('A' + peg), '\0'};
        example::label({pegX[peg] - 0.008f, 0.115f}, label, 0.035f);
        for (std::size_t level = 0; level < pegs[peg].size(); ++level)
        {
            disk(location(peg, level), pegs[peg][level]);
        }
    }
    if (move)
    {
        std::array<Gpoint, 4> path = route(*move);
        example::check(gsetlinecolorind(3));
        example::check(gpolyline(static_cast<Gint>(path.size()), path.data()));
    }
}

void solve(Pegs &pegs, int count, std::size_t from, std::size_t to,
    std::size_t spare, bool animate, std::optional<Transfer> &last)
{
    if (count == 0)
    {
        return;
    }
    solve(pegs, count - 1, from, spare, to, animate, last);
    const int moving = pegs[from].back();
    pegs[from].pop_back();
    last = Transfer{location(from, pegs[from].size()), location(to, pegs[to].size())};
    if (animate)
    {
        const std::array<Gpoint, 4> path = route(*last);
        for (std::size_t leg = 1; leg < path.size(); ++leg)
        {
            const Gpoint start = path[leg - 1];
            const Gpoint stop = path[leg];
            for (int sample = 1; sample <= 5; ++sample)
            {
                const Gfloat fraction = sample / 5.0f;
                example::clear();
                draw(pegs, last);
                disk({start.x + fraction * (stop.x - start.x),
                    start.y + fraction * (stop.y - start.y)}, moving);
                example::frame(22ms);
            }
        }
    }
    pegs[to].push_back(moving);
    solve(pegs, count - 1, spare, to, from, animate, last);
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.34f, 0.41f, 0.51f});
        example::ink(3, {0.53f, 0.64f, 0.75f});
        example::ink(4, {0.16f, 0.72f, 0.86f});
        example::ink(5, {0.35f, 0.78f, 0.46f});
        example::ink(6, {0.97f, 0.69f, 0.27f});
        example::ink(7, {0.90f, 0.39f, 0.36f});
        Pegs pegs{{{4, 3, 2, 1}, {}, {}}};
        std::optional<Transfer> last;
        if (output.interactive())
        {
            draw(pegs, last);
            example::frame(450ms);
        }
        solve(pegs, 4, 0, 2, 1, output.interactive(), last);
        if (output.interactive())
        {
            example::clear();
        }
        draw(pegs, last);
        if (output.interactive())
        {
            example::click();
        }
    });
}
