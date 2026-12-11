#include <gks/tek4014.h>
#include <gks/tek_coordinates.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
struct ShortTekAddress
{
    bool enhanced;
    bool quoteDel;
    int initialX;
    int initialY;
    int x;
    int y;
    std::string_view suffix;
};

void PrintTo(const ShortTekAddress &test, std::ostream *output)
{
    *output << (test.enhanced ? "enhanced" : "standard") << " ("
        << test.initialX << ", " << test.initialY << ") to ("
        << test.x << ", " << test.y << ')';
}

class TestShortTekAddress : public testing::TestWithParam<ShortTekAddress> {};

TEST_P(TestShortTekAddress, emitsTheRequiredAddressFields)
{
    const ShortTekAddress &test = GetParam();
    gks::TekCoordinateEncoder encoder(test.enhanced, test.quoteDel);
    std::string output;
    encoder.append(test.initialX, test.initialY, output);
    output.clear();

    encoder.append(test.x, test.y, output);

    EXPECT_EQ((terminal_test::TerminalBytes{std::string(test.suffix)}),
        (terminal_test::TerminalBytes{output}));
}

TEST_P(TestShortTekAddress, reconstructsTheFullAddress)
{
    const ShortTekAddress &test = GetParam();
    gks::TekCoordinateEncoder encoder(test.enhanced, test.quoteDel);
    std::string retained;
    gks::appendTekCoordinate(test.initialX, test.initialY, test.enhanced, false, retained);
    std::string output;
    encoder.append(test.initialX, test.initialY, output);
    output.clear();

    encoder.append(test.x, test.y, output);

    ASSERT_FALSE(output.empty());
    // The first high byte before any Y bytes is High Y. A high
    // byte after those bytes is High X. One low byte is always Low Y.
    std::size_t index = 0;
    if ((output[index] & 0x60) == 0x20)
    {
        retained.front() = output[index++];
    }
    while (index + 1 < output.size() &&
        ((output[index] & 0x60) == 0x60 || output[index] == '\x1b'))
    {
        char value = output[index++];
        if (value == '\x1b')
        {
            ASSERT_EQ('?', output[index++]);
            value = '\x7f';
        }
        const bool extra = (output[index] & 0x60) == 0x60 || output[index] == '\x1b';
        retained[retained.size() - (extra ? 4 : 3)] = value;
    }
    if (index + 1 < output.size())
    {
        retained[retained.size() - 2] = output[index++];
    }
    ASSERT_EQ(output.size() - 1, index);
    retained.back() = output[index];
    std::string expected;
    gks::appendTekCoordinate(test.x, test.y, test.enhanced, false, expected);
    EXPECT_EQ((terminal_test::TerminalBytes{expected}),
        (terminal_test::TerminalBytes{retained}));
}

INSTANTIATE_TEST_SUITE_P(AddressFields, TestShortTekAddress, testing::Values(
    ShortTekAddress{false, false, 0, 0, 0, 0, "@"},
    ShortTekAddress{false, false, 0, 0, 1, 0, "A"},
    ShortTekAddress{false, false, 0, 0, 32, 0, "`!@"},
    ShortTekAddress{false, false, 0, 0, 33, 0, "`!A"},
    ShortTekAddress{false, false, 0, 0, 0, 1, "a@"},
    ShortTekAddress{false, false, 0, 0, 1, 1, "aA"},
    ShortTekAddress{false, false, 0, 0, 32, 1, "a!@"},
    ShortTekAddress{false, false, 0, 0, 33, 1, "a!A"},
    ShortTekAddress{false, false, 0, 0, 0, 32, "!@"},
    ShortTekAddress{false, false, 0, 0, 1, 32, "!A"},
    ShortTekAddress{false, false, 0, 0, 32, 32, "!`!@"},
    ShortTekAddress{false, false, 0, 0, 33, 32, "!`!A"},
    ShortTekAddress{false, false, 0, 0, 0, 33, "!a@"},
    ShortTekAddress{false, false, 0, 0, 1, 33, "!aA"},
    ShortTekAddress{false, false, 0, 0, 32, 33, "!a!@"},
    ShortTekAddress{false, false, 0, 0, 33, 33, "!a!A"},
    ShortTekAddress{true, false, 0, 0, 1, 2, "i`@"},
    ShortTekAddress{true, false, 1, 2, 129, 130, "!`!@"},
    ShortTekAddress{true, false, 1, 2, 132, 132, "!`a!A"},
    ShortTekAddress{true, false, 3, 3, 0, 0, "``@"},
    ShortTekAddress{true, true, 0, 124, 129, 125, "e\x1b?!@"},
    ShortTekAddress{false, true, 0, 0, 0, 31, "\x1b?@"}));

TEST(TestTekCoordinateEncoder, reseedsAllFieldsAfterReset)
{
    gks::TekCoordinateEncoder encoder(true, true);
    std::string output;
    encoder.append(2, 124, output);
    encoder.reset();
    output.clear();

    encoder.append(2, 124, output);

    EXPECT_EQ((terminal_test::TerminalBytes{" b\x1b? @"}),
        (terminal_test::TerminalBytes{output}));
}

struct TekGraphProfile
{
    Gwstype type;
    const char *name;
    std::string_view path;
    std::string_view seed;
};

void PrintTo(const TekGraphProfile &profile, std::ostream *output)
{
    *output << profile.name;
}

class TestShortTekGraph : public testing::TestWithParam<TekGraphProfile>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4014WithSink(std::move(sink), GetParam().type);
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }

    void draw(const std::vector<Gpoint> &points)
    {
        workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    }

    const Gtran transform{{0, 1, 0, 1}, {0, 128, 0, 128}};
    std::unique_ptr<gks::Workstation> workstation;
    RequestByteStream *terminal = nullptr;
};

TEST_P(TestShortTekGraph, writesShortenedGraphAddresses)
{
    const std::vector<Gpoint> points{{0.25f, 0.25f}, {0.3125f, 0.25f}, {0.3125f, 0.3125f}};

    draw(points);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ((terminal_test::TerminalBytes{std::string(GetParam().path)}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestShortTekGraph, seedsTheFirstAddressAfterAShortWrite)
{
    const std::vector<Gpoint> points{{0.25f, 0.25f}, {0.3125f, 0.25f}};
    terminal->failNextWrite = true;
    draw(points);
    ASSERT_FALSE(workstation->update());
    terminal->output.clear();

    draw(points);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal->output.find(GetParam().seed));
}

INSTANTIATE_TEST_SUITE_P(Storage, TestShortTekGraph, testing::Values(
    TekGraphProfile{GWSTYPE_TEK4010, "Tek4010", "\x1d!`!@HhH", "\x1d!`!@"},
    TekGraphProfile{GWSTYPE_TEK4014, "Tek4014", "\x1d!`!@HhH", "\x1d!`!@"},
    TekGraphProfile{GWSTYPE_TEK4014_ENHANCED, "Tek4014Enhanced",
        "\x1d `h HJjJ", "\x1d `h H"}));

} // namespace
