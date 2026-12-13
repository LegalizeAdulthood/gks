#include <gks/gks.h>
#include <gks/gkserror.h>

int main(int argc, char **argv)
{
    const Gint workstation = 1;
    Gpoint points[] = {{0.2f, 0.2f}, {0.8f, 0.8f}};
    if (argc != 2)
    {
        return 1;
    }

    if (gopengks(stderr, 0) != GERROR_NONE
        || gopenws(workstation, argv[1], GWSTYPE_SVG) != GERROR_NONE
        || gactivatews(workstation) != GERROR_NONE
        || gpolyline(2, points) != GERROR_NONE
        || gdeactivatews(workstation) != GERROR_NONE
        || gclosews(workstation) != GERROR_NONE
        || gclosegks() != GERROR_NONE)
    {
        gemergencyclosegks();
        return 1;
    }
    return 0;
}
