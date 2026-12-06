#pragma once

#include <gks/gks.h>

#include <string>
#include <vector>

namespace gks
{
class RasterPicture
{
public:
    explicit RasterPicture(Gipoint size);

    static bool supportsSize(Gipoint size);
    Gipoint size() const { return dimensions; }
    std::string rgbSamples(const std::vector<Gcobundl> &palette) const;

private:
    Gipoint dimensions;
    std::vector<Gint> pixels;
};
}
