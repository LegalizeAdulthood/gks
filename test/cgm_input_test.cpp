#include <cgm/reader.h>

#include <cgm_input_fixture.h>
#include <gtest/gtest.h>

#include <memory>
#include <sstream>

namespace
{
std::string encodingName(const testing::TestParamInfo<cgm::Encoding> &parameter)
{
    return parameter.param == cgm::Encoding::Binary ? "Binary" : "ClearText";
}

class TestCgmReader : public testing::TestWithParam<cgm::Encoding>
{
protected:
    cgm_test::Metafile file{GetParam()};
};

TEST_P(TestCgmReader, decodesSignedCoordinatesAtNondefaultPrecision)
{
    file.add(3, 1, "VDCIntegerPrec -8388607 8388607", {0, 24});
    file.add(4, 1, "Line -258,0 100,250", {255, 254, 254, 0, 0, 0, 0, 0, 100, 0, 0, 250}, 6);
    std::istringstream stream(file.complete());
    const std::unique_ptr<cgm::MetafileReader> reader = cgm::createReader(stream, GetParam());
    std::optional<cgm::Element> element;

    do
    {
        element = reader->next();
    } while (element && !std::holds_alternative<cgm::IntegerPolyline>(*element));

    ASSERT_TRUE(element.has_value());
    const cgm::IntegerPolyline &line = std::get<cgm::IntegerPolyline>(*element);
    ASSERT_EQ(2u, line.points.size());
    EXPECT_EQ(-258, line.points.front().x);
    EXPECT_EQ(250, line.points.back().y);
}

TEST_P(TestCgmReader, rejectsATruncatedMetafile)
{
    std::istringstream stream(file.inPicture());
    const std::unique_ptr<cgm::MetafileReader> reader = cgm::createReader(stream, GetParam());

    try
    {
        while (reader->next())
        {
        }
        ADD_FAILURE() << "Expected a terminal read error";
    }
    catch (const cgm::ReadError &error)
    {
        EXPECT_EQ(cgm::ReadErrorKind::Truncated, error.kind);
    }
}

INSTANTIATE_TEST_SUITE_P(Encodings, TestCgmReader,
    testing::Values(cgm::Encoding::Binary, cgm::Encoding::ClearText), encodingName);
} // namespace
