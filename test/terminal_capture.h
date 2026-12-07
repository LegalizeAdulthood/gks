#pragma once

#include <TestGKSOpen.h>
#include <error.h>
#include <gks/gkserror.h>
#include <gks/terminal_escapes.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <string>

namespace terminal_test
{
struct TerminalBytes
{
    std::string bytes;
};

inline bool operator==(const TerminalBytes &left, const TerminalBytes &right)
{
    return left.bytes == right.bytes;
}

inline void PrintTo(const TerminalBytes &value, std::ostream *output)
{
    *output << std::hex << std::setfill('0');
    for (unsigned char byte : value.bytes)
    {
        *output << " " << std::setw(2) << static_cast<unsigned int>(byte);
    }
}

inline Gint openPreserving(Gint wsId, Gwstype type, const Gconn *connection)
{
    const Gpreserveopen request{type, connection};
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    return gescape(GESC_TERMINAL_OPEN_PRESERVING, &input, 0, nullptr, nullptr);
}

class TestTerminalCapture : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    std::string path;

    explicit TestTerminalCapture(Gwstype type, bool preserve = false, std::string_view prefix = {})
        : type(type), preserve(preserve), prefix(prefix) {}

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        std::string testName = std::string{test->test_suite_name()} + "-" + test->name();
        std::replace(testName.begin(), testName.end(), '/', '-');
        path = "terminal-capture-" + testName + ".bin";
        const std::string connection = std::string{prefix} + path;
        const Gint status = preserve ? openPreserving(wsId, type, connection.c_str())
                                    : gopenws(wsId, connection.c_str(), type);
        ASSERT_EQ(GERROR_NONE, status);
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);

        TestGKSOpen::TearDown();
    }

    TerminalBytes readOutput() const
    {
        std::ifstream input(path, std::ios::binary);
        EXPECT_TRUE(input.is_open());
        return {{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
    }

private:
    Gwstype type;
    bool preserve;
    std::string prefix;
};
}
