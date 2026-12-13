#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/hershey_fonts.h>

#include <string.h>

static int draw_polyline(void)
{
    Gpoint points[] = {{0.2f, 0.2f}, {0.8f, 0.8f}};

    return gpolyline(2, points) == GERROR_NONE;
}

static int draw_hershey(void)
{
    Gtxfp fonts[256];
    Gtxfac facilities = {0};
    facilities.fp_list = fonts;
    Gint count = 0;
    if (ginqtextfacil(GWSTYPE_SVG, 256, &count, &facilities) != GERROR_NONE)
    {
        return 0;
    }

    for (Gint index = 0; index < facilities.fps; ++index)
    {
        if (fonts[index].font == GTXF_HERSHEY_FUTURAL && fonts[index].prec == GP_STROKE)
        {
            Gpoint origin = {0.12f, 0.25f};
            Gasfs aspects;
            if (ginqasf(&aspects) != GERROR_NONE)
            {
                return 0;
            }
            aspects.tx_fp = GINDIVIDUAL;
            return gsetasf(&aspects) == GERROR_NONE
                && gsettextfontprec(&fonts[index]) == GERROR_NONE
                && gsetcharheight(0.1f) == GERROR_NONE
                && gtext(&origin, "A") == GERROR_NONE;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    const Gint workstation = 1;
    if (argc != 3)
    {
        return 1;
    }

    const Gwstype type = strcmp(argv[1], "png") == 0 ? GWSTYPE_PNG : GWSTYPE_SVG;
    if (gopengks(stderr, 0) != GERROR_NONE
        || gopenws(workstation, argv[2], type) != GERROR_NONE
        || gactivatews(workstation) != GERROR_NONE)
    {
        gemergencyclosegks();
        return 1;
    }

    const int drawn = strcmp(argv[1], "hershey") == 0 ? draw_hershey() : draw_polyline();

    if (gdeactivatews(workstation) != GERROR_NONE
        || gclosews(workstation) != GERROR_NONE
        || gclosegks() != GERROR_NONE)
    {
        gemergencyclosegks();
        return 1;
    }
    return drawn ? 0 : 1;
}
