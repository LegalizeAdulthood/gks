#include <gks/xinput_version.h>

#include <gtest/gtest.h>
#include <optional>

namespace
{
using gks::XInputProtocol;
using gks::XInputVersion;

struct VersionCase
{
    const char *name;
    bool extension;
    std::optional<XInputVersion> modern;
    bool legacy;
    XInputVersion expected;
    int legacyCalls;
};

void PrintTo(const VersionCase &test, std::ostream *output)
{
    *output << test.name;
}

class TestXInputVersion : public testing::TestWithParam<VersionCase>
{
};

TEST_P(TestXInputVersion, choosesTheAvailableProtocol)
{
    const VersionCase &test = GetParam();

    const XInputVersion selected = gks::negotiateXInput(test.extension,
        [&] { return test.modern; }, [&] { return test.legacy; });

    EXPECT_EQ(test.expected.protocol, selected.protocol);
    EXPECT_EQ(test.expected.minor, selected.minor);
    EXPECT_EQ(test.expected.failed, selected.failed);
}

TEST_P(TestXInputVersion, onlyQueriesLegacyWhenNeeded)
{
    const VersionCase &test = GetParam();
    int legacyCalls = 0;

    gks::negotiateXInput(test.extension, [&] { return test.modern; }, [&] {
        ++legacyCalls;
        return test.legacy;
    });

    EXPECT_EQ(test.legacyCalls, legacyCalls);
}

INSTANTIATE_TEST_SUITE_P(Protocols, TestXInputVersion, testing::Values(
    VersionCase{"Both", true, XInputVersion{XInputProtocol::Modern, 1}, true,
        {XInputProtocol::Modern, 1}, 0},
    VersionCase{"XI20", true, XInputVersion{XInputProtocol::Modern, 0}, false,
        {XInputProtocol::Modern, 0}, 0},
    VersionCase{"XI1", true, std::nullopt, true, {XInputProtocol::Legacy}, 1},
    VersionCase{"NoUsableVersion", true, std::nullopt, false, {}, 1},
    VersionCase{"NoExtension", false, std::nullopt, false, {}, 0},
    VersionCase{"FailedQuery", true, XInputVersion{XInputProtocol::Unavailable, 0, true}, true,
        {XInputProtocol::Unavailable, 0, true}, 0}));
}
