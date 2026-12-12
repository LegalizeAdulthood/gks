#include <example.h>

#include <algorithm>
#include <array>

namespace
{
constexpr Gfloat left = 0.105f;
constexpr Gfloat bottom = 0.14f;
constexpr Gfloat step = 0.158f;
constexpr int columns = 5;
constexpr int rows = 4;

struct Tile
{
    int column;
    int row;
};

bool operator==(const Tile &first, const Tile &second)
{
    return first.column == second.column && first.row == second.row;
}

Gpoint center(Tile tile)
{
    return {left + (tile.column + 0.5f) * step, bottom + (tile.row + 0.5f) * step};
}

std::optional<Tile> tileAt(Gpoint point)
{
    if (point.x < left || point.x >= left + columns * step ||
        point.y < bottom || point.y >= bottom + rows * step)
    {
        return std::nullopt;
    }
    return Tile{static_cast<int>((point.x - left) / step),
        static_cast<int>((point.y - bottom) / step)};
}

enum class Symbol { Kite, Beacon };

struct Piece
{
    Gint segment;
    Tile origin;
    Tile current;
    Gint color;
    Symbol symbol;
};

using Pieces = std::array<Piece, 4>;

void drawBoard()
{
    example::check(gcreateseg(1));
    example::label({0.105f, 0.94f}, "Survey board", 0.058f);
    example::label({0.106f, 0.845f}, "Pick a piece, then click a free square.", 0.032f);
    example::label({0.106f, 0.075f}, "Esc cancels a move or closes the board.", 0.026f);
    for (int row = 0; row < rows; ++row)
    {
        for (int column = 0; column < columns; ++column)
        {
            const Gfloat x = left + column * step;
            const Gfloat y = bottom + row * step;
            example::box(x, y, x + step, y + step, (row + column) % 2 == 0 ? 2 : 3);
        }
    }
    example::check(gcloseseg());
}

void drawPiece(const Piece &piece)
{
    const Gpoint at = center(piece.origin);
    const Gfloat x = at.x;
    const Gfloat y = at.y;

    example::check(gcreateseg(piece.segment));
    example::check(gsetpickid(piece.segment));
    example::shape({{x, y + 0.058f}, {x + 0.054f, y + 0.022f}, {x + 0.043f, y - 0.044f},
        {x, y - 0.059f}, {x - 0.043f, y - 0.044f}, {x - 0.054f, y + 0.022f}}, piece.color);
    if (piece.symbol == Symbol::Kite)
    {
        example::line({{x, y + 0.037f}, {x + 0.027f, y}, {x, y - 0.033f},
            {x - 0.027f, y}, {x, y + 0.037f}, {x, y - 0.033f}}, 6);
    }
    else
    {
        example::line({{x - 0.027f, y - 0.026f}, {x, y + 0.032f},
            {x + 0.027f, y - 0.026f}, {x - 0.027f, y - 0.026f}}, 6);
        example::line({{x - 0.016f, y - 0.007f}, {x + 0.016f, y - 0.007f}}, 6);
    }
    example::check(gcloseseg());
    example::check(gsetdet(piece.segment, GDETECTABLE));
}

void move(Pieces &pieces, Piece &piece, Tile destination)
{
    if (std::any_of(pieces.begin(), pieces.end(),
            [&](const Piece &other) { return other.current == destination; }))
    {
        return;
    }
    const Gpoint initial = center(piece.origin);
    const Gpoint next = center(destination);
    const Gfloat matrix[2][3]{{1, 0, next.x - initial.x}, {0, 1, next.y - initial.y}};
    example::check(gsetsegtran(piece.segment, matrix));
    piece.current = destination;
}

void play(Pieces &pieces)
{
    for (;;)
    {
        Gqpick selection{};
        example::check(greqpick(example::display, 1, &selection));
        if (selection.status == GP_NONE)
        {
            return;
        }
        if (selection.status == GP_NOPICK)
        {
            continue;
        }
        const auto piece = std::find_if(pieces.begin(), pieces.end(),
            [&](const Piece &candidate) { return candidate.segment == selection.pick.segment; });
        if (piece == pieces.end())
        {
            continue;
        }
        example::check(gsethighlight(piece->segment, GHIGHLIGHTED));
        example::check(gupdatews(example::display, GPERFORM));
        const std::optional<Gpoint> point = example::click();
        if (point)
        {
            if (const std::optional<Tile> destination = tileAt(*point))
            {
                move(pieces, *piece, *destination);
            }
        }
        example::check(gsethighlight(piece->segment, GNORMAL));
        example::check(gupdatews(example::display, GPERFORM));
    }
}
}

int main(int argc, char **argv)
{
    return example::run(argc, argv, [](const example::Output &output)
    {
        example::ink(2, {0.65f, 0.75f, 0.83f});
        example::ink(3, {0.80f, 0.86f, 0.89f});
        example::ink(4, {0.13f, 0.43f, 0.57f});
        example::ink(5, {0.69f, 0.29f, 0.17f});
        example::ink(6, {1.0f, 0.98f, 0.92f});

        Pieces pieces{{
            {10, {0, 0}, {0, 0}, 4, Symbol::Kite},
            {11, {4, 0}, {4, 0}, 4, Symbol::Beacon},
            {12, {0, 3}, {0, 3}, 5, Symbol::Beacon},
            {13, {4, 3}, {4, 3}, 5, Symbol::Kite}
        }};
        drawBoard();
        for (const Piece &piece : pieces)
        {
            drawPiece(piece);
        }

        if (output.interactive())
        {
            play(pieces);
        }
        else
        {
            move(pieces, pieces.front(), {2, 1});
            example::check(gredrawsegws(example::display));
        }
    });
}
