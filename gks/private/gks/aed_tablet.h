#pragma once

namespace gks::aed
{
struct TabletMapping
{
    unsigned int xOrigin;
    unsigned int yOrigin;
    unsigned int xScale;
    unsigned int yScale;
};

struct TabletMode
{
    bool multipleHits = false;
};
}
