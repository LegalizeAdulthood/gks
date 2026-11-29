#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/pdf_writer.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>

namespace
{
class TestPdf : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    void close()
    {
        if (active)
        {
            ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        const Gint status = gclosews(wsId);
        opened = false;
        ASSERT_EQ(GERROR_NONE, status);
    }

    std::string capture() const
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    void TearDown() override
    {
        if (opened)
        {
            close();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    const std::string path = std::string("gks-pdf-")
        + testing::UnitTest::GetInstance()->current_test_info()->name() + ".pdf";
    bool opened = false;
    bool active = false;
};

TEST_F(TestPdf, registersAsVectorOutput)
{
    Gwsclass type{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_PDF, &type));

    EXPECT_EQ(GVECTOR, type);
}

TEST_F(TestPdf, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_PDF, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestPdf, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint result = ginqnumavailinput(GWSTYPE_PDF, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestPdf, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestPdf, rejectsAnUnopenableFile)
{
    const std::string connection = path + "/missing.pdf";

    const Gint result = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
    opened = result == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}
TEST_F(TestPdf, writesTheBinaryPdfHeader)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_EQ(0u, capture().find("%PDF-1.4\n%\342\343\317\323\n"));
}

TEST(TestPdfWriter, recordsOffsetsAtTheStartOfEachObject)
{
    std::ostringstream bytes;
    gks::PdfWriter writer(bytes);
    const gks::PdfObject root = writer.reserveObject();
    const gks::PdfObject resource = writer.reserveObject();
    ASSERT_TRUE(writer.object(resource, "<< /Example (resource) >>"));
    ASSERT_TRUE(writer.object(root, "<< /Type /Catalog >>"));

    ASSERT_TRUE(writer.finish(root));

    const std::string file = bytes.str();
    const std::size_t xref = file.find("xref\n0 3\n");
    ASSERT_NE(std::string::npos, xref);
    EXPECT_NE(std::string::npos,
        file.find("startxref\n" + std::to_string(xref) + "\n%%EOF\n"));
    EXPECT_EQ("0000000000 65535 f \n", file.substr(xref + 9, 20));
    for (gks::PdfObject number : {root, resource})
    {
        const std::size_t entry = xref + 9 + 20 * number;
        const std::size_t offset = std::stoull(file.substr(entry, 10));
        const std::string marker = std::to_string(number) + " 0 obj\n";
        EXPECT_EQ(marker, file.substr(offset, marker.size()));
        EXPECT_EQ(" 00000 n \n", file.substr(entry + 10, 10));
    }
}

TEST(TestPdfWriter, countsOnlyTheRawStreamBytes)
{
    std::ostringstream bytes;
    gks::PdfWriter writer(bytes);
    const gks::PdfObject object = writer.reserveObject();
    constexpr char data[] = "\0\342\nendstream\n\377";
    const std::string payload(data, sizeof(data) - 1);

    ASSERT_TRUE(writer.streamObject(object, "/Example 1 ", payload));

    EXPECT_NE(std::string::npos, bytes.str().find("/Length "
        + std::to_string(payload.size()) + " >>\nstream\n" + payload + "\nendstream\n"));
}
} // namespace
