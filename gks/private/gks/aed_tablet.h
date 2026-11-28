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

enum class TabletSource { Bitpad, Mouse };

struct TabletMode
{
    bool multipleHits = false;
    TabletSource source = TabletSource::Bitpad;
};
}
