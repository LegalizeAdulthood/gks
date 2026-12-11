#pragma once

#include <terminal_capture.h>

#include <array>
#include <string>
#include <string_view>

namespace terminal_test
{
// Expand graph addresses so geometry tests can compare the wire points and
// controls independently of how many address bytes the driver transmitted.
inline TerminalBytes expandTekGraphAddresses(std::string_view bytes, bool enhanced)
{
    TerminalBytes expanded;
    std::size_t index = 0;
    while (index < bytes.size())
    {
        const char command = bytes[index++];
        expanded.bytes.push_back(command);
        if (command != '\x1d')
        {
            continue;
        }

        std::array<char, 5> address{' ', '`', '`', ' ', '@'};
        std::array<char, 2> lowBytes{};
        std::size_t lowCount = 0;
        while (index < bytes.size() && bytes[index] >= ' ')
        {
            const char byte = bytes[index++];
            switch (byte & 0x60)
            {
            case 0x20:
                address[lowCount == 0 ? 0 : 3] = byte;
                break;
            case 0x60:
                EXPECT_LT(lowCount, lowBytes.size());
                if (lowCount < lowBytes.size())
                {
                    lowBytes[lowCount++] = byte;
                }
                break;
            case 0x40:
                if (lowCount == 2)
                {
                    EXPECT_TRUE(enhanced);
                    address[1] = lowBytes.front();
                }
                if (lowCount != 0)
                {
                    address[2] = lowBytes[lowCount - 1];
                }
                lowCount = 0;
                address[4] = byte;
                expanded.bytes.push_back(address.front());
                expanded.bytes.append(address.data() + (enhanced ? 1 : 2), enhanced ? 4 : 3);
                break;
            default:
                ADD_FAILURE() << "Invalid Tektronix address byte";
                break;
            }
        }
        EXPECT_EQ(0u, lowCount);
    }
    return expanded;
}

class TestTekStorageCapture : public TestTerminalCapture
{
protected:
    explicit TestTekStorageCapture(Gwstype type)
        : TestTerminalCapture(type), enhanced(type == GWSTYPE_TEK4014_ENHANCED) {}

    TerminalBytes readOutput() const
    {
        return expandTekGraphAddresses(TestTerminalCapture::readOutput().bytes, enhanced);
    }

private:
    const bool enhanced;
};
} // namespace terminal_test
