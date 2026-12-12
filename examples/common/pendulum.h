#pragma once

#include <example.h>

#include <array>
#include <charconv>
#include <cmath>

namespace example
{
inline constexpr double frameSeconds = 0.04;
inline constexpr unsigned animationFrames = 750;
inline constexpr double gravity = 9.81;

template <std::size_t Size, typename Derivative>
void advance(std::array<double, Size> &state, double step, Derivative derivative)
{
    const std::array<double, Size> first = derivative(state);
    std::array<double, Size> trial{};
    for (std::size_t index = 0; index < Size; ++index)
    {
        trial[index] = state[index] + step * first[index] / 2.0;
    }
    const std::array<double, Size> second = derivative(trial);
    for (std::size_t index = 0; index < Size; ++index)
    {
        trial[index] = state[index] + step * second[index] / 2.0;
    }
    const std::array<double, Size> third = derivative(trial);
    for (std::size_t index = 0; index < Size; ++index)
    {
        trial[index] = state[index] + step * third[index];
    }
    const std::array<double, Size> fourth = derivative(trial);
    for (std::size_t index = 0; index < Size; ++index)
    {
        state[index] += step * (first[index] + 2.0 * second[index] +
            2.0 * third[index] + fourth[index]) / 6.0;
    }
}

template <std::size_t Size, typename Derivative>
void advanceFrame(std::array<double, Size> &state, Derivative derivative)
{
    constexpr int substeps = 4;
    for (int substep = 0; substep < substeps; ++substep)
    {
        advance(state, frameSeconds / substeps, derivative);
    }
}

class DoublePendulum
{
public:
    std::array<Gpoint, 3> joints() const
    {
        const Gpoint first{static_cast<Gfloat>(firstLength * std::sin(state[0])),
            static_cast<Gfloat>(-firstLength * std::cos(state[0]))};
        const Gpoint second{first.x + static_cast<Gfloat>(secondLength * std::sin(state[2])),
            first.y - static_cast<Gfloat>(secondLength * std::cos(state[2]))};
        return {{{0, 0}, first, second}};
    }

    void nextFrame()
    {
        advanceFrame(state, derivative);
    }

private:
    using State = std::array<double, 4>;
    static constexpr double firstLength = 1.2;
    static constexpr double secondLength = 1.0;
    static constexpr double firstMass = 1.0;
    static constexpr double secondMass = 1.5;
    static constexpr double degrees = 3.141592653589793 / 180.0;

    static State derivative(const State &values)
    {
        const auto [firstAngle, firstSpeed, secondAngle, secondSpeed] = values;
        const double sine = std::sin(firstAngle - secondAngle);
        const double cosine = std::cos(firstAngle - secondAngle);
        const double totalMass = firstMass + secondMass;

        // Solve the two coupled angular acceleration equations.
        const double firstInertia = totalMass * firstLength;
        const double secondInertia = secondMass * secondLength;
        const double firstCoupling = secondInertia * cosine;
        const double secondCoupling = secondMass * firstLength * cosine;
        const double firstForce = -secondInertia * secondSpeed * secondSpeed * sine
            - totalMass * gravity * std::sin(firstAngle);
        const double secondForce = secondMass * firstLength * firstSpeed * firstSpeed * sine
            - secondMass * gravity * std::sin(secondAngle);
        const double determinant = firstInertia * secondInertia - firstCoupling * secondCoupling;

        return {firstSpeed, (firstForce * secondInertia - firstCoupling * secondForce) / determinant,
            secondSpeed, (firstInertia * secondForce - firstForce * secondCoupling) / determinant};
    }

    State state{100.0 * degrees, 0, -20.0 * degrees, 0};
};

inline unsigned animationStart(const Output &output, const std::vector<std::string_view> &arguments)
{
    if (arguments.empty())
    {
        return output.interactive() ? 0u : 25u;
    }
    if (arguments.size() != 1)
    {
        throw std::runtime_error("Specify one frame number from 0 to 749.");
    }
    const std::string_view argument = arguments.front();
    unsigned index = 0;
    const std::from_chars_result result =
        std::from_chars(argument.data(), argument.data() + argument.size(), index);
    if (result.ec != std::errc{} || result.ptr != argument.data() + argument.size() ||
        index >= animationFrames)
    {
        throw std::runtime_error("Frame number must be between 0 and 749.");
    }
    return index;
}

inline void timeLabel(unsigned frameIndex)
{
    char labelText[24]{};
    std::snprintf(labelText, sizeof labelText, "t = %.2f s", frameIndex * frameSeconds);
    label({0.075f, 0.089f}, labelText, 0.033f);
}

template <typename Model, typename Draw>
void animate(const Output &output, unsigned first, Model model, Draw draw)
{
    for (unsigned index = 0; index < first; ++index)
    {
        model.nextFrame();
    }
    if (!output.interactive())
    {
        draw(model, first);
        return;
    }

    check(gsetlocmode(display, 1, GEVENT, GNOECHO));
    for (unsigned index = first; index < animationFrames; ++index)
    {
        const auto start = std::chrono::steady_clock::now();
        if (index != first)
        {
            clear();
        }
        draw(model, index);
        check(gupdatews(display, GPERFORM));

        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
        const Gfloat wait = static_cast<Gfloat>(elapsed.count() < frameSeconds
            ? frameSeconds - elapsed.count() : 0.0);
        Gevent event{};
        check(gawaitevent(wait, &event));
        if (event.inputClass == GLOCATOR)
        {
            return;
        }
        model.nextFrame();
    }
    check(gsetlocmode(display, 1, GREQUEST, GNOECHO));
    click();
}
}
