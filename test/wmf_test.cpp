#include <gks/gks.h>
#include <gks/gkserror.h>

#ifdef GKS_HAVE_WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <gks/wmf_writer.h>
#include <gks/wmf_objects.h>
#include <gks/wmf.h>
#endif

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include <TestGKSOpen.h>
#include <error.h>
#include <postscript_test_output.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
#ifndef GKS_HAVE_WIN32
TEST_F(TestGKSOpen, rejectsWmfWithoutTheWin32Feature)
{
    Gwsclass type{};

    const Gint status = ginqwsclass(GWSTYPE_WMF, &type);

    EXPECT_EQ(GERROR_INVALID_WSTYPE, status);
}
#else

constexpr std::uint16_t wmfEnd = 0;

std::uint16_t word(std::string_view bytes, std::size_t at)
{
    return static_cast<unsigned char>(bytes[at]) |
        (static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[at + 1])) << 8);
}

std::uint32_t dword(std::string_view bytes, std::size_t at)
{
    return word(bytes, at) | (static_cast<std::uint32_t>(word(bytes, at + 2)) << 16);
}

std::string_view standardPart(std::string_view bytes)
{
    if (bytes.size() >= 22 && dword(bytes, 0) == 0x9ac6cdd7)
    {
        bytes.remove_prefix(22);
    }
    return bytes;
}

struct DecodedRecord
{
    std::uint16_t function;
    std::string parameters;
};

void PrintTo(const DecodedRecord &record, std::ostream *output)
{
    *output << "WMF function " << record.function << " (" << record.parameters.size()
        << " parameter bytes)";
}

std::optional<std::vector<DecodedRecord>> decodeWmf(std::string_view bytes)
{
    bytes = standardPart(bytes);
    if (bytes.size() < 24 || word(bytes, 2) != 9 || dword(bytes, 6) * std::uint64_t{2} != bytes.size())
    {
        return std::nullopt;
    }

    std::vector<DecodedRecord> result;
    std::uint32_t largest = 0;
    for (std::size_t at = 18; at + 6 <= bytes.size();)
    {
        const std::uint32_t words = dword(bytes, at);
        const std::uint16_t function = word(bytes, at + 4);
        if (words < 3 || words > (bytes.size() - at) / 2)
        {
            return std::nullopt;
        }
        largest = std::max(largest, words);
        const std::size_t size = static_cast<std::size_t>(words) * 2;
        result.push_back({function, std::string(bytes.substr(at + 6, size - 6))});
        at += size;
        if (function == wmfEnd)
        {
            return words == 3 && at == bytes.size() && largest == dword(bytes, 12)
                ? std::optional<std::vector<DecodedRecord>>(std::move(result)) : std::nullopt;
        }
    }
    return std::nullopt;
}

std::vector<DecodedRecord> drawingRecords(std::string_view bytes, std::uint16_t function)
{
    std::optional<std::vector<DecodedRecord>> records = decodeWmf(bytes);
    if (!records)
    {
        ADD_FAILURE() << "Invalid WMF record stream";
        return {};
    }
    std::vector<DecodedRecord> selected;
    for (DecodedRecord &record : *records)
    {
        if (record.function == function)
        {
            selected.push_back(std::move(record));
        }
    }
    return selected;
}

class PlaybackSurface
{
public:
    explicit PlaybackSurface(int scale) : width(500 * scale), height(500 * scale)
    {
        dc = CreateCompatibleDC(nullptr);
        if (!dc)
        {
            return;
        }
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void *memory = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
        if (bitmap)
        {
            original = SelectObject(dc, bitmap);
        }
        if (original)
        {
            pixels = static_cast<const std::uint32_t *>(memory);
            PatBlt(dc, 0, 0, width, height, WHITENESS);
        }
    }

    PlaybackSurface(const PlaybackSurface &) = delete;
    PlaybackSurface &operator=(const PlaybackSurface &) = delete;

    ~PlaybackSurface()
    {
        if (original)
        {
            SelectObject(dc, original);
        }
        if (bitmap)
        {
            DeleteObject(bitmap);
        }
        if (dc)
        {
            DeleteDC(dc);
        }
    }

    bool play(std::string_view file)
    {
        if (!pixels)
        {
            return false;
        }
        const std::string_view bytes = standardPart(file);
        HMETAFILE picture = SetMetaFileBitsEx(static_cast<UINT>(bytes.size()),
            reinterpret_cast<const BYTE *>(bytes.data()));
        if (!picture)
        {
            return false;
        }

        const bool played = SetMapMode(dc, MM_ANISOTROPIC) != 0
            && SetWindowExtEx(dc, 500, 500, nullptr)
            && SetViewportExtEx(dc, width, height, nullptr)
            && PlayMetaFile(dc, picture) && GdiFlush();
        DeleteMetaFile(picture);
        return played;
    }

    COLORREF pixel(int x, int y) const
    {
        const std::uint32_t value = pixels[static_cast<std::size_t>(y) * width + x];
        return RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
    }

private:
    int width;
    int height;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ original = nullptr;
    const std::uint32_t *pixels = nullptr;
};

class GdiPlusSession
{
public:
    GdiPlusSession()
    {
        const Gdiplus::GdiplusStartupInput input;
        status = Gdiplus::GdiplusStartup(&token, &input, nullptr);
    }

    GdiPlusSession(const GdiPlusSession &) = delete;
    GdiPlusSession &operator=(const GdiPlusSession &) = delete;

    ~GdiPlusSession()
    {
        if (status == Gdiplus::Ok)
        {
            Gdiplus::GdiplusShutdown(token);
        }
    }

    Gdiplus::Status status;

private:
    ULONG_PTR token = 0;
};

class TestWmf : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_WMF);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void openWithOutput(gks::FileFrameFactory nextFrame = {})
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openWmfOutput(std::make_unique<postscript_test::ScriptedOutput>(outputState),
                std::move(nextFrame));
        });
        const Gint status = gopenws(wsId, path.c_str(), GWSTYPE_WMF);
        gks::setWorkstationFactoryForTest({});
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void line(Gpoint first, Gpoint last)
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void selectNativeText()
    {
        Gtxfp font{109, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.075f));
    }

    void pattern(std::initializer_list<Gint> colors)
    {
        std::vector<Gint> indices(colors);
        Gptbundl tile{{static_cast<Guint>(indices.size()), 1}, indices.data()};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, indices.size(), &tile));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
        Gpoint dimensions{0.25f, 0.125f};
        Gpoint reference{0.125f, 0.25f};
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&dimensions));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    }

    void fill(Gflinter interior)
    {
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(interior));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.5f, 0.5f},
            {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(5, points));
    }

    void viewport(Glimit bounds)
    {
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &bounds));
    }

    std::string successor() const { return path.substr(0, path.size() - 4) + "-2.wmf"; }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint closeResult()
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        const Gint status = gclosews(wsId);
        opened = false;
        return status;
    }

    void close()
    {
        ASSERT_EQ(GERROR_NONE, closeResult());
    }

    static std::string capture(const std::string &name)
    {
        std::ifstream file(name, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    std::string capture() const { return capture(path); }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (opened)
        {
            close();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        std::filesystem::remove(successor(), error);
        TestGKSOpen::TearDown();
    }

    static std::string fixtureName()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        for (char &letter : name)
        {
            if (letter == '/')
            {
                letter = '-';
            }
        }
        return "gks-wmf-" + name + ".wmf";
    }

    static constexpr Gint wsId = 42;
    const std::string path = fixtureName();
    bool opened = false;
    postscript_test::OutputState outputState;
    unsigned successorAttempts = 0;
};

TEST_F(TestWmf, registersAsVectorOutput)
{
    Gwsclass type{};

    const Gint status = ginqwsclass(GWSTYPE_WMF, &type);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GVECTOR, type);
}

TEST_F(TestWmf, registersAsOutputOnly)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_WMF, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestWmf, rejectsInputDeviceInquiries)
{
    Gnumdev devices{};

    const Gint status = ginqnumavailinput(GWSTYPE_WMF, &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestWmf, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST_F(TestWmf, rejectsAnUnopenableFilename)
{
    const std::string missing = path + "/missing.wmf";

    const Gint status = gopenws(wsId, missing.c_str(), GWSTYPE_WMF);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
TEST_F(TestWmf, closesAnUnusedFileWithAValidRecordStream)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    const std::string file = capture();
    const std::optional<std::vector<DecodedRecord>> records = decodeWmf(file);
    ASSERT_TRUE(records);
    ASSERT_FALSE(records->empty());
    EXPECT_EQ(wmfEnd, records->back().function);
}

TEST(TestWmfWriter, countsWordAlignmentInTheLargestRecord)
{
    gks::WmfWriter writer;

    ASSERT_TRUE(writer.append(META_TEXTOUT, std::string_view("abc", 3)));
    const std::optional<std::string> bytes = writer.finish();

    ASSERT_TRUE(bytes);
    const std::optional<std::vector<DecodedRecord>> records = decodeWmf(*bytes);
    ASSERT_TRUE(records);
    ASSERT_EQ(2u, records->size());
    EXPECT_EQ(std::string("abc\0", 4), records->front().parameters);
    EXPECT_EQ(5u, dword(*bytes, 12));
}

TEST(TestWmfWriter, rejectsAWrappedWordCount)
{
    constexpr std::uint64_t maxBytes = std::uint64_t{std::numeric_limits<std::uint32_t>::max()} * 2;

    const bool fits = gks::WmfWriter::fitsRecord(0, maxBytes);

    EXPECT_FALSE(fits);
}

TEST(TestWmfWriter, matchesTheStandardHeaderLayoutProducedByGdi)
{
    HDC dc = CreateMetaFileW(nullptr);
    ASSERT_NE(nullptr, dc);
    const BOOL moved = MoveToEx(dc, 10, 11, nullptr);
    const BOOL drawn = LineTo(dc, 20, 21);
    HMETAFILE metafile = CloseMetaFile(dc);
    ASSERT_NE(nullptr, metafile);
    const UINT size = GetMetaFileBitsEx(metafile, 0, nullptr);
    std::string native(size, '\0');
    const UINT copied = GetMetaFileBitsEx(metafile, size, native.data());
    EXPECT_TRUE(DeleteMetaFile(metafile));
    ASSERT_TRUE(moved && drawn);
    ASSERT_EQ(size, copied);
    ASSERT_GE(size, 24u);
    gks::WmfWriter writer;

    const std::optional<std::string> generated = writer.finish();

    ASSERT_TRUE(generated);
    EXPECT_EQ(word(native, 0), word(*generated, 0));
    EXPECT_EQ(word(native, 2), word(*generated, 2));
    EXPECT_EQ(0x0300, word(*generated, 4));
    EXPECT_EQ(size / 2, dword(native, 6));
}
TEST_F(TestWmf, writesThePlaceableExtentAndChecksum)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    const std::string file = capture();
    ASSERT_GE(file.size(), 46u);
    EXPECT_EQ(0x9ac6cdd7u, dword(file, 0));
    EXPECT_EQ(500u, word(file, 10));
    EXPECT_EQ(500u, word(file, 12));
    EXPECT_EQ(75u, word(file, 14));
    std::uint16_t checksum = 0;
    for (std::size_t at = 0; at < 20; at += 2)
    {
        checksum ^= word(file, at);
    }
    EXPECT_EQ(checksum, word(file, 20));
}

TEST_F(TestWmf, loadsTheStandardPayloadWithoutThePlaceablePrefix)
{
    ASSERT_NO_FATAL_FAILURE(open());
    close();
    const std::string bytes = capture();
    ASSERT_GE(bytes.size(), 46u);
    const std::string_view standard = standardPart(bytes);

    HMETAFILE metafile = SetMetaFileBitsEx(static_cast<UINT>(standard.size()),
        reinterpret_cast<const BYTE *>(standard.data()));

    ASSERT_NE(nullptr, metafile);
    EXPECT_TRUE(DeleteMetaFile(metafile));
    EXPECT_EQ(bytes.size() - 22, dword(standard, 6) * 2u);
}
TEST_F(TestWmf, commitsOneFileForEachNonemptyFrame)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.5f, 0.25f}, {0.75f, 0.25f}));
    close();

    const std::vector<DecodedRecord> first = drawingRecords(capture(), META_POLYLINE);
    const std::vector<DecodedRecord> second = drawingRecords(capture(successor()), META_POLYLINE);
    ASSERT_EQ(1u, first.size());
    ASSERT_EQ(1u, second.size());
    EXPECT_EQ(125u, word(first.front().parameters, 2));
    EXPECT_EQ(250u, word(second.front().parameters, 2));
}

TEST_F(TestWmf, keepsTheFirstFilenameAcrossEmptyClears)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(1u, drawingRecords(capture(), META_POLYLINE).size());
    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestWmf, doesNotWriteAnEmptySuccessorOnClose)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));

    close();

    EXPECT_FALSE(std::filesystem::exists(successor()));
}
TEST_F(TestWmf, mapsTheWindowIntoTheSelectedViewport)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_NO_FATAL_FAILURE(viewport({10.25f, 110.25f, 20.5f, 120.5f}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::vector<DecodedRecord> lines = drawingRecords(capture(), META_POLYLINE);
    ASSERT_EQ(1u, lines.size());
    EXPECT_EQ(10u, word(lines.front().parameters, 2));
    EXPECT_EQ(480u, word(lines.front().parameters, 4));
    EXPECT_EQ(110u, word(lines.front().parameters, 6));
    EXPECT_EQ(380u, word(lines.front().parameters, 8));
}

TEST_F(TestWmf, reportsItsPlaceableDisplayExtent)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_WMF, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_EQ(501, size.raster.x);
    EXPECT_EQ(501, size.raster.y);
    EXPECT_NEAR(500.0 * 0.0254 / 75, size.device.x, 1e-6);
}

TEST_F(TestWmf, clipsBeforeNarrowingAnOversizedLine)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({-1000, 0.5f}, {1000, 0.5f}));
    close();

    const std::vector<DecodedRecord> lines = drawingRecords(capture(), META_POLYLINE);
    ASSERT_EQ(1u, lines.size());
    const std::string &path = lines.front().parameters;
    EXPECT_LE(static_cast<std::int16_t>(word(path, 2)), 0);
    EXPECT_GE(static_cast<std::int16_t>(word(path, 6)), 500);
}

TEST_F(TestWmf, writesScalableLogicalMappingRecords)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    const std::string bytes = capture();
    const std::vector<DecodedRecord> mode = drawingRecords(bytes, META_SETMAPMODE);
    const std::vector<DecodedRecord> extent = drawingRecords(bytes, META_SETWINDOWEXT);
    ASSERT_EQ(1u, mode.size());
    ASSERT_EQ(1u, extent.size());
    EXPECT_EQ(MM_ANISOTROPIC, word(mode.front().parameters, 0));
    EXPECT_EQ(500u, word(extent.front().parameters, 0));
    EXPECT_EQ(500u, word(extent.front().parameters, 2));
}
TEST_F(TestWmf, reusesAnUnchangedPen)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_EQ(1u, drawingRecords(file, META_CREATEPENINDIRECT).size());
    EXPECT_EQ(1u, drawingRecords(file, META_SELECTOBJECT).size());
    EXPECT_EQ(1u, word(standardPart(file), 10));
}

TEST(TestWmfObjects, retainsSavedPensUntilRestoringTheirScope)
{
    gks::WmfWriter writer;
    gks::WmfObjects objects;
    using Kind = gks::WmfObjectKind;
    ASSERT_TRUE(objects.select(writer, Kind::Pen, META_CREATEPENINDIRECT, "black1"));
    objects.save(writer);

    ASSERT_TRUE(objects.select(writer, Kind::Pen, META_CREATEPENINDIRECT, "blue22"));
    objects.restore(writer);
    ASSERT_TRUE(objects.select(writer, Kind::Pen, META_CREATEPENINDIRECT, "green3"));
    const std::optional<std::string> bytes = writer.finish(objects.capacity());

    ASSERT_TRUE(bytes);
    EXPECT_EQ(2u, objects.capacity());
    const std::vector<DecodedRecord> selections = drawingRecords(*bytes, META_SELECTOBJECT);
    const std::vector<DecodedRecord> deletions = drawingRecords(*bytes, META_DELETEOBJECT);
    ASSERT_EQ(3u, selections.size());
    ASSERT_EQ(2u, deletions.size());
    EXPECT_EQ(1u, word(deletions[0].parameters, 0));
    EXPECT_EQ(0u, word(deletions[1].parameters, 0));
    EXPECT_EQ(1u, word(selections[2].parameters, 0));
}
TEST_F(TestWmf, widensTheClipThroughARestore)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Glimit narrow{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &narrow));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));

    ASSERT_EQ(GERROR_NONE, gsetclip(GNOCLIP));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> clips = drawingRecords(file, META_INTERSECTCLIPRECT);
    ASSERT_EQ(2u, clips.size());
    EXPECT_EQ(476u, word(clips[0].parameters, 0));
    EXPECT_EQ(76u, word(clips[0].parameters, 2));
    EXPECT_EQ(425u, word(clips[0].parameters, 4));
    EXPECT_EQ(25u, word(clips[0].parameters, 6));
    EXPECT_EQ(101u, word(clips[1].parameters, 2));
    EXPECT_EQ(2u, drawingRecords(file, META_RESTOREDC).size());
}

TEST_F(TestWmf, reusesAnUnchangedClipScope)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(1u, drawingRecords(capture(), META_INTERSECTCLIPRECT).size());
}

TEST_F(TestWmf, skipsAStrokeOutsideItsClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.5f, 2}, {2, 0.5f}));
    close();

    EXPECT_TRUE(drawingRecords(capture(), META_POLYLINE).empty());
}
TEST_F(TestWmf, realizesChangedRepresentationsForTheSameIndex)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::vector<DecodedRecord> pens = drawingRecords(capture(), META_CREATEPENINDIRECT);
    ASSERT_EQ(2u, pens.size());
    EXPECT_EQ(RGB(255, 0, 0), dword(pens[0].parameters, 6));
    EXPECT_EQ(RGB(0, 0, 255), dword(pens[1].parameters, 6));
}

TEST_F(TestWmf, reportsRealizedGrayscale)
{
    ASSERT_NO_FATAL_FAILURE(open("gray:"));
    Gcobundl color{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &color));

    EXPECT_FLOAT_EQ(0.30f, color.red);
    EXPECT_FLOAT_EQ(color.red, color.green);
    EXPECT_FLOAT_EQ(color.red, color.blue);
}

TEST_F(TestWmf, paintsColorZeroOverTheFrameExtent)
{
    ASSERT_NO_FATAL_FAILURE(open("gray:"));
    ASSERT_NO_FATAL_FAILURE(activate());
    Gcobundl blue{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &blue));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> brush = drawingRecords(file, META_CREATEBRUSHINDIRECT);
    const std::vector<DecodedRecord> background = drawingRecords(file, META_RECTANGLE);
    ASSERT_EQ(1u, brush.size());
    ASSERT_EQ(1u, background.size());
    EXPECT_EQ(RGB(28, 28, 28), dword(brush.front().parameters, 2));
    EXPECT_EQ(501u, word(background.front().parameters, 0));
    EXPECT_EQ(501u, word(background.front().parameters, 2));
}
TEST_F(TestWmf, recordsWidthScaledGksDashes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));

    ASSERT_NO_FATAL_FAILURE(line({0.1f, 0.25f}, {0.8f, 0.25f}));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> lines = drawingRecords(file, META_POLYLINE);
    const std::vector<DecodedRecord> pens = drawingRecords(file, META_CREATEPENINDIRECT);
    ASSERT_GE(lines.size(), 2u);
    ASSERT_EQ(1u, pens.size());
    EXPECT_EQ(2u, word(pens.front().parameters, 2));
    EXPECT_EQ(10u, word(lines[0].parameters, 2));
    EXPECT_EQ(26u, word(lines[0].parameters, 6));
    EXPECT_EQ(36u, word(lines[1].parameters, 2));
}

TEST_F(TestWmf, preservesDashPhaseWhenClippingTheStart)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));

    ASSERT_NO_FATAL_FAILURE(line({-0.1f, 0.25f}, {0.8f, 0.25f}));
    close();

    const std::vector<DecodedRecord> lines = drawingRecords(capture(), META_POLYLINE);
    ASSERT_FALSE(lines.empty());
    EXPECT_EQ(3u, word(lines[0].parameters, 2));
    EXPECT_EQ(11u, word(lines[0].parameters, 6));
}

TEST_F(TestWmf, splitsARecordAtASharedEndpoint)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    std::vector<Gpoint> points(65536);
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        points[i] = {i % 2 ? 0.75f : 0.25f, 0.5f};
    }

    ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(points.size()), points.data()));
    close();

    const std::vector<DecodedRecord> lines = drawingRecords(capture(), META_POLYLINE);
    ASSERT_EQ(2u, lines.size());
    EXPECT_EQ(65535u, word(lines[0].parameters, 0));
    EXPECT_EQ(2u, word(lines[1].parameters, 0));
    EXPECT_EQ(word(lines[0].parameters, 2 + 65534 * 4), word(lines[1].parameters, 2));
}
TEST_F(TestWmf, recordsCircleMarkersAsEllipses)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint center[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, center));
    close();

    const std::vector<DecodedRecord> marks = drawingRecords(capture(), META_ELLIPSE);
    ASSERT_EQ(1u, marks.size());
    const std::string &box = marks.front().parameters;
    EXPECT_EQ(100u, word(box, 2) + word(box, 6));
    EXPECT_EQ(900u, word(box, 0) + word(box, 4));
}

TEST_F(TestWmf, rotatesCrossMarkerAxesWithTheirSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    const Gfloat rotation[2][3]{{0, 1, 1}, {-1, 0, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, rotation));
    Gpoint center[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, center));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    close();

    const std::vector<DecodedRecord> axes = drawingRecords(capture(), META_POLYLINE);
    ASSERT_EQ(2u, axes.size());
    EXPECT_EQ(word(axes[0].parameters, 2), word(axes[0].parameters, 6));
    EXPECT_NE(word(axes[0].parameters, 4), word(axes[0].parameters, 8));
}

TEST_F(TestWmf, restoresTheOriginalPenAfterAMarker)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(4));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    Gpoint center[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, center));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::vector<DecodedRecord> pens = drawingRecords(capture(), META_CREATEPENINDIRECT);
    ASSERT_EQ(2u, pens.size());
    EXPECT_EQ(PS_SOLID, word(pens[0].parameters, 0));
    EXPECT_EQ(PS_NULL, word(pens[1].parameters, 0));
}
TEST_F(TestWmf, fillsAConcavePolygonWithTheAlternateRule)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));

    ASSERT_NO_FATAL_FAILURE(fill(GSOLID));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> mode = drawingRecords(file, META_SETPOLYFILLMODE);
    const std::vector<DecodedRecord> polygon = drawingRecords(file, META_POLYGON);
    ASSERT_EQ(1u, mode.size());
    ASSERT_EQ(1u, polygon.size());
    EXPECT_EQ(ALTERNATE, word(mode.front().parameters, 0));
    EXPECT_EQ(5u, word(polygon.front().parameters, 0));
}

TEST_F(TestWmf, closesAHollowContour)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(4));

    ASSERT_NO_FATAL_FAILURE(fill(GHOLLOW));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> paths = drawingRecords(file, META_POLYLINE);
    ASSERT_EQ(1u, paths.size());
    const std::string &points = paths.front().parameters;
    EXPECT_EQ(6u, word(points, 0));
    EXPECT_EQ(dword(points, 2), dword(points, 22));
    EXPECT_TRUE(drawingRecords(file, META_POLYGON).empty());
}
TEST_F(TestWmf, recordsAUniformIndexedTileAsANativeDibBrush)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(pattern({4}));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> brushes = drawingRecords(file, META_DIBCREATEPATTERNBRUSH);
    ASSERT_EQ(1u, brushes.size());
    const std::string &dib = brushes.front().parameters;
    ASSERT_GE(dib.size(), 48u);
    EXPECT_EQ(DIB_RGB_COLORS, word(dib, 2));
    EXPECT_EQ(40u, dword(dib, 4));
    EXPECT_EQ(1u, dword(dib, 8));
    EXPECT_EQ(255, static_cast<unsigned char>(dib[44]));
    EXPECT_EQ(1u, drawingRecords(file, META_POLYGON).size());
}

TEST_F(TestWmf, placesPatternRunsUsingTheGksReferenceAndBasis)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(pattern({2, 4}));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    EXPECT_TRUE(drawingRecords(file, META_DIBCREATEPATTERNBRUSH).empty());
    const std::vector<DecodedRecord> runs = drawingRecords(file, META_PATBLT);
    EXPECT_TRUE(std::any_of(runs.begin(), runs.end(), [](const DecodedRecord &run)
    {
        return dword(run.parameters, 0) == PATCOPY && word(run.parameters, 4) == 1
            && word(run.parameters, 6) == 12 && word(run.parameters, 8) == 425
            && word(run.parameters, 10) == 25;
    }));
}

TEST_F(TestWmf, reflectsAnIndexedPatternWithItsSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(pattern({2, 4}));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    const Gfloat reflect[2][3]{{-1, 0, 1}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, reflect));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    close();

    const std::vector<DecodedRecord> runs = drawingRecords(capture(), META_PATBLT);
    EXPECT_TRUE(std::any_of(runs.begin(), runs.end(), [](const DecodedRecord &run)
    {
        return dword(run.parameters, 0) == PATCOPY && word(run.parameters, 4) == 1
            && word(run.parameters, 6) == 12 && word(run.parameters, 8) == 425
            && word(run.parameters, 10) == 63;
    }));
}
TEST_F(TestWmf, recordsGksHatchesAsClippedStrokes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(-6));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(4));

    ASSERT_NO_FATAL_FAILURE(fill(GHATCH));
    close();

    const std::string file = capture();
    EXPECT_GT(drawingRecords(file, META_POLYLINE).size(), 1u);
    EXPECT_EQ(1u, drawingRecords(file, META_INTERSECTCLIPRECT).size());
    const std::vector<DecodedRecord> pens = drawingRecords(file, META_CREATEPENINDIRECT);
    ASSERT_EQ(1u, pens.size());
    EXPECT_EQ(RGB(0, 0, 255), dword(pens.front().parameters, 6));
}
TEST_F(TestWmf, recordsStringPrecisionTextWithItsFont)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint first{0.125f, 0.5f};
    Gpoint second{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&first, "GKS"));
    ASSERT_EQ(GERROR_NONE, gtext(&second, "WMF"));
    close();

    const std::string file = capture();
    const std::vector<DecodedRecord> texts = drawingRecords(file, META_EXTTEXTOUT);
    ASSERT_EQ(2u, texts.size());
    EXPECT_EQ(1u, drawingRecords(file, META_CREATEFONTINDIRECT).size());
    EXPECT_EQ(250u, word(texts[0].parameters, 0));
    EXPECT_EQ(63u, word(texts[0].parameters, 2));
    EXPECT_EQ(3u, word(texts[0].parameters, 4));
    EXPECT_EQ("GKS", texts[0].parameters.substr(8, 3));
}

TEST_F(TestWmf, measuresTheSameNativeFontForExtentInquiries)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint anchor{0.5f, 0.5f};
    Gextent narrow{};
    Gextent wide{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "I", &narrow));
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "IIII", &wide));

    const Gfloat advance = narrow.concat.x - anchor.x;
    EXPECT_GT(advance, 0);
    EXPECT_NEAR(advance * 4, wide.concat.x - anchor.x, 0.005f);
}

TEST_F(TestWmf, releasesItsMemoryDcAndSelectedFontOnClose)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint anchor{0.125f, 0.5f};
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "GDI"));
    close();

    EXPECT_EQ(before, GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
}
TEST_F(TestWmf, encodesAccentBytesAndPadsOddLengthText)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint point{0.125f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "A\351X"));
    close();

    const std::vector<DecodedRecord> strings = drawingRecords(capture(), META_EXTTEXTOUT);
    ASSERT_EQ(1u, strings.size());
    EXPECT_EQ(3u, word(strings[0].parameters, 4));
    EXPECT_EQ(std::string("A\351X\0", 4), strings[0].parameters.substr(8));
}

TEST_F(TestWmf, usesStrokesForUnsupportedTextPaths)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    Gpoint point{0.125f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "WMF"));
    close();

    const std::string file = capture();
    EXPECT_TRUE(drawingRecords(file, META_EXTTEXTOUT).empty());
    EXPECT_FALSE(drawingRecords(file, META_POLYLINE).empty());
}

TEST_F(TestWmf, keepsUnsupportedControlBytesOutOfNativeText)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint point{0.125f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "A\001B"));
    close();

    const std::string file = capture();
    EXPECT_TRUE(drawingRecords(file, META_EXTTEXTOUT).empty());
    EXPECT_FALSE(drawingRecords(file, META_POLYLINE).empty());
}
TEST_F(TestWmf, writesAnAlignedBottomUpDibForTheSourceGrid)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim size{3, 2};
    Gint colors[]{2, 3, 4, 0, 1, 7};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    const std::vector<DecodedRecord> images = drawingRecords(capture(), META_STRETCHDIB);
    ASSERT_EQ(1u, images.size());
    const std::string &data = images[0].parameters;
    ASSERT_EQ(86u, data.size());
    EXPECT_EQ(SRCCOPY, dword(data, 0));
    EXPECT_EQ(2u, word(data, 6));
    EXPECT_EQ(3u, word(data, 8));
    EXPECT_EQ(50u, word(data, 14));
    EXPECT_EQ(50u, word(data, 16));
    EXPECT_EQ(24u, dword(data, 42));
    const char bottom[] = "\377\377\377\0\0\0\0\377\377\0\0\0";
    const char top[] = "\0\0\377\0\377\0\377\0\0\0\0\0";
    EXPECT_EQ(std::string(bottom, 12) + std::string(top, 12), data.substr(62));
}

struct CellDirection
{
    const char *name;
    Grect corners;
    unsigned firstColorOffset;
};

void PrintTo(const CellDirection &direction, std::ostream *output)
{
    *output << direction.name << " (red BGR starts at " << direction.firstColorOffset << ')';
}

class TestWmfCellDirection : public TestWmf, public testing::WithParamInterface<CellDirection> {};

TEST_P(TestWmfCellDirection, placesTheFirstSampleAlongBothDirectedAxes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners = GetParam().corners;
    Gidim size{2, 2};
    Gint colors[]{2, 3, 4, 1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    const std::vector<DecodedRecord> images = drawingRecords(capture(), META_STRETCHDIB);
    ASSERT_EQ(1u, images.size());
    const std::string &data = images.front().parameters;
    EXPECT_EQ(425u, word(data, 18));
    EXPECT_EQ(25u, word(data, 20));
    EXPECT_EQ(std::string("\0\0\377", 3), data.substr(62 + GetParam().firstColorOffset, 3));
}

INSTANTIATE_TEST_SUITE_P(DirectedCells, TestWmfCellDirection, testing::Values(
    CellDirection{"Forward", {{0.25f, 0.75f}, {0.75f, 0.25f}}, 8},
    CellDirection{"ReflectedX", {{0.75f, 0.75f}, {0.25f, 0.25f}}, 11},
    CellDirection{"ReflectedY", {{0.25f, 0.25f}, {0.75f, 0.75f}}, 0},
    CellDirection{"ReflectedBoth", {{0.75f, 0.25f}, {0.25f, 0.75f}}, 3}),
    [](const testing::TestParamInfo<CellDirection> &info) { return info.param.name; });

TEST_F(TestWmf, clipsTheDibWithoutResamplingItsSourceGrid)
{
    const std::string connection = "gray:" + path;
    std::unique_ptr<gks::Workstation> device = gks::openWmf(connection.c_str());
    ASSERT_TRUE(device);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray array{{{0, 1}, {1, 0}}, {2, 1}, 3, {2, 4, 7}, Glimit{0.25f, 0.75f, 0, 1}};

    device->cellArray(array, transform);
    ASSERT_TRUE(device->close());

    const std::string file = capture();
    const std::vector<DecodedRecord> clips = drawingRecords(file, META_INTERSECTCLIPRECT);
    const std::vector<DecodedRecord> images = drawingRecords(file, META_STRETCHDIB);
    ASSERT_EQ(1u, clips.size());
    ASSERT_EQ(1u, images.size());
    EXPECT_EQ(25u, word(clips[0].parameters, 6));
    EXPECT_EQ(2u, word(images[0].parameters, 8));
    EXPECT_EQ(std::string("\115\115\115\034\034\034\0\0", 8), images[0].parameters.substr(62));
}

TEST_F(TestWmf, rejectsOversizedSourceDimensionsWithoutWrapping)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    Grect corners{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim size{32768, 1};
    std::vector<Gint> colors(32768, 2);

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors.data()));
    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}
TEST_F(TestWmf, dropsInvisibleSegmentObjectsOnRegeneration)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(pattern({4}));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_TRUE(drawingRecords(capture(), META_DIBCREATEPATTERNBRUSH).empty());
    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestWmf, replaysAChangedColorOnlyInThePendingFrame)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    const std::string committed = capture();
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    close();

    EXPECT_EQ(committed, capture());
    const std::vector<DecodedRecord> pens = drawingRecords(capture(successor()), META_CREATEPENINDIRECT);
    ASSERT_EQ(1u, pens.size());
    EXPECT_EQ(RGB(0, 0, 255), dword(pens[0].parameters, 6));
}
TEST_F(TestWmf, reportsAFailedFlushFromAnUpdate)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failFlush = true;

    const Gint status = gupdatews(wsId, GPOSTPONE);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());
}

TEST_F(TestWmf, latchesAPartialFrameWrite)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    outputState.remaining = 35;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));
    const std::string partial = outputState.bytes;
    outputState.remaining = 10000;

    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ(partial, outputState.bytes);
    EXPECT_TRUE(outputState.closed);
}

TEST_F(TestWmf, reportsTheSinkCloseFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failClose = true;

    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

TEST_F(TestWmf, attemptsAFailedSuccessorOnlyOnce)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput([this]([[maybe_unused]] unsigned number)
    {
        ++successorAttempts;
        return std::unique_ptr<gks::FileOutput>{};
    }));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));

    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ(1u, successorAttempts);
}

TEST_F(TestWmf, preservesAnExistingSuccessorFile)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    {
        std::ofstream existing(successor(), std::ios::binary);
        ASSERT_TRUE(existing << "other frame");
    }

    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ("other frame", capture(successor()));
}
TEST_F(TestWmf, paintsAnExplicitBackgroundOnAnUnusedConnection)
{
    ASSERT_NO_FATAL_FAILURE(open());
    Gcobundl magenta{1, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &magenta));

    close();

    PlaybackSurface target(1);
    ASSERT_TRUE(target.play(capture()));
    EXPECT_EQ(RGB(255, 0, 255), target.pixel(250, 250));
}

class TestWmfPlayback : public TestWmf, public testing::WithParamInterface<int> {};

TEST_P(TestWmfPlayback, playsDirectedCellSamplesAtTheDestinationScale)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Grect corners{{0.75f, 0.25f}, {0.25f, 0.75f}};
    Gidim size{2, 2};
    Gint colors[]{2, 3, 4, 1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    const int scale = GetParam();
    PlaybackSurface target(scale);
    ASSERT_TRUE(target.play(capture()));
    EXPECT_EQ(RGB(255, 0, 0), target.pixel(scale * 325, scale * 325));
    EXPECT_EQ(RGB(0, 255, 0), target.pixel(scale * 175, scale * 325));
    EXPECT_EQ(RGB(0, 0, 255), target.pixel(scale * 325, scale * 175));
    EXPECT_EQ(RGB(0, 0, 0), target.pixel(scale * 175, scale * 175));
}

TEST_P(TestWmfPlayback, preservesMulticolorPatternPhaseWhenScaled)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(pattern({2, 4}));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const int scale = GetParam();
    PlaybackSurface target(scale);
    ASSERT_TRUE(target.play(capture()));
    EXPECT_EQ(RGB(0, 0, 255), target.pixel(scale * 140, scale * 350));
    EXPECT_EQ(RGB(255, 0, 0), target.pixel(scale * 205, scale * 350));
}

TEST_P(TestWmfPlayback, playsAUniformNativePatternBrushAtEitherScale)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(pattern({4}));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const int scale = GetParam();
    PlaybackSurface target(scale);
    ASSERT_TRUE(target.play(capture()));
    EXPECT_EQ(RGB(0, 0, 255), target.pixel(scale * 140, scale * 350));
}

INSTANTIATE_TEST_SUITE_P(Scales, TestWmfPlayback, testing::Values(1, 2));

TEST_F(TestWmf, playsTheInclusiveGksClipEdges)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit clip{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    Gpoint points[]{{-1, -1}, {2, -1}, {2, 2}, {-1, 2}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, points));
    close();

    PlaybackSurface target(1);
    ASSERT_TRUE(target.play(capture()));
    EXPECT_EQ(RGB(255, 255, 255), target.pixel(124, 250));
    EXPECT_EQ(RGB(255, 0, 0), target.pixel(125, 250));
    EXPECT_EQ(RGB(255, 0, 0), target.pixel(375, 250));
    EXPECT_EQ(RGB(255, 255, 255), target.pixel(376, 250));
}

TEST_F(TestWmf, playsNativeTextNearItsRecordedBaseline)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint anchor{0.125f, 0.85f};

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "WMF"));
    close();

    PlaybackSurface target(1);
    ASSERT_TRUE(target.play(capture()));
    unsigned dark = 0;
    for (int y = 37; y < 75; ++y)
    {
        for (int x = 62; x < 175; ++x)
        {
            dark += target.pixel(x, y) == RGB(0, 0, 0);
        }
    }
    EXPECT_GT(dark, 10u);
}

TEST_F(TestWmf, usesOnlyDefinedObjectSlotsInAMixedFrame)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.1f, 0.1f}, {0.9f, 0.1f}));
    ASSERT_NO_FATAL_FAILURE(pattern({4}));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_NO_FATAL_FAILURE(selectNativeText());
    Gpoint anchor{0.1f, 0.9f};

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "WMF"));
    close();

    const std::string bytes = capture();
    const std::optional<std::vector<DecodedRecord>> records = decodeWmf(bytes);
    ASSERT_TRUE(records);
    std::vector<bool> defined(word(standardPart(bytes), 10));
    for (const DecodedRecord &record : *records)
    {
        switch (record.function)
        {
        case META_CREATEPENINDIRECT:
        case META_CREATEBRUSHINDIRECT:
        case META_DIBCREATEPATTERNBRUSH:
        case META_CREATEFONTINDIRECT:
        {
            const std::vector<bool>::iterator free = std::find(defined.begin(), defined.end(), false);
            ASSERT_NE(defined.end(), free);
            *free = true;
            break;
        }
        case META_SELECTOBJECT:
        case META_DELETEOBJECT:
        {
            ASSERT_GE(record.parameters.size(), 2u);
            const std::size_t index = word(record.parameters, 0);
            ASSERT_LT(index, defined.size());
            ASSERT_TRUE(defined[index]);
            if (record.function == META_DELETEOBJECT)
            {
                defined[index] = false;
            }
            break;
        }
        }
    }
}

TEST_F(TestWmf, opensBothCompletePlaceableFramesThroughGdiPlus)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();
    GdiPlusSession session;
    ASSERT_EQ(Gdiplus::Ok, session.status);

    for (const std::string &filename : {path, successor()})
    {
        const std::filesystem::path file = std::filesystem::absolute(filename);
        Gdiplus::Metafile image(file.c_str());
        Gdiplus::MetafileHeader header{};

        ASSERT_EQ(Gdiplus::Ok, image.GetLastStatus());
        ASSERT_EQ(Gdiplus::Ok, image.GetMetafileHeader(&header));
        EXPECT_TRUE(header.IsWmfPlaceable());
    }
}
#endif
} // namespace
