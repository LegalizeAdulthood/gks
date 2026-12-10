#pragma once

#include <gks/gks.h>

#include <filesystem>
#include <memory>
#include <string_view>

namespace gks
{
class OutlineFace
{
public:
    ~OutlineFace();
    std::string_view familyName() const;

private:
    struct Native;
    explicit OutlineFace(std::unique_ptr<Native> native);
    friend std::unique_ptr<OutlineFace> loadOutlineFace(const std::filesystem::path &path, int faceIndex);

    std::unique_ptr<Native> native;
};

std::unique_ptr<OutlineFace> loadOutlineFace(const std::filesystem::path &path, int faceIndex);
Gint registerOutlineFont(std::unique_ptr<OutlineFace> face);
const OutlineFace *findOutlineFont(Gint font);
void clearOutlineFonts();
}
