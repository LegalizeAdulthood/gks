#if !defined(GKS_H)
#define GKS_H

#include <gks/config.h>
#include <stdio.h>

#if defined(__cplusplus)
extern "C"
{
#endif

typedef char Gchar;
typedef int Gint;
typedef unsigned int Guint;
typedef float Gfloat;
typedef long Glong;
typedef FILE Gfile;

typedef Gchar Gconn;
typedef Gint Gwstype;

// Predefined workstation types
#define GWSTYPE_TEK4105 1
#define GWSTYPE_TEK4014 2
#define GWSTYPE_X11 3
#define GWSTYPE_WIN32 4
#define GWSTYPE_TEK4205 5
#define GWSTYPE_TEK4014_ENHANCED 6 // Enhanced Graphics Module installed
#define GWSTYPE_TEK4010 7
#define GWSTYPE_HP2648A 8
#define GWSTYPE_VT125 259
#define GWSTYPE_VT125_COLOR 1722
#define GWSTYPE_VT240 1720
#define GWSTYPE_VT241 1721
#define GWSTYPE_VT330 260
#define GWSTYPE_VT340 261
#define GWSTYPE_GIGI 262
#define GWSTYPE_WHIZZARD1645 263
#define GWSTYPE_WHIZZARD1645_1280 264
#define GWSTYPE_WHIZZARD1645_TEK4014 265
#define GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED 266
#define GWSTYPE_HP2393A 267
#define GWSTYPE_HP2397A 268
#define GWSTYPE_HP2623A 269
#define GWSTYPE_HP2627A 270
#define GWSTYPE_AED512 271
#define GWSTYPE_AED512_SUPEROAM 311
#define GWSTYPE_AED767 272
#define GWSTYPE_AED1024 273
#define GWSTYPE_WY370 274
#define GWSTYPE_HPGL 275
#define GWSTYPE_HPGL_LOCATOR 312
#define GWSTYPE_CALCOMP81 276
#define GWSTYPE_CALCOMP1043GT 277
#define GWSTYPE_IBM7371 278
#define GWSTYPE_IBM7372 279
#define GWSTYPE_TEK4661 280
#define GWSTYPE_TEK4662 281
#define GWSTYPE_TEK4663 282
#define GWSTYPE_POSTSCRIPT 283
#define GWSTYPE_EPS 284
#define GWSTYPE_PDF 285
#define GWSTYPE_SVG 286
#define GWSTYPE_WMF 287
#define GWSTYPE_HP1350A 288
#define GWSTYPE_HP1351A 289
#define GWSTYPE_CGM_BINARY 290
#define GWSTYPE_CGM_CLEAR_TEXT 291
#define GWSTYPE_CGM_BINARY_INPUT 292
#define GWSTYPE_CGM_CLEAR_TEXT_INPUT 293
#define GWSTYPE_PNG 294
#define GWSTYPE_MX80 295
#define GWSTYPE_LA34 296
#define GWSTYPE_DIRECT2D 297
#define GWSTYPE_TEK4111 298
#define GWSTYPE_TEK4112 299
#define GWSTYPE_TEK4113 300
#define GWSTYPE_TEK4113_OPTION21 301
#define GWSTYPE_TEK4114 302
#define GWSTYPE_TEK4115 303
#define GWSTYPE_TEK4115_OPTION22 304
#define GWSTYPE_TEK4115_OPTION23 305
#define GWSTYPE_TEK4116 306
#define GWSTYPE_CALCOMP563 307
#define GWSTYPE_CALCOMP564 308
#define GWSTYPE_CALCOMP565 309
#define GWSTYPE_CALCOMP566 310
#define GWSTYPE_DXF_INPUT 313
#define GWSTYPE_SVG_INPUT 314
#define GWSTYPE_TEK4025 315
#define GWSTYPE_TEK4027 316
#define GWSTYPE_OPENGL 317
#define GWSTYPE_X11_DIALS 318
#define GWSTYPE_GKSM_INPUT 9
#define GWSTYPE_GKSM_OUTPUT 10
#define GWSTYPE_WISS 11
#define GWSTYPE_TEK4107 12
#define GWSTYPE_TEK4207 13
#define GWSTYPE_TEK4208 14
#define GWSTYPE_TEK4209 15
#define GWSTYPE_TEK4224 252
#define GWSTYPE_TEK4225 254
#define GWSTYPE_TEK4235 253
#define GWSTYPE_TEK4235_8PLANE 256
#define GWSTYPE_TEK4236 257
#define GWSTYPE_TEK4237 255
#define GWSTYPE_TEK4237_8PLANE 258

// Predefined line types
#define GLN_SOLID 1
#define GLN_DASHED 2
#define GLN_DOTTED 3
#define GLN_DASHDOT 4
#define GLN_LONG_DASHED 5 // Workstation-specific extension

// Predefined marker types
#define GMK_DOT 1
#define GMK_PLUS 2
#define GMK_STAR 3
#define GMK_CIRCLE 4
#define GMK_DIAGONAL_CROSS 5

typedef enum Gasf
{
    GBUNDLED = 1,
    GINDIVIDUAL
} Gasf;

typedef enum Gclip
{
    GNOCLIP = 1,
    GCLIP
} Gclip;

typedef enum Gclrflag
{
    GCONDITIONALLY = 1,
    GALWAYS
} Gclrflag;

typedef enum Gcoavail
{
    GCOLOR = 1,
    GMONOCHROME
} Gcoavail;

typedef enum Gdevunits
{
    GDC_METERS,
    GDC_OTHER
} Gdevunits;

typedef enum Gflinter
{
    GHOLLOW = 1,
    GSOLID,
    GPATTERN,
    GHATCH
} Gflinter;

typedef enum Glevel
{
    GLMA = 1,
    GLMB,
    GLMC,
    GL0A,
    GL0B,
    GL0C,
    GL1A,
    GL1B,
    GL1C,
    GL2A,
    GL2B,
    GL2C
} Glevel;

typedef enum Gopst
{
    GGKCL = 1,
    GGKOP,
    GWSOP,
    GWSAC,
    GSGOP
} Gopst;

typedef enum Gregen
{
    GPOSTPONE = 1,
    GPERFORM
} Gregen;

typedef enum Gtxhor
{
    GAH_NORMAL = 1,
    GAH_LEFT,
    GAH_CENTER,
    GAH_RIGHT
} Gtxhor;

typedef enum Gtxpath
{
    GTP_RIGHT = 1,
    GTP_LEFT,
    GTP_UP,
    GTP_DOWN
} Gtxpath;

typedef enum Gtxprec
{
    GP_STRING = 1,
    GP_CHAR,
    GP_STROKE
} Gtxprec;

typedef enum Gtxver
{
    GAV_NORMAL = 1,
    GAV_TOP,
    GAV_CAP,
    GAV_HALF,
    GAV_BASE,
    GAV_BOTTOM
} Gtxver;

typedef enum Gwstus
{
    GNOTPENDING = 1,
    GPENDING
} Gwstus;


typedef struct Gasfs
{
    Gasf ln_type;
    Gasf ln_width;
    Gasf ln_color;
    Gasf mk_type;
    Gasf mk_size;
    Gasf mk_color;
    Gasf tx_fp;
    Gasf tx_exp;
    Gasf tx_space;
    Gasf tx_color;
    Gasf fl_inter;
    Gasf fl_style;
    Gasf fl_color;
} Gasfs;

typedef struct Gidim
{
    Guint x_dim;
    Guint y_dim;
} Gidim;

typedef struct Gptbundl
{
    Gidim dimensions;
    Gint *colors;
} Gptbundl;

typedef struct Glimit
{
    Gfloat xmin;
    Gfloat xmax;
    Gfloat ymin;
    Gfloat ymax;
} Glimit;

typedef struct Gcliprect
{
    Gclip ind;
    Glimit rec;
} Gcliprect;

typedef struct Gcobundl
{
    Gfloat red;
    Gfloat green;
    Gfloat blue;
} Gcobundl;

typedef struct Gcofac
{
    Gint colors;
    Gcoavail coavail;
    Gint predefined;
} Gcofac;

typedef struct Guesc_idatarec
{
    Gint number_integer;
    Gint number_float;
    Gint number_strings;
    Gint *list_integers;
    Gfloat *list_floats;
    Gint *list_string_lengths;
    Gchar **list_strings;
} Guesc_idatarec;

// Implementation-specific escape identifiers.
#define GESC_IBM7371_EXCHANGE_PEN (-1)
#define GESC_SET_PAGE_SIZE (-6)

typedef enum Gibm7371penstage
{
    GIBM7371_VERIFY_PARKED,
    GIBM7371_REPLACE_PEN
} Gibm7371penstage;

// Return nonzero after visually confirming park or replacing the ink.
typedef Gint (*Gibm7371penhandler)(Gibm7371penstage stage, const Gcobundl *ink, void *context);

typedef struct Gibm7371penexchange
{
    Gint wsId;
    const Gcobundl *ink;
    Gibm7371penhandler handler;
    void *context;
} Gibm7371penexchange;

// Page dimensions in points, before workstation orientation is applied.
// Set on an empty picture. A custom viewport must fit the new drawable area.
typedef struct Gpagesize
{
    Gfloat width;
    Gfloat height;
} Gpagesize;

// Workstation escapes take the typed payload specified by their identifier.
// Pass null with size zero for escapes that only take a workstation ID.
typedef struct Gwsescapein
{
    Gint wsId;
    const void *data;
    size_t size;
} Gwsescapein;

typedef union Gescin
{
    Guesc_idatarec esc_idatarec;
    Gibm7371penexchange ibm7371PenExchange;
    Gwsescapein workstation;
} Gescin;

typedef struct Guesc_odatarec
{
    Gint number_integer;
    Gint number_float;
    Gint number_strings;
    Gint *list_integers;
    Gfloat *list_floats;
    Gint *list_string_lengths;
    Gchar **list_strings;
} Guesc_odatarec;

typedef union Gescout
{
    Guesc_odatarec esc_odatarec;
    // Caller-owned output record. Pass its capacity in bytes to gescape.
    void *extension;
} Gescout;

typedef struct Gpoint
{
    Gfloat x;
    Gfloat y;
} Gpoint;

typedef struct Gextent
{
    Gpoint concat;
    Gpoint corner_1;
    Gpoint corner_2;
    Gpoint corner_3;
    Gpoint corner_4;
} Gextent;

typedef struct Gintlist
{
    Gint number;
    Gint *integers;
} Gintlist;

typedef struct Gflfac
{
    Gint n_interiors;
    Gflinter *interiors;
    Gint *hatches;
    Gint predefined;
} Gflfac;

typedef struct Ggdp_datarec
{
    Gint number_integer;
    Gint number_float;
    Gint number_strings;
    Gint *list_integers;
    Gfloat *list_floats;
    Gint *list_string_lengths;
    Gchar **list_strings;
} Ggdp_datarec;

enum
{
    GGDP_ARC = 1,
    GGDP_CHORD = 2,
    GGDP_SECTOR = 3,
    GGDP_CIRCLE = 4,
    GGDP_ELLIPSE = 5,
    GGDP_OPEN_CURVE = 6,
    GGDP_CLOSED_CURVE = 7
};

enum
{
    GGDP_POLYLINE_ATTRIBUTES = 1,
    GGDP_FILL_AREA_ATTRIBUTES = 4
};

typedef union Ggdprec
{
    Ggdp_datarec gugdp_datarec;
} Ggdprec;

typedef struct Gipoint
{
    Gint x;
    Gint y;
} Gipoint;

typedef enum Gcovalid { GABSENT, GPRESENT } Gcovalid;

typedef struct Gpxarray
{
    Gcovalid covalid;
    Gint *array;
} Gpxarray;

typedef struct Gdspsize
{
    Gdevunits units;
    Gpoint device;
    Gipoint raster;
} Gdspsize;

typedef struct Glnfac
{
    Gintlist types;
    Gint widths;
    Gfloat nom_width;
    Gfloat min_width;
    Gfloat max_width;
    Gint predefined;
} Glnfac;

typedef struct Gmkfac
{
    Gintlist types;
    Gint sizes;
    Gfloat nom_size;
    Gfloat min_size;
    Gfloat max_size;
    Gint predefined;
} Gmkfac;

typedef struct Grect
{
    Gpoint ul;
    Gpoint lr;
} Grect;

typedef struct Gstrlist
{
    Gint n_points;
    Gchar **strings;
} Gstrlist;

typedef struct Gtran
{
    Glimit w;
    Glimit v;
} Gtran;

typedef struct Gtxalign
{
    Gtxhor hor;
    Gtxver ver;
} Gtxalign;

typedef struct Gtxfp
{
    Gint font;
    Gtxprec prec;
} Gtxfp;

typedef enum Ginqtype { GSET, GREALIZED } Ginqtype;

typedef struct Glnbundl
{
    Gint type;
    Gfloat width;
    Gint color;
} Glnbundl;

typedef struct Gmkbundl
{
    Gint type;
    Gfloat size;
    Gint color;
} Gmkbundl;

typedef struct Gtxbundl
{
    Gtxfp fp;
    Gfloat expansion;
    Gfloat spacing;
    Gint color;
} Gtxbundl;

typedef struct Gflbundl
{
    Gflinter interior;
    Gint style;
    Gint color;
} Gflbundl;

typedef struct Gtxfac
{
    Gint fps;
    Gtxfp *fp_list;
    Gint heights;
    Gfloat min_ht;
    Gfloat max_ht;
    Gint expansions;
    Gfloat min_exp;
    Gfloat max_exp;
    Gint predefined;
} Gtxfac;

typedef struct Gwsct
{
    const Gconn *conn;
    Gwstype type;
} Gwsct;

typedef struct Gwsmax
{
    Gint open;
    Gint active;
    Gint assoc;
} Gwsmax;

typedef struct Gwstables
{
    Gint line;
    Gint mark;
    Gint text;
    Gint fill;
    Gint pat;
    Gint color;
} Gwstables;

typedef enum Gwscat { GOUTPUT, GINPUT, GOUTIN, GWISS, GMO, GMI } Gwscat;
typedef enum Gwsclass { GVECTOR, GRASTER, GOTHER } Gwsclass;
typedef enum Gwsstate { GINACTIVE, GACTIVE } Gwsstate;
typedef enum Gdefmode { GASAP, GBNIG, GBNIL, GASTI } Gdefmode;
typedef enum Girgmode { GSUPPRESSED, GALLOWED } Girgmode;
typedef enum Gdspsurf { GEMPTY, GNOTEMPTY } Gdspsurf;
typedef enum Gnframe { GNO, GYES } Gnframe;

typedef struct Gdefer
{
    Gdefmode defmode;
    Girgmode irgmode;
} Gdefer;

typedef struct Gwsdus
{
    Gdefmode defmode;
    Gdspsurf dspsurf;
    Girgmode irgmode;
    Gnframe nframe;
} Gwsdus;

typedef struct Gwsti
{
    Gwstus wstus;
    Gtran request;
    Gtran current;
} Gwsti;

Gint gerrorhand(Gint errNum, Gint funcName, Gfile *errFile);
Gint gerrorlog(Gint errNum, Gint funcName, Gfile *errFile);

typedef struct Ggdpfac
{
    Gintlist attributes;
} Ggdpfac;

typedef struct Ggksmit
{
    Gint type;
    Gint length;
} Ggksmit;

Gint gemergencyclosegks(void);

typedef enum Gcsw { GWC, GNDC } Gcsw;

// These matrices use the Xgks layout:
// x' = x * m[0][0] + y * m[1][0] + m[0][2].
Gint gevaltran(const Gpoint *fixed, const Gpoint *shift, Gfloat angle,
    const Gpoint *scale, Gcsw coordinates, Gfloat result[2][3]);
Gint gaccumtran(const Gfloat matrix[2][3], const Gpoint *fixed, const Gpoint *shift,
    Gfloat angle, const Gpoint *scale, Gcsw coordinates, Gfloat result[2][3]);

typedef enum Gsegvis { GVISIBLE, GINVISIBLE } Gsegvis;
typedef enum Gseghi { GNORMAL, GHIGHLIGHTED } Gseghi;
typedef enum Gsegdet { GUNDETECTABLE, GDETECTABLE } Gsegdet;

typedef struct Gsegattr
{
    Gint seg;
    Gfloat segtran[2][3];
    Gsegvis vis;
    Gseghi hilight;
    Gfloat pri;
    Gsegdet det;
} Gsegattr;

Gint gcreateseg(Gint name);
Gint grenameseg(Gint oldName, Gint newName);
Gint gdelseg(Gint name);
Gint gdelsegws(Gint wsId, Gint name);
Gint ginqsegnames(Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint ginqsegnamesws(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint gcloseseg(void);
Gint gsetdet(Gint name, Gsegdet detectability);
Gint gsetpickid(Gint identifier);
Gint ginqcurpickid(Gint *identifier);
Gint gassocsegws(Gint wsId, Gint name);
Gint gcopysegws(Gint wsId, Gint name);
Gint ginsertseg(Gint name, const Gfloat matrix[2][3]);
typedef enum Gmodtype { GIRG, GIMM } Gmodtype;

typedef struct Gmodseg
{
    Gmodtype transform, appear, disappear, highlight, priority, addition, deletion;
} Gmodseg;

typedef struct Gmodws
{
    Gmodtype line, mark, text, fill, pat, color, wstran;
} Gmodws;

Gint gsetsegpri(Gint name, Gfloat priority);
Gint gredrawsegws(Gint wsId);
Gint ginqnumsegpri(Gwstype wsType, Gint *value);
Gint ginqmodsegattr(Gwstype wsType, Gmodseg *value);
Gint ginqmodwsattr(Gwstype wsType, Gmodws *value);
Gint gsetvis(Gint name, Gsegvis visibility);
Gint gsethighlight(Gint name, Gseghi highlighting);
Gint gsetsegtran(Gint name, const Gfloat matrix[2][3]);
Gint ginqnameopenseg(Gint *name);
Gint ginqsegattr(Gint name, Gsegattr *value);
Gint ginqassocws(Gint name, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
// GDP inquiries return a borrowed list valid until the next inquiry of that kind.
Gint ginqavailgdp(Gwstype wsType, Gintlist *identifiers);
Gint ginqgdp(Gwstype wsType, Gint function, Ggdpfac *value);
Gint gwritegksm(Gint wsId, Gint type, Gint length, const Gchar *data);
Gint ggetgksm(Gint wsId, Ggksmit *item);
Gint greadgksm(Gint wsId, Gint length, Gchar *data);
Gint ginterpret(const Ggksmit *item, const Gchar *data);
Gint gescape(Gint function, Gescin *inData, Gint bufSize, Gescout *outData, Gint *escOutSize);

Gint gopengks(Gfile *errfile, Glong memory);
Gint gclosegks(void);

Gint ginqasf(Gasfs *value);
Gint ginqavailwstypes(Gint bufSize, Gint start, Gintlist *wsTypes, Gint *numTypes);
Gint ginqcharexpan(Gfloat *value);
Gint ginqcharbase(Gpoint *value);
Gint ginqcharheight(Gfloat *value);
Gint ginqcharspace(Gfloat *value);
Gint ginqcharwidth(Gfloat *value);
Gint ginqcharup(Gpoint *value);
Gint ginqclip(Gcliprect *value);
Gint ginqcurrntrannum(Gint *value);
Gint ginqfillcolorind(Gint *value);
Gint ginqfillind(Gint *value);
Gint ginqfillstyle(Gflinter *value);
Gint ginqfillstyleind(Gint *value);
Gint ginqlevelgks(Glevel *value);
Gint ginqlinecolorind(Gint *value);
Gint ginqlineind(Gint *value);
Gint ginqlinetype(Gint *value);
Gint ginqlinewidth(Gfloat *value);
Gint ginqmarkercolorind(Gint *value);
Gint ginqmarkerind(Gint *value);
Gint ginqmarkersize(Gfloat *value);
Gint ginqmarkertype(Gint *value);
Gint ginqmaxntrannum(Gint *value);
Gint ginqntrannum(Gint bufSize, Gint start, Gintlist *numbers, Gint *count);
Gint ginqntran(Gint num, Gtran *value);
Gint ginqactivews(Gint maxIds, Gint start, Gintlist *wsids, Gint *actualIds);
Gint ginqopenws(Gint maxIds, Gint start, Gintlist *wsids, Gint *actualIds);
Gint ginqopst(Gopst *value);
Gint ginqpatheight(Gpoint *value);
Gint ginqpatrefpt(Gpoint *value);
Gint ginqpatwidth(Gpoint *value);
Gint ginqtextalign(Gtxalign *value);
Gint ginqtextpath(Gtxpath *value);
Gint ginqtextcolorind(Gint *value);
Gint ginqtextfontprec(Gtxfp *value);
Gint ginqtextind(Gint *value);
Gint ginqwsmaxnum(Gwsmax *value);

Gint ginqcolorfacil(Gwstype wsType, Gint buffSize, Gint *numColorIndices, Gcofac *value);
Gint ginqdisplaysize(Gwstype wsType, Gdspsize *value);
Gint gsetfillrep(Gint wsId, Gint index, const Gflbundl *value);
Gint ginqfillrep(Gint wsId, Gint index, Ginqtype type, Gflbundl *value);
Gint ginqfillindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint ginqfillfacil(Gwstype wsType, Gint buffSize, Gint *facilSize, Gflfac *value);
Gint ginqpredlinerep(Gwstype wsType, Gint index, Glnbundl *value);
Gint ginqpredmarkerrep(Gwstype wsType, Gint index, Gmkbundl *value);
Gint ginqpredtextrep(Gwstype wsType, Gint index, Gtxbundl *value);
Gint ginqpredfillrep(Gwstype wsType, Gint index, Gflbundl *value);
// Copies up to buffSize color indices in top-to-bottom row order.
Gint ginqpredpatrep(Gwstype wsType, Gint index, Gint buffSize, Gptbundl *value);
Gint gsetpatrep(Gint wsId, Gint index, size_t capacity, const Gptbundl *value);
Gint ginqpatrep(Gint wsId, Gint index, Ginqtype type, size_t capacity, Gptbundl *value);
Gint ginqpatindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint ginqpatfacil(Gwstype wsType, Gint *predefined);
Gint ginqsegfacil(Gwstype wsType, Gint *priorities);
Gint ginqpredcolorrep(Gwstype wsType, Gint index, Gcobundl *value);
Gint gsetlinerep(Gint wsId, Gint index, const Glnbundl *value);
Gint ginqlinerep(Gint wsId, Gint index, Ginqtype type, Glnbundl *value);
Gint ginqlineindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint ginqlinefacil(Gwstype wsType, Gint buffSize, Gint *numLineTypes, Glnfac *value);
Gint gsetmarkerrep(Gint wsId, Gint index, const Gmkbundl *value);
Gint ginqmarkerrep(Gint wsId, Gint index, Ginqtype type, Gmkbundl *value);
Gint ginqmarkerindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint ginqmarkerfacil(Gwstype wsType, Gint buffSIze, Gint *numMarkerTypes, Gmkfac *value);
Gint gsettextrep(Gint wsId, Gint index, const Gtxbundl *value);
Gint ginqtextrep(Gint wsId, Gint index, Ginqtype type, Gtxbundl *value);
Gint ginqtextindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count);
Gint ginqtextfacil(Gwstype wsType, Gint buffSize, Gint *numFontPrecs, Gtxfac *value);
Gint ginqmaxwssttables(Gwstype wsType, Gwstables *value);

Gint gselntran(Gint value);
Gint gsetasf(Gasfs *value);
Gint gsetcharexpan(Gfloat value);
Gint gsetcharheight(Gfloat value);
Gint gsetcharspace(Gfloat value);
Gint gsetcharup(Gpoint *value);
Gint gsetclip(Gclip value);
Gint gsetfillcolorind(Gint value);
Gint gsetfillind(Gint value);
Gint gsetfillstyle(Gflinter value);
Gint gsetfillstyleind(Gint value);
Gint gsetlinecolorind(Gint value);
Gint gsetlineind(Gint value);
Gint gsetlinetype(Gint value);
Gint gsetlinewidth(Gfloat value);
Gint gsetmarkercolorind(Gint value);
Gint gsetmarkerind(Gint value);
Gint gsetmarkersize(Gfloat value);
Gint gsetpatsize(Gpoint *size);
Gint gsetpatrefpt(Gpoint *reference);
Gint gsetmarkertype(Gint value);
Gint gsettextalign(Gtxalign *value);
Gint gsettextpath(Gtxpath value);
Gint gsettextcolorind(Gint value);
Gint gsettextfontprec(Gtxfp *fontPrec);
Gint gsettextind(Gint value);
Gint gsetviewport(Gint transform, Glimit *value);
Gint gsetwindow(Gint tranId, Glimit *value);

Gint gopenws(Gint wsId, const Gconn *connId, Gwstype wsType);
Gint gclosews(Gint wsId);

Gint gactivatews(Gint wsId);
Gint gclearws(Gint wsId, Gclrflag flag);
Gint gdeactivatews(Gint wsId);
Gint gmessage(Gint wsId, const Gchar *text);
Gint gupdatews(Gint wsId, Gregen flag);

Gint ginqcolorindices(Gint wsId, Gint sizeIndices, Gint start, Gintlist *indices, Gint *numIndices);
// The legacy inquiry returns the requested representation.
Gint ginqcolorrep(Gint wsId, Gint index, Gcobundl *value);
Gint ginqcolorrepvalue(Gint wsId, Gint index, Ginqtype type, Gcobundl *value);
Gint ginqpixelarraydim(Gint wsId, const Grect *rectangle, Gipoint *dimensions);
// Output rows start at upperLeft, run left to right, and advance down.
// Outside pixels have index -1. Capacity is in color indices.
Gint ginqpixelarray(Gint wsId, const Gpoint *upperLeft, const Gipoint *dimensions,
    size_t capacity, Gpxarray *value);
Gint ginqpixel(Gint wsId, const Gpoint *point, Gint *color);
Gint ginqtextextent(Gint wsId, Gpoint *pos, const Gchar *text, Gextent *value);
Gint ginqwsconntype(Gint wsId, Gint buffSize, Gint *ctSize, Gwsct *ct);
Gint ginqwscategory(Gwstype wsType, Gwscat *value);
typedef struct Gnumdev
{
    Gint locator;
    Gint stroke;
    Gint valuator;
    Gint choice;
    Gint pick;
    Gint string;
} Gnumdev;

Gint ginqnumavailinput(Gwstype wsType, Gnumdev *value);

typedef enum Gvpri { GHIGHER, GLOWER } Gvpri;

Gint gsetviewportinputpri(Gint transform, Gint reference, Gvpri priority);

typedef enum Gimode { GREQUEST, GSAMPLE, GEVENT } Gimode;
typedef enum Gesw { GECHO, GNOECHO } Gesw;

typedef enum Gechoattribute { GECHO_CURRENT, GECHO_SPECIFIED } Gechoattribute;

typedef struct Glineecho
{
    Gechoattribute attributes;
    Glnbundl line;
    Gint index;
    Gasf typeSource;
    Gasf widthSource;
    Gasf colorSource;
} Glineecho;

typedef enum Glocechoshape { GLOC_ECHO_LINE, GLOC_ECHO_FILL } Glocechoshape;

typedef struct Gfillecho
{
    Gechoattribute attributes;
    Gflbundl fill;
    Gint index;
    Gasf interiorSource;
    Gasf styleSource;
    Gasf colorSource;
} Gfillecho;

typedef struct Gdefloc
{
    Gint promptEchoType;
    Glimit echoArea;
    Gpoint position;
    Gimode mode;
    Gesw echo;
    Glineecho lineEcho;
    Glocechoshape rectangleEcho;
    Gfillecho fillEcho;
    Guint supportedPromptEchoTypes; // Bit n - 1 represents prompt and echo type n.
} Gdefloc;

Gint ginqdefloc(Gwstype wsType, Gint device, Gdefloc *value);

typedef struct Gmarkecho
{
    Gechoattribute attributes;
    Gmkbundl marker;
    Gint index;
    Gasf typeSource;
    Gasf sizeSource;
    Gasf colorSource;
} Gmarkecho;

typedef struct Gdefstroke
{
    Gint promptEchoType;
    Glimit echoArea;
    Gint maxPoints;
    Gimode mode;
    Gesw echo;
    Gint editingPosition;
    Gpoint interval;
    Gfloat timeInterval;
    Glineecho lineEcho;
    Gmarkecho markerEcho;
    Guint supportedPromptEchoTypes;
} Gdefstroke;

Gint ginqdefstroke(Gwstype wsType, Gint device, Gdefstroke *value);

typedef struct Gdefval
{
    Gint promptEchoType;
    Glimit echoArea;
    Gfloat value;
    Gfloat low;
    Gfloat high;
    Gimode mode;
    Gesw echo;
    Guint supportedPromptEchoTypes;
} Gdefval;

Gint ginqdefval(Gwstype wsType, Gint device, Gdefval *value);

typedef struct Gdefchoice
{
    Gint promptEchoType;
    Glimit echoArea;
    Gint maxChoices;
    Gimode mode;
    Gesw echo;
    const Gint *prompts; // One 0 or 1 entry per choice for type 2.
    const Gchar *const *strings; // One string per choice for types 3 and 4.
    Guint supportedPromptEchoTypes;
    Gint menuSegment;
    const Gint *pickIdentifiers; // One pick identifier per choice for type 5.
} Gdefchoice;

Gint ginqdefchoice(Gwstype wsType, Gint device, Gdefchoice *value);

typedef struct Gdefpick
{
    Gint promptEchoType;
    Glimit echoArea;
    Gimode mode;
    Gesw echo;
    Guint supportedPromptEchoTypes;
} Gdefpick;

Gint ginqdefpick(Gwstype wsType, Gint device, Gdefpick *value);

typedef struct Gdefstring
{
    Gint promptEchoType;
    Glimit echoArea;
    Gint maxCharacters;
    Gint cursor;
    Gimode mode;
    Gesw echo;
} Gdefstring;

Gint ginqdefstring(Gwstype wsType, Gint device, Gdefstring *value);

typedef struct Gloc
{
    Gint transform;
    Gpoint position;
} Gloc;

typedef enum Gistat { GOK, GNONE } Gistat;

typedef struct Gqloc
{
    Gistat status;
    Gloc loc;
} Gqloc;

Gint greqloc(Gint wsId, Gint device, Gqloc *value);
Gint gsampleloc(Gint wsId, Gint device, Gloc *value);

typedef struct Gqstroke
{
    Gistat status;
    Gint transform;
    size_t count;
} Gqstroke;

Gint greqstroke(Gint wsId, Gint device, Gpoint *points, size_t capacity, Gqstroke *value);
Gint gsamplestroke(Gint wsId, Gint device, Gpoint *points, size_t capacity, Gqstroke *value);

typedef struct Gqval
{
    Gistat status;
    Gfloat value;
} Gqval;

Gint greqval(Gint wsId, Gint device, Gqval *value);
Gint gsampleval(Gint wsId, Gint device, Gfloat *value);

typedef enum Gcstat { GC_OK, GC_NOCHOICE, GC_NONE } Gcstat;

typedef struct Gchoice
{
    Gcstat status;
    Gint choice;
} Gchoice;

Gint greqchoice(Gint wsId, Gint device, Gchoice *value);
Gint gsamplechoice(Gint wsId, Gint device, Gchoice *value);
Gint greqstring(Gint wsId, Gint device, Gchar *text, size_t capacity, Gistat *status);
Gint gsamplestring(Gint wsId, Gint device, Gchar *text, size_t capacity);

typedef struct Gpick
{
    Gint segment;
    Gint identifier;
} Gpick;

typedef enum Gpstat { GP_OK, GP_NOPICK, GP_NONE } Gpstat;

typedef struct Gqpick
{
    Gpstat status;
    Gpick pick;
} Gqpick;

Gint greqpick(Gint wsId, Gint device, Gqpick *value);
Gint gsamplepick(Gint wsId, Gint device, Gqpick *value);

typedef enum Giclass
{
    GNCLASS, GLOCATOR, GISTROKE, GVALUATOR, GCHOICE, GPICK, GISTRING
} Giclass;

typedef struct Gevent
{
    Gint wsId;
    Gint device;
    Giclass inputClass;
} Gevent;

Gint gawaitevent(Gfloat timeout, Gevent *event);
Gint gflushevents(Gint wsId, Giclass inputClass, Gint device);
Gint ggetloc(Gloc *value);
Gint ggetval(Gfloat *value);
Gint ggetchoice(Gchoice *value);
Gint ggetpick(Gqpick *value);
Gint ggetstroke(Gpoint *points, size_t capacity, Gqstroke *value);
Gint ggetstring(Gchar *text, size_t capacity);

typedef enum Gsimultev { GNOMORE, GMORE } Gsimultev;
Gint ginqmoreevents(Gsimultev *events);
Gint ginqinputoverflow(Gevent *source);

Gint gsetlocmode(Gint wsId, Gint device, Gimode mode, Gesw echo);
Gint gsetstrokemode(Gint wsId, Gint device, Gimode mode, Gesw echo);
Gint gsetvalmode(Gint wsId, Gint device, Gimode mode, Gesw echo);
Gint gsetchoicemode(Gint wsId, Gint device, Gimode mode, Gesw echo);
Gint gsetpickmode(Gint wsId, Gint device, Gimode mode, Gesw echo);
Gint gsetstringmode(Gint wsId, Gint device, Gimode mode, Gesw echo);

Gint ginitloc(Gint wsId, Gint device, const Gloc *initial, const Gdefloc *setup);
Gint ginitstroke(Gint wsId, Gint device, Gint transform, const Gpoint *initial,
    size_t count, const Gdefstroke *setup);
Gint ginitval(Gint wsId, Gint device, const Gdefval *setup);
Gint ginitchoice(Gint wsId, Gint device, Gint initial, const Gdefchoice *setup);
Gint ginitpick(Gint wsId, Gint device, const Gpick *initial, const Gdefpick *setup);
Gint ginitstring(Gint wsId, Gint device, const Gchar *initial, const Gdefstring *setup);

Gint ginqlocst(Gint wsId, Gint device, Gloc *initial, Gdefloc *setup);
Gint ginqstrokest(Gint wsId, Gint device, Gint *transform, Gpoint *initial,
    size_t capacity, size_t *count, Gdefstroke *setup);
Gint ginqvalst(Gint wsId, Gint device, Gdefval *setup);
Gint ginqchoicest(Gint wsId, Gint device, Gint *initial, Gdefchoice *setup);
Gint ginqpickst(Gint wsId, Gint device, Gpick *initial, Gdefpick *setup);
Gint ginqstringst(Gint wsId, Gint device, Gchar *initial, size_t capacity, Gdefstring *setup);
Gint ginqwsclass(Gwstype wsType, Gwsclass *value);
Gint ginqwsst(Gint wsId, Gwsstate *value);
Gint ginqdefdeferst(Gwstype wsType, Gdefer *value);
Gint gsetdeferst(Gint wsId, Gdefmode defmode, Girgmode irgmode);
Gint ginqwsdeferupdatest(Gint wsId, Gwsdus *value);
Gint ginqwstran(Gint wsId, Gwsti *value);

Gint gsetcolorrep(Gint wsId, Gint index, Gcobundl *value);

Gint gexchangeibm7371pen(Gint wsId, const Gcobundl *ink,
    Gibm7371penhandler handler, void *context);
Gint gsetwsviewport(Gint wsId, Glimit *value);
Gint gsetwswindow(Gint wsId, Glimit *value);

Gint gcellarray(Grect *rect, Gidim *dims, Gint *colors);
Gint gfillarea(Gint numPoints, Gpoint *points);
// Built-in GDPs use a null or empty data record.
Gint ggdp(Gint numPoints, Gpoint *points, Gint gdpId, Ggdprec *data);
Gint garc(const Gpoint *start, const Gpoint *through, const Gpoint *end);
Gint gchord(const Gpoint *start, const Gpoint *through, const Gpoint *end);
Gint gsector(const Gpoint *start, const Gpoint *through, const Gpoint *end);
Gint gcircle(const Gpoint *center, const Gpoint *circumference);
// The two tips define perpendicular world-coordinate semiaxes.
Gint gellipse(const Gpoint *center, const Gpoint *axisXTip, const Gpoint *axisYTip);
Gint gopencurve(Gint count, const Gpoint *points);
Gint gclosedcurve(Gint count, const Gpoint *points);
Gint gpolyline(Gint numPoints, Gpoint *points);
Gint gpolymarker(Gint numPoints, Gpoint *points);
Gint gtext(Gpoint *start, const Gchar *text);

#if defined(__cplusplus)
}
#endif

#if defined(GKS_X11)
#include <gks/x11.h>
#endif
#if defined(GKS_WIN32) || defined(GKS_DIRECT2D)
#include <gks/win32.h>
#endif
#if defined(GKS_DIRECT2D)
#include <gks/direct2d.h>
#endif

#endif
