#include <gks/gks.h>
#include <gks/hershey_fonts.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <stdexcept>
#include <string>

namespace
{
constexpr Gint workstation = 1;

void check(Gint error)
{
    if (error != 0)
    {
        throw std::runtime_error("GKS error " + std::to_string(error));
    }
}

void checkFontCatalog()
{
    constexpr std::array<Gint, 15> expected{
        GTXF_HERSHEY_FUTURAL, GTXF_HERSHEY_FUTURAM,
        GTXF_HERSHEY_ROWMANS, GTXF_HERSHEY_ROWMAND, GTXF_HERSHEY_ROWMANT,
        GTXF_HERSHEY_TIMESR, GTXF_HERSHEY_TIMESRB, GTXF_HERSHEY_TIMESI, GTXF_HERSHEY_TIMESIB,
        GTXF_HERSHEY_SCRIPTS, GTXF_HERSHEY_SCRIPTC, GTXF_HERSHEY_CURSIVE,
        GTXF_HERSHEY_GOTHICENG, GTXF_HERSHEY_GOTHICGER, GTXF_HERSHEY_GOTHICITA
    };
    std::array<Gtxfp, 256> buffer{};
    Gtxfac facilities{};
    facilities.fp_list = buffer.data();
    Gint total{};
    check(ginqtextfacil(GWSTYPE_SVG, static_cast<Gint>(buffer.size()), &total, &facilities));

    for (Gint id : expected)
    {
        if (std::none_of(buffer.begin(), buffer.begin() + facilities.fps, [id](const Gtxfp &entry)
            { return entry.font == id && entry.prec == GP_STROKE; }))
        {
            throw std::runtime_error("SVG did not advertise Hershey font " + std::to_string(id));
        }
    }
}

void drawAndReportExtent(Gint id, Gpoint origin)
{
    constexpr char sample[] = "Ag 012!?";
    Gtxfp face{id, GP_STROKE};
    check(gsettextfontprec(&face));

    Gextent extent{};
    check(ginqtextextent(workstation, &origin, sample, &extent));
    std::printf("Font %d", id);
    for (Gpoint point : {extent.concat, extent.corner_1, extent.corner_2,
            extent.corner_3, extent.corner_4})
    {
        std::printf(" %.9g %.9g", point.x, point.y);
    }
    std::putchar('\n');
    check(gtext(&origin, sample));
}
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        std::fputs("Expected an SVG output path.\n", stderr);
        return 1;
    }

    try
    {
        check(gopengks(stderr, 0));
        checkFontCatalog();
        check(gopenws(workstation, argv[1], GWSTYPE_SVG));
        check(gactivatews(workstation));
        Gasfs aspects{};
        check(ginqasf(&aspects));
        aspects.tx_fp = GINDIVIDUAL;
        check(gsetasf(&aspects));
        check(gsetcharheight(0.075f));

        drawAndReportExtent(GTXF_HERSHEY_FUTURAL, {0.12f, 0.78f});
        drawAndReportExtent(GTXF_HERSHEY_TIMESIB, {0.12f, 0.51f});
        drawAndReportExtent(GTXF_HERSHEY_GOTHICGER, {0.12f, 0.24f});

        check(gdeactivatews(workstation));
        check(gclosews(workstation));
        check(gclosegks());
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        gemergencyclosegks();
        return 1;
    }
}
