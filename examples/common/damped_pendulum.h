#pragma once

#include <pendulum.h>

namespace example
{
struct PendulumMotion
{
    Gpoint bob;
    Gpoint velocity;
    Gpoint acceleration;
    double angle;
};

class DampedPendulum
{
public:
    PendulumMotion motion() const
    {
        const auto [angle, speed] = state;
        const double acceleration = derivative(state)[1];
        const double sine = std::sin(angle);
        const double cosine = std::cos(angle);

        // The bob position is (L sin(theta), -L cos(theta)).
        return {{static_cast<Gfloat>(length * sine), static_cast<Gfloat>(-length * cosine)},
            {static_cast<Gfloat>(length * speed * cosine), static_cast<Gfloat>(length * speed * sine)},
            {static_cast<Gfloat>(length * (acceleration * cosine - speed * speed * sine)),
                static_cast<Gfloat>(length * (acceleration * sine + speed * speed * cosine))},
            angle};
    }

    void nextFrame()
    {
        advanceFrame(state, derivative);
    }

private:
    using State = std::array<double, 2>;
    static constexpr double length = 1.0;
    static constexpr double damping = 0.20;

    static State derivative(const State &values)
    {
        return {values[1], -damping * values[1] - gravity / length * std::sin(values[0])};
    }

    State state{70.0 * 3.141592653589793 / 180.0, 0};
};

inline constexpr Gcobundl velocityInk{61.0f / 255.0f, 146.0f / 255.0f, 221.0f / 255.0f};
inline constexpr Gcobundl accelerationInk{198.0f / 255.0f, 92.0f / 255.0f, 69.0f / 255.0f};

inline Gpoint velocityTip(const PendulumMotion &motion)
{
    constexpr Gfloat scale = 0.145f;
    return {motion.bob.x + scale * motion.velocity.x, motion.bob.y + scale * motion.velocity.y};
}

inline Gpoint accelerationTip(const PendulumMotion &motion)
{
    constexpr Gfloat scale = 0.046f;
    return {motion.bob.x + scale * motion.acceleration.x, motion.bob.y + scale * motion.acceleration.y};
}

inline void dampedLabels(const PendulumMotion &motion, unsigned index, Gint velocity, Gint acceleration)
{
    timeLabel(index);
    char reading[48]{};
    std::snprintf(reading, sizeof reading, "Angle = %.1f deg", motion.angle * 180.0 / 3.141592653589793);
    label({0.075f, 0.147f}, reading, 0.030f);
    std::snprintf(reading, sizeof reading, "Speed = %.2f m/s",
        std::hypot(motion.velocity.x, motion.velocity.y));
    label({0.46f, 0.147f}, reading, 0.028f, velocity);
    std::snprintf(reading, sizeof reading, "Acceleration = %.2f m/s^2",
        std::hypot(motion.acceleration.x, motion.acceleration.y));
    label({0.46f, 0.089f}, reading, 0.028f, acceleration);
}
}
