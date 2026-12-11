#include <gks/tek4014.h>
#include <gks/tek402x_coordinates.h>
#include <gks/tek_coordinates.h>
#include <gks/tek_color_open.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <memory>
#include <optional>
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


class TestShortTekXY : public testing::TestWithParam<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        // A capture sink uses the same drawing path without live status
        // reports, regardless of whether the profile supports GIN devices.
        sink->duplex = false;
        workstation = gks::openTekColorPreservingWithSink(std::move(sink), GetParam());
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }

    const Gtran transform{{0, 1, 0, 1}, {0, 128, 0, 128}};
    const std::vector<Gpoint> points{{0.25f, 0.25f}, {0.3125f, 0.25f}, {0.3125f, 0.3125f}};
    std::unique_ptr<gks::Workstation> workstation;
    RequestByteStream *terminal = nullptr;
};

TEST_P(TestShortTekXY, shortensDrawArgumentsWithinOneVectorPath)
{
    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);

    ASSERT_TRUE(workstation->update());

    const std::size_t start = terminal->output.find("\x1bLF");
    ASSERT_NE(std::string::npos, start);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bLF `h H\x1bLGJ\x1bLGjJ"}),
        (terminal_test::TerminalBytes{terminal->output.substr(start)}));
}

class TestShortTekPanel : public TestShortTekXY {};

TEST_P(TestShortTekPanel, shortensDrawArgumentsWithinOnePanel)
{
    gks::FillArea area{};
    area.points = points;
    area.interior = GSOLID;
    area.colorIndex = 1;

    workstation->fillArea(area, transform);
    ASSERT_TRUE(workstation->update());

    const std::size_t start = terminal->output.find("\x1bLP");
    ASSERT_NE(std::string::npos, start);
    EXPECT_EQ(start, terminal->output.find("\x1bLP `h H0\x1bLGJ\x1bLGjJ"));
}

TEST_P(TestShortTekXY, seedsTheFirstVectorAfterAnotherPrimitive)
{
    workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());
    terminal->output.clear();

    workstation->polyline(points, transform, GLN_DASHED, 2, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, terminal->output.find("\x1bLF `h H"));
}

INSTANTIATE_TEST_SUITE_P(Native4100, TestShortTekXY,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4107));
INSTANTIATE_TEST_SUITE_P(Native4100, TestShortTekPanel,
    testing::Values(GWSTYPE_TEK4105, GWSTYPE_TEK4107));

INSTANTIATE_TEST_SUITE_P(Native4110, TestShortTekXY, testing::Values(
    GWSTYPE_TEK4111, GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21,
    GWSTYPE_TEK4114, GWSTYPE_TEK4115, GWSTYPE_TEK4115_OPTION22,
    GWSTYPE_TEK4115_OPTION23, GWSTYPE_TEK4116));
INSTANTIATE_TEST_SUITE_P(Native4110, TestShortTekPanel, testing::Values(
    GWSTYPE_TEK4111, GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21,
    GWSTYPE_TEK4115, GWSTYPE_TEK4115_OPTION22, GWSTYPE_TEK4115_OPTION23));


INSTANTIATE_TEST_SUITE_P(Native4200, TestShortTekXY, testing::Values(
    GWSTYPE_TEK4205, GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209));
INSTANTIATE_TEST_SUITE_P(Native4200, TestShortTekPanel, testing::Values(
    GWSTYPE_TEK4205, GWSTYPE_TEK4207, GWSTYPE_TEK4208, GWSTYPE_TEK4209));

constexpr Gwstype laterTekProfiles[]{
    GWSTYPE_TEK4224, GWSTYPE_TEK4225, GWSTYPE_TEK4235, GWSTYPE_TEK4235_8PLANE,
    GWSTYPE_TEK4236, GWSTYPE_TEK4237, GWSTYPE_TEK4237_8PLANE,
};

INSTANTIATE_TEST_SUITE_P(Native4220And4230, TestShortTekXY, testing::ValuesIn(laterTekProfiles));
INSTANTIATE_TEST_SUITE_P(Native4220And4230, TestShortTekPanel, testing::ValuesIn(laterTekProfiles));

TEST(TestTek402xCoordinates, usesAbsoluteCoordinatesWithoutAKnownBeamPosition)
{
    const std::vector<Gipoint> points{{100, 100}, {101, 100}, {102, 99}};

    const std::optional<std::string> output = gks::encodeTek402xVectors(points, '!', {}, 0);

    ASSERT_TRUE(output);
    EXPECT_EQ("!VEC100,100,101,100,102,99\r", *output);
}

TEST(TestTek402xCoordinates, sendsShorterDeltasIncludingTheRelativeMove)
{
    const std::vector<Gipoint> points{{100, 100}, {101, 99}, {102, 99}};

    const std::optional<std::string> output =
        gks::encodeTek402xVectors(points, '!', Gipoint{101, 100}, 0);

    ASSERT_TRUE(output);
    EXPECT_EQ("!RVE-1,0,1-1,1,0\r", *output);
}

TEST(TestTek402xCoordinates, keepsAbsoluteCoordinatesForACostlyRelativeMove)
{
    const std::vector<Gipoint> points{{1, 1}, {2, 2}};

    const std::optional<std::string> output =
        gks::encodeTek402xVectors(points, '!', Gipoint{600, 400}, 0);

    ASSERT_TRUE(output);
    EXPECT_EQ("!VEC1,1,2,2\r", *output);
}

TEST(TestTek402xCoordinates, continuesOnAnotherLineWithoutStartingAnotherVectorCommand)
{
    const std::vector<Gipoint> points{{100, 100}, {101, 101}, {102, 101}};

    const std::optional<std::string> output = gks::encodeTek402xVectors(points, '!', {}, 15);

    ASSERT_TRUE(output);
    EXPECT_EQ("!VEC100,100,&\r101,101,102,101\r", *output);
}

TEST(TestTek402xCoordinates, returnsNoStreamWhenTheFirstAddressDoesNotFit)
{
    const std::vector<Gipoint> points{{100, 100}, {101, 101}};

    const std::optional<std::string> output = gks::encodeTek402xVectors(points, '!', {}, 10);

    EXPECT_FALSE(output);
}

TEST(TestTek402xCoordinates, usesTheDocumented4010ShortFormInEmulation)
{
    gks::TekCoordinateEncoder encoder(false);
    std::string output(1, '\x1d');
    encoder.append(32, 32, output);

    encoder.append(35, 32, output);

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1d!`!@C"}),
        (terminal_test::TerminalBytes{output}));
}
} // namespace
