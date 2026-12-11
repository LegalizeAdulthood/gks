#include <gks/tek_coordinates.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <ostream>
#include <string>
#include <string_view>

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
} // namespace
