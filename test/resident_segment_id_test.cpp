#include <TestGKSOpen.h>
#include <error.h>
#include <terminal_capture.h>

#include <gks/gks.h>
#include <gks/request_input.h>
#include <gks/workstation.h>

#include <memory>
#include <utility>
#include <vector>

namespace
{
class SegmentIdWorkstation : public gks::Workstation
{
public:
    bool supportsResidentSegments() const override { return true; }
    gks::ResidentSegmentIdRange residentSegmentIdRange() const override { return {11, 12}; }

    bool beginResidentSegment(const Gsegattr &attributes) override
    {
        nativeIds.push_back(attributes.seg);
        return attributes.seg != rejectedId;
    }

    bool endResidentSegment() override { return true; }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gint type,
        Gint color, [[maybe_unused]] Gfloat width, [[maybe_unused]] const Glimit *clip) override
    {
        displayedColors.push_back(color);
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (allowClear)
        {
            displayedColors.clear();
        }
        return allowClear;
    }

    bool update() override { return !std::exchange(failNextUpdate, false); }

    Gint rejectedId = 0;
    bool failNextUpdate = false;
    bool allowClear = true;
    std::vector<Gint> nativeIds;
    std::vector<Gint> displayedColors;
};

class TestResidentSegmentIds : public TestGKSOpen
{
protected:
    static constexpr Gint workstationId = 17;
    SegmentIdWorkstation *backend = nullptr;
    bool opened = false;
    bool active = false;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<SegmentIdWorkstation> workstation =
                std::make_unique<SegmentIdWorkstation>();
            backend = workstation.get();
            return workstation;
        });
        ASSERT_NO_FATAL_FAILURE(openWorkstation());
    }

    void openWorkstation()
    {
        ASSERT_EQ(GERROR_NONE, gopenws(workstationId, "recording", GWSTYPE_TEK4205));
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(workstationId));
        active = true;
    }

    void TearDown() override
    {
        gks::setWorkstationFactoryForTest({});
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        closeWorkstation();
        TestGKSOpen::TearDown();
    }

    void closeWorkstation()
    {
        if (std::exchange(active, false))
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(workstationId));
        }
        if (std::exchange(opened, false))
        {
            EXPECT_EQ(GERROR_NONE, gclosews(workstationId));
        }
    }

    void addSegment(Gint name)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(name));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_F(TestResidentSegmentIds, allocatesAboveTheReservedRangeForSparseNames)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(1000000));
    ASSERT_NO_FATAL_FAILURE(addSegment(7));

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{11, 12}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, preservesAnIdAcrossRenameAndReordering)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(9));
    ASSERT_NO_FATAL_FAILURE(addSegment(20));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ(GERROR_NONE, grenameseg(9, 1000000));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(1000000, 0.75f));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{12, 11}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, reachesCapacityWithoutWritingPartialDefinitions)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(2));
    ASSERT_NO_FATAL_FAILURE(addSegment(3));
    ASSERT_NO_FATAL_FAILURE(addSegment(4));

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(backend->nativeIds.empty());
}

TEST_F(TestResidentSegmentIds, reusesTheIdOfADeletedSegment)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(5));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ(GERROR_NONE, gdelseg(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(6));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{12, 11}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, rebuildsTheWholePictureWhenAResidentDefinitionIsRejected)
{
    Gpoint points[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(3));
    ASSERT_NO_FATAL_FAILURE(addSegment(8));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(9));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(8, 0.75f));
    backend->rejectedId = 12;

    const Gint status = gupdatews(workstationId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{2, 4, 3}), backend->displayedColors);
}

TEST_F(TestResidentSegmentIds, replaysAfterAnInterruptedResidentPictureWrite)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    backend->failNextUpdate = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gredrawsegws(workstationId));
    backend->nativeIds.clear();
    backend->displayedColors.clear();

    const Gint status = gupdatews(workstationId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(backend->nativeIds.empty());
    EXPECT_EQ((std::vector<Gint>{1}), backend->displayedColors);
}

TEST_F(TestResidentSegmentIds, discardsOldNativeIdsAfterAnInterruptedWrite)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(5));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    backend->failNextUpdate = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(workstationId, GPOSTPONE));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(4, 0.75f));
    ASSERT_EQ(GERROR_NONE, gupdatews(workstationId, GPERFORM));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{11, 12}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, waitsForAKnownDisplayStateBeforeRecovering)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    backend->failNextUpdate = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(workstationId, GPOSTPONE));
    backend->allowClear = false;

    const Gint status = gupdatews(workstationId, GPERFORM);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ((std::vector<Gint>{1}), backend->displayedColors);
}

TEST_F(TestResidentSegmentIds, startsWithFreshNativeIdsAfterReopening)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(5));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    backend->failNextUpdate = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(workstationId, GPOSTPONE));
    ASSERT_NO_FATAL_FAILURE(closeWorkstation());
    ASSERT_NO_FATAL_FAILURE(openWorkstation());
    ASSERT_NO_FATAL_FAILURE(addSegment(9));

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{11}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, releasesAllIdsOnClear)
{
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_NO_FATAL_FAILURE(addSegment(5));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ(GERROR_NONE, gclearws(workstationId, GALWAYS));
    ASSERT_NO_FATAL_FAILURE(addSegment(6));
    backend->nativeIds.clear();

    const Gint status = gredrawsegws(workstationId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::vector<Gint>{11}), backend->nativeIds);
}

TEST_F(TestResidentSegmentIds, picksTheOriginalGksIdentityOfAResidentSegment)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(workstationId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetpickid(101));
    ASSERT_NO_FATAL_FAILURE(addSegment(4));
    ASSERT_EQ(GERROR_NONE, gsetdet(4, GDETECTABLE));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(workstationId));
    ASSERT_EQ((std::vector<Gint>{11}), backend->nativeIds);

    const std::optional<Gpick> picked = gks::pickInputGeometry(workstationId, {50, 50});

    ASSERT_TRUE(picked);
    EXPECT_EQ(4, picked->segment);
    EXPECT_EQ(101, picked->identifier);
}

class TestTek4205ResidentSegments : public terminal_test::TestTerminalCapture
{
protected:
    explicit TestTek4205ResidentSegments(bool preserve = false, Gwstype type = GWSTYPE_TEK4205)
        : TestTerminalCapture(type, preserve) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_NO_FATAL_FAILURE(configureScene());
        ASSERT_EQ(GERROR_NONE, gcreateseg(1000000));
        ASSERT_NO_FATAL_FAILURE(drawSource());
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }

    virtual void configureScene() {}

    virtual void drawSource()
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }
};

TEST_F(TestTek4205ResidentSegments, enclosesTheVectorInANativeDefinition)
{
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    const std::size_t begin = added.find("\x1bSO;");
    ASSERT_NE(std::string::npos, begin);
    const std::size_t line = added.find("\x1bLG", begin);
    ASSERT_NE(std::string::npos, line);
    EXPECT_NE(std::string::npos, added.find("\x1bSC", line));
}

TEST_F(TestTek4205ResidentSegments, renewsAnUnchangedPictureWithoutSendingItsVectorsAgain)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, retainsTheNativeIdWhenTheGksSegmentIsRenamed)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, grenameseg(1000000, 2000000));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, deletesTheNativeSegmentByItsAllocatedId)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gdelseg(1000000);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSK;\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, hidesTheResidentSegmentWithoutResendingVectors)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetvis(1000000, GINVISIBLE);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSV;0\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, showsAnExistingResidentSegmentWithoutRedefiningIt)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetvis(1000000, GINVISIBLE));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetvis(1000000, GVISIBLE);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSV;1\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, defersVisibilityChangesWhenRegenerationIsSuppressed)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GSUPPRESSED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetvis(1000000, GINVISIBLE);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_F(TestTek4205ResidentSegments, reordersResidentSegmentsByGksPriority)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(3));
    Gpoint points[]{{0.25f, 0.75f}, {0.75f, 0.25f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetsegpri(1000000, 0.75f);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSS<0\x1bSS;1\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, skipsPriorityCommandsWhenTheDisplayOrderStaysTheSame)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetsegpri(1000000, 0.75f);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

TEST_F(TestTek4205ResidentSegments, positionsTheOriginalPivotOnSuccessiveTranslations)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat first[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1000000, first));
    const Gfloat second[2][3]{{1, 0, 0.25f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetsegtran(1000000, second);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSI;101000\x21\x62\x6d\x22\x52\x1bKN!"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

struct ResidentTransformCase
{
    Gfloat matrix[2][3];
    const char *commandPrefix;
};

void PrintTo(const ResidentTransformCase &value, std::ostream *output)
{
    *output << '[' << value.matrix[0][0] << ',' << value.matrix[0][1] << ','
        << value.matrix[0][2] << "; " << value.matrix[1][0] << ','
        << value.matrix[1][1] << ',' << value.matrix[1][2] << ']';
}

class TestTek4205NativeTransform : public TestTek4205ResidentSegments,
    public testing::WithParamInterface<ResidentTransformCase>
{
};

TEST_P(TestTek4205NativeTransform, transformsTheResidentSegmentWithoutSendingItsVectors)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetsegtran(1000000, GetParam().matrix);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    const std::string prefix = GetParam().commandPrefix;
    EXPECT_EQ((terminal_test::TerminalBytes{prefix}),
        (terminal_test::TerminalBytes{added.substr(0, prefix.size())}));
    EXPECT_EQ(std::string::npos, added.find("\x1bLG"));
}

INSTANTIATE_TEST_SUITE_P(ResidentTransforms, TestTek4205NativeTransform, testing::Values(
    ResidentTransformCase{{{1, 0, 0.125f}, {0, 1, 0}}, "\x1bSI;101000"},
    ResidentTransformCase{{{0, 1, 1}, {-1, 0, 0}}, "\x1bSI;1010E:0"},
    ResidentTransformCase{{{0, -1, 0}, {1, 0, 1}}, "\x1bSI;1010E*0"},
    ResidentTransformCase{{{0.5f, 0, 0.25f}, {0, 0.5f, 0.25f}}, "\x1bSI;1!1!00"}));

class TestTek4205TransformReplay : public TestTek4205ResidentSegments,
    public testing::WithParamInterface<ResidentTransformCase>
{
};

TEST_P(TestTek4205TransformReplay, replaysGeometryForAnUnrepresentableDeviceTransform)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetsegtran(1000000, GetParam().matrix);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, added.find("\x1bSI"));
}

INSTANTIATE_TEST_SUITE_P(HostTransforms, TestTek4205TransformReplay, testing::Values(
    ResidentTransformCase{{{1, 0, 0}, {0.25f, 1, 0}}, ""},
    ResidentTransformCase{{{1, 0, 0.5f}, {0, 1, 0}}, ""}));

TEST_F(TestTek4205ResidentSegments, keepsResidentDetectabilityInStepWithGks)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetdet(1000000, GDETECTABLE);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSD;1"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
    Gsegattr attributes{};
    ASSERT_EQ(GERROR_NONE, ginqsegattr(1000000, &attributes));
    EXPECT_EQ(GDETECTABLE, attributes.det);
}

TEST_F(TestTek4205ResidentSegments, highlightsTheResidentSegmentWithoutRedefiningIt)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsethighlight(1000000, GHIGHLIGHTED);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSH;1"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, removesHighlightingWithoutRedefiningTheSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsethighlight(1000000, GHIGHLIGHTED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsethighlight(1000000, GNORMAL);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSH;0"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4205ResidentSegments, reportsImmediateHighlighting)
{
    Gmodseg modifications{};

    const Gint status = ginqmodsegattr(GWSTYPE_TEK4205, &modifications);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GIMM, modifications.highlight);
}

TEST_F(TestTek4205ResidentSegments, appliesDeferredHighlightingToTheRebuiltResidentSegment)
{
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, gsethighlight(1000000, GHIGHLIGHTED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    const std::size_t end = added.find("\x1bSC");
    ASSERT_NE(std::string::npos, end);
    EXPECT_NE(std::string::npos, added.find("\x1bSH;1", end));
}

class TestTek4114ResidentHighlight : public TestTek4205ResidentSegments
{
protected:
    TestTek4114ResidentHighlight() : TestTek4205ResidentSegments(false, GWSTYPE_TEK4114) {}
};

TEST_F(TestTek4114ResidentHighlight, blinksTheRefreshSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsethighlight(1000000, GHIGHLIGHTED);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSH;1"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestTek4107ResidentHighlight : public TestTek4205ResidentSegments
{
protected:
    TestTek4107ResidentHighlight() : TestTek4205ResidentSegments(false, GWSTYPE_TEK4107) {}
};

TEST_F(TestTek4107ResidentHighlight, drawsTheHostOutlineWhenBlinkingIsUnavailable)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsethighlight(1000000, GHIGHLIGHTED);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    const std::size_t closed = added.find("\x1bSC");
    ASSERT_NE(std::string::npos, closed);
    EXPECT_NE(std::string::npos, added.find("\x1bMV7", closed));
}

class TestTek4205ResidentWiss : public TestTek4205ResidentSegments
{
protected:
    static constexpr Gint wissId = 29;
    bool wissOpen = false;
    bool wissActive = false;

    void drawSource() override
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.3f, 0.4f}, {0.35f, 0.3f}, {0.4f, 0.5f},
            {0.45f, 0.4f}, {0.5f, 0.6f}, {0.55f, 0.5f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(std::size(points)), points));
    }

    void configureScene() override
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wissId, nullptr, GWSTYPE_WISS));
        wissOpen = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wissId));
        wissActive = true;
        Gasfs aspects{};
        ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
        aspects.ln_color = GBUNDLED;
        ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    }

    void TearDown() override
    {
        if (getGksOpState() == GSGOP)
        {
            EXPECT_EQ(GERROR_NONE, gcloseseg());
        }
        if (wissActive)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wissId));
        }
        if (wissOpen)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wissId));
        }
        TestTek4205ResidentSegments::TearDown();
    }
};

TEST_F(TestTek4205ResidentWiss, redefinesTheSegmentWithTheCurrentLineBundle)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Glnbundl bundle{GLN_SOLID, 1, 5};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetlinerep(wsId, 1, &bundle);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bML5"));
}

TEST_F(TestTek4205ResidentWiss, associatesTheSegmentAgainFromItsHostGeometry)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gdelsegws(wsId, 1000000));
    ASSERT_EQ(GERROR_NONE, gassocsegws(wsId, 1000000));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
}

TEST_F(TestTek4205ResidentWiss, copiesTheSourceFromHostStorage)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gdelsegws(wsId, 1000000));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gcopysegws(wsId, 1000000);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
}

TEST_F(TestTek4205ResidentWiss, copiesAnEquivalentResidentSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gcopysegws(wsId, 1000000);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bSO:\x1bLK;\x1bSC"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLG"));
}

TEST_F(TestTek4205ResidentWiss, preservesTheHostCopyAfterTheSourceIsRemoved)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gcopysegws(wsId, 1000000));
    ASSERT_EQ(GERROR_NONE, gdelsegws(wsId, 1000000));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLK"));
}

TEST_F(TestTek4205ResidentWiss, insertsAnEquivalentResidentSegment)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(20));
    const Gfloat matrix[2][3]{{1, 0, 0}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = ginsertseg(1000000, matrix);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bSO:\x1bLK;\x1bSC"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLG"));
}

TEST_F(TestTek4205ResidentWiss, replaysTheCopyWithTheNewRealizedBundle)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const Glnbundl changed{GLN_SOLID, 1, 5};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 1, &changed));
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gcopysegws(wsId, 1000000);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bML5"));
    EXPECT_EQ(std::string::npos, added.find("\x1bLK"));
}

TEST_F(TestTek4205ResidentWiss, insertsTheSourceFromHostStorage)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(20));
    const Gfloat matrix[2][3]{{1, 0, 0.125f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = ginsertseg(1000000, matrix);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
}

class TestTekResidentProfile : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestTekResidentProfile() : TestTerminalCapture(GetParam()) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gcreateseg(1000000));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
    }
};

TEST_P(TestTekResidentProfile, definesAndRenewsTheSegmentOnThisModel)
{
    const std::size_t before = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const std::string definition = readOutput().bytes.substr(before);
    const std::size_t begin = definition.find("\x1bSO;");
    ASSERT_NE(std::string::npos, begin);
    const std::size_t draw = definition.find("\x1bLG", begin);
    ASSERT_NE(std::string::npos, draw);
    ASSERT_NE(std::string::npos, definition.find("\x1bSC", draw));
    const std::size_t after = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    const bool usesViewOne = GetParam() == GWSTYPE_TEK4112 || GetParam() == GWSTYPE_TEK4113
        || GetParam() == GWSTYPE_TEK4113_OPTION21 || GetParam() == GWSTYPE_TEK4115;
    const terminal_test::TerminalBytes expected{usesViewOne ? "\x1bKN1" : "\x1bKN!"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(after)}));
}

TEST_P(TestTekResidentProfile, rebuildsTheSegmentFromTheHostWhenTheClipChanges)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translation[2][3]{{1, 0, 0.5f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gsetsegtran(1000000, translation);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, added.find("\x1bLG"));
    EXPECT_EQ(std::string::npos, added.find("\x1bSI"));
}

INSTANTIATE_TEST_SUITE_P(Tek4107, TestTekResidentProfile, testing::Values(GWSTYPE_TEK4107));

INSTANTIATE_TEST_SUITE_P(Tek4111, TestTekResidentProfile, testing::Values(GWSTYPE_TEK4111));

INSTANTIATE_TEST_SUITE_P(Tek4112, TestTekResidentProfile, testing::Values(GWSTYPE_TEK4112));

INSTANTIATE_TEST_SUITE_P(Tek4113, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

INSTANTIATE_TEST_SUITE_P(Tek4115, TestTekResidentProfile, testing::Values(GWSTYPE_TEK4115));

class TestTek4110StorageResident : public TestTekResidentProfile {};

TEST_P(TestTek4110StorageResident, restoresStorageModeAfterDefiningARefreshedSegment)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t refresh = output.find("\x1bSM\"2");
    ASSERT_NE(std::string::npos, refresh);
    const std::size_t segment = output.find("\x1bSO;", refresh);
    ASSERT_NE(std::string::npos, segment);
    const std::size_t close = output.find("\x1bSC", segment);
    ASSERT_NE(std::string::npos, close);
    EXPECT_NE(std::string::npos, output.find("\x1bSM\"1", close));
}

TEST_P(TestTek4110StorageResident, removesARefreshedSegmentWithoutErasingTheTube)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gdelseg(1000000));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSK;"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestTek4110StorageResident, movesARefreshedSegmentWithoutErasingTheTube)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translate[2][3]{{1, 0, 0.0625f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetsegtran(1000000, translate));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, output.find("\x1bSI;"));
    EXPECT_EQ(std::string::npos, output.find("\x1b\x0c"));
}

TEST_P(TestTek4110StorageResident, pagesAndReplaysWhenTheSegmentClipChanges)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const Gfloat translate[2][3]{{1, 0, 0.5f}, {0, 1, 0}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetsegtran(1000000, translate));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t page = output.find("\x1b\x0c");
    ASSERT_NE(std::string::npos, page);
    EXPECT_NE(std::string::npos, output.find("\x1bLG", page));
    EXPECT_EQ(std::string::npos, output.find("\x1bSI"));
}

INSTANTIATE_TEST_SUITE_P(StorageModels, TestTek4110StorageResident,
    testing::Values(GWSTYPE_TEK4114, GWSTYPE_TEK4116));

class TestTek4112Resident : public TestTekResidentProfile {};

TEST_P(TestTek4112Resident, deletesByTheAllocatedTerminalIdAndRenewsViewOne)
{
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    const std::size_t offset = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gdelseg(1000000));

    const terminal_test::TerminalBytes expected{"\x1bSK;\x1bKN1"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(offset)}));
}

INSTANTIATE_TEST_SUITE_P(OriginalRaster4110, TestTek4112Resident,
    testing::Values(GWSTYPE_TEK4112, GWSTYPE_TEK4113, GWSTYPE_TEK4113_OPTION21));

INSTANTIATE_TEST_SUITE_P(Tek4207, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4207));

INSTANTIATE_TEST_SUITE_P(Tek4208, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4208));

INSTANTIATE_TEST_SUITE_P(Tek4209, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4209));

INSTANTIATE_TEST_SUITE_P(Tek4224, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4224));

INSTANTIATE_TEST_SUITE_P(Tek4225, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4225));

INSTANTIATE_TEST_SUITE_P(Tek4235, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4235));

INSTANTIATE_TEST_SUITE_P(Tek4235EightPlane, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4235_8PLANE));

INSTANTIATE_TEST_SUITE_P(Tek4236, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4236));

INSTANTIATE_TEST_SUITE_P(Tek4237, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4237));

INSTANTIATE_TEST_SUITE_P(Tek4237EightPlane, TestTekResidentProfile,
    testing::Values(GWSTYPE_TEK4237_8PLANE));

class TestTek4205PreservedSegments : public TestTek4205ResidentSegments
{
protected:
    TestTek4205PreservedSegments() : TestTek4205ResidentSegments(true) {}
};

TEST_F(TestTek4205PreservedSegments, leavesInheritedSegmentIdsOutsideTheNativePath)
{
    const std::size_t before = readOutput().bytes.size();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    const std::string added = readOutput().bytes.substr(before);
    EXPECT_EQ(std::string::npos, added.find("\x1bSO"));
}
}
