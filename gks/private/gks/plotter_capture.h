#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>

namespace gks
{
inline bool isPlotterCapturePath(std::string_view address)
{
    if (address.empty() || address.substr(0, 7) == "duplex:")
    {
        return false;
    }

    const std::filesystem::path path(address);
#ifdef _WIN32
    std::string nativePrefix(address.substr(0, 4));
    std::replace(nativePrefix.begin(), nativePrefix.end(), '/', '\\');
    if (nativePrefix == R"(\\.\)" || nativePrefix == R"(\\?\)")
    {
        return false;
    }
    const std::string filename = path.filename().string();
    std::string device = filename.substr(0, filename.find('.'));
    const std::size_t lastCharacter = device.find_last_not_of(' ');
    if (lastCharacter != std::string::npos)
    {
        device.resize(lastCharacter + 1);
    }
    for (char &character : device)
    {
        if (character >= 'a' && character <= 'z')
        {
            character -= 'a' - 'A';
        }
    }
    const bool numberedDevice = device.size() == 4
        && (device.compare(0, 3, "COM") == 0 || device.compare(0, 3, "LPT") == 0)
        && device[3] >= '1' && device[3] <= '9';
    if (numberedDevice || device == "CON" || device == "AUX" || device == "PRN"
        || device == "NUL" || device == "CONIN$" || device == "CONOUT$")
    {
        return false;
    }
#endif

    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(path, error);
    return std::filesystem::is_regular_file(status)
        || status.type() == std::filesystem::file_type::not_found;
}
} // namespace gks
