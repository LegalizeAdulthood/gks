#pragma once

#include <optional>

namespace gks
{
enum class XInputProtocol
{
    Unavailable,
    Legacy,
    Modern,
};

struct XInputVersion
{
    XInputProtocol protocol = XInputProtocol::Unavailable;
    int minor = 0;
    bool failed = false;
};

// The modern query returns nullopt only when it is unsupported.
template <typename ModernQuery, typename LegacyQuery>
XInputVersion negotiateXInput(bool extension, ModernQuery modern, LegacyQuery legacy)
{
    if (!extension)
    {
        return {};
    }
    if (const std::optional<XInputVersion> version = modern())
    {
        return *version;
    }
    return legacy() ? XInputVersion{XInputProtocol::Legacy} : XInputVersion{};
}
}
