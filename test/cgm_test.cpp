#include <cgm/cgm.h>

#include <gtest/gtest.h>

#include <sstream>

TEST(TestCgmPackage, linksThePublicWriterFactory)
{
    std::ostringstream stream;

    const std::unique_ptr<cgm::MetafileWriter> writer = cgm::create(stream, cgm::Encoding::Binary);

    EXPECT_NE(nullptr, writer);
}
