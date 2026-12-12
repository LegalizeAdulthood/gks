#pragma once

#include <example.h>

#include <array>

namespace example
{
template <std::size_t Size>
class Menu
{
public:
    explicit constexpr Menu(const std::array<const char *, Size> &labels,
        Gfloat bottom = 0.82f, Gfloat top = 0.90f)
        : labels(labels), bottom(bottom), top(top) {}

    void draw(std::optional<std::size_t> selected = std::nullopt) const
    {
        Gtxalign previous{};
        check(ginqtextalign(&previous));
        Gtxalign centered{GAH_CENTER, GAV_HALF};
        check(gsettextalign(&centered));
        for (std::size_t index = 0; index < Size; ++index)
        {
            const Gfloat start = left + width * index;
            box(start, bottom, start + width - gap, top, selected == index ? 3 : 2);
            label({start + (width - gap) / 2, (bottom + top) / 2},
                labels[index], Size > 5 ? 0.019f : 0.024f, 4);
        }
        check(gsettextalign(&previous));
    }

    std::optional<std::size_t> hit(const Gpoint &point) const
    {
        if (point.x < left || point.x >= right || point.y < bottom || point.y > top)
        {
            return std::nullopt;
        }
        const std::size_t index = static_cast<std::size_t>((point.x - left) / width);
        const Gfloat local = point.x - (left + width * index);
        return index < Size && local <= width - gap ? std::optional<std::size_t>(index) : std::nullopt;
    }

    std::size_t selection(std::string_view label) const
    {
        for (std::size_t index = 0; index < Size; ++index)
        {
            if (label == labels[index])
            {
                return index;
            }
        }
        throw std::runtime_error("Unknown menu option " + std::string(label));
    }

private:
    static constexpr Gfloat left = 0.06f;
    static constexpr Gfloat right = 0.94f;
    static constexpr Gfloat gap = 0.009f;
    static constexpr Gfloat width = (right - left) / static_cast<Gfloat>(Size);
    std::array<const char *, Size> labels;
    Gfloat bottom;
    Gfloat top;
};

inline void selectCanvas(Glimit area)
{
    check(gsetwindow(1, &area));
    check(gsetviewport(1, &area));
    check(gselntran(1));
}

inline void menuColors()
{
    ink(2, {0.18f, 0.27f, 0.36f});
    ink(3, {0.15f, 0.44f, 0.57f});
    ink(4, {0.96f, 0.98f, 1.0f});
}
}
