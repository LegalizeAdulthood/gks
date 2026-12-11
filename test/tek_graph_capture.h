#pragma once

#include <terminal_capture.h>

#include <array>
#include <string>
#include <string_view>

namespace terminal_test
{
class TekAddressCapture
{
public:
    bool append(std::string_view bytes, std::size_t &offset, bool enhanced,
        std::string &expanded, bool requireSeed = false)
    {
        std::size_t index = offset;
        bool highY = false;
        bool highX = false;
        std::array<char, 2> lowBytes{};
        std::size_t lowCount = 0;
        while (index < bytes.size())
        {
            char byte = bytes[index++];
            if (byte == '\x1b' && index < bytes.size() && bytes[index] == '?')
            {
                byte = '\x7f';
                ++index;
            }
            if (byte < ' ')
            {
                break;
            }
            switch (byte & 0x60)
            {
            case 0x20:
                if (lowCount == 0)
                {
                    highY = true;
                    address[0] = byte;
                }
                else
                {
                    highX = true;
                    address[3] = byte;
                }
                break;
            case 0x60:
                if (lowCount == lowBytes.size() || highX)
                {
                    return false;
                }
                lowBytes[lowCount++] = byte;
                break;
            case 0x40:
                if (requireSeed && (!highX || !highY || lowCount != (enhanced ? 2u : 1u)))
                {
                    return false;
                }
                if (lowCount == 2)
                {
                    if (!enhanced)
                    {
                        return false;
                    }
                    address[1] = lowBytes.front();
                }
                if (lowCount != 0)
                {
                    address[2] = lowBytes[lowCount - 1];
                }
                address[4] = byte;
                expanded.push_back(address.front());
                expanded.append(address.data() + (enhanced ? 1 : 2), enhanced ? 4 : 3);
                offset = index;
                return true;
            default:
                return false;
            }
        }
        return false;
    }

private:
    std::array<char, 5> address{' ', '`', '`', ' ', '@'};
};

// Expand graph addresses so geometry tests can compare points and controls
// independently of how many address bytes the driver transmitted.
inline TerminalBytes expandTekGraphAddresses(std::string_view bytes, bool enhanced)
{
    TerminalBytes expanded;
    std::size_t index = 0;
    while (index < bytes.size())
    {
        const char command = bytes[index++];
        expanded.bytes.push_back(command);
        if (command == '\x1d')
        {
            TekAddressCapture addresses;
            while (addresses.append(bytes, index, enhanced, expanded.bytes))
            {
            }
        }
    }
    return expanded;
}

inline TerminalBytes expandTekNativeVectors(std::string_view bytes)
{
    TerminalBytes expanded;
    std::size_t index = 0;
    while (index < bytes.size())
    {
        const std::string_view command = bytes.substr(index, 3);
        if (command != "\x1bLF" && command != "\x1bLP")
        {
            expanded.bytes.push_back(bytes[index++]);
            continue;
        }

        TekAddressCapture addresses;
        std::size_t firstDraw = index + command.size();
        std::string seed;
        // Packed integer pairs used in extended mode have a different
        // grammar and pass through this 12-bit address decoder unchanged.
        if (!addresses.append(bytes, firstDraw, true, seed, true))
        {
            expanded.bytes.push_back(bytes[index++]);
            continue;
        }
        expanded.bytes.append(command).append(seed);
        index = firstDraw;
        if (command == "\x1bLP" && index < bytes.size() && bytes[index] == '0')
        {
            expanded.bytes.push_back(bytes[index++]);
        }
        while (bytes.substr(index, 3) == "\x1bLG")
        {
            index += 3;
            expanded.bytes.append("\x1bLG");
            if (!addresses.append(bytes, index, true, expanded.bytes))
            {
                ADD_FAILURE() << "Incomplete native Tektronix vector address";
                break;
            }
        }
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

class TestTekColorCapture : public TestTerminalCapture
{
protected:
    explicit TestTekColorCapture(Gwstype type, bool preserve = false, std::string_view prefix = {})
        : TestTerminalCapture(type, preserve, prefix) {}

    TerminalBytes readOutput() const
    {
        return expandTekNativeVectors(TestTerminalCapture::readOutput().bytes);
    }
};
} // namespace terminal_test
