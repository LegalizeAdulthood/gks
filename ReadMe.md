Basic GKS implementation

[ANSI Standard Functional Description](https://bitsavers.org/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)

The default build includes SVG input and output, PNG output, and Hershey
stroke fonts. To opt out of the default vcpkg features, configure with
`-DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=ON`.

## Building against preinstalled dependencies

For a package build with vcpkg manifest mode disabled, set
`-DGKS_FEATURES="win32;svg-png;hershey-fonts"` to select features
explicitly. Use the names from the source manifest and ensure the
corresponding dependencies are installed. An empty list selects only the
base features. Source presets continue to use the vcpkg manifest settings.

## Using an installed GKS package

Point `CMAKE_PREFIX_PATH` at the GKS install prefix and make the dependencies
available through the same toolchain or search path. Enable C++ in the
CMake project so it can link the C++ implementation, even when the
application uses only C sources.

```cmake
find_package(GKS 1 CONFIG REQUIRED)
target_link_libraries(my_application PRIVATE GKS::gks GKS::gks-error)
```

Applications that define `gerrorhand` link `GKS::gks` by itself.

## Installing the vcpkg overlay

Set `VCPKG_OVERLAY_PORTS` to this checkout's `ports` directory when
configuring a vcpkg consumer. The directory supplies the GKS, CGM, and
Hershey ports. Add `gks` to the consumer's manifest dependencies. The GKS
port builds static libraries using the selected triplet's CRT and
dependency linkage. It enables `svg-png` and `hershey-fonts` by default.

To select the Win32 GDI workstation, use this dependency entry.

```json
{ "name": "gks", "features": ["win32"] }
```

Use `x11` for the Xlib workstation on Linux. Find and link the package
as shown above.

## Optional X11 workstation

With vcpkg, select the `x11` feature to install `libx11`, `libxrender`,
and `libxi` and enable the Xlib workstation. From the source directory, configure, build, and test:

```sh
cmake --workflow --preset x11
```

On Linux, the vcpkg port normally uses the system X11 development
libraries. Install those libraries before configuring the feature.

Prefix the X display connection with `xrender:` to antialias eligible
solid lines and fills. `xrender:` alone uses the default display. The
workstation uses Xlib when XRender is unavailable.

Prefix the display connection with `xinput2:<display>` to use a
uniquely identified pressure device. Use `xinput2=<id>:<display>` to
select one explicitly. The optional `xrender:` prefix goes first. X11
uses core pointer input if no matching device is available.

## Optional Win32 workstation

On Windows, select the `win32` feature to enable the GDI workstation. It
uses the GDI and windowing libraries from the Windows SDK. From the source
directory, configure, build, and test:

```sh
cmake --workflow --preset win32
```

## Dial valuator sensitivity

A turn of 256 relative device counts spans the valuator range configured
with `ginitval`. Open `GWSTYPE_X11_DIALS` for nine numbered valuators.
Use `dials=<id>:<display>` for one nine-axis XInput device, or
`dials=<top>,<middle>,<bottom>:<display>` for three devices. Axes
are ordered by axis number within each row. Use a negative device ID
to reverse its direction, or zero for a keyboard-only row in a
three-row list. The dial prefix follows any `xrender:` and `xinput2:`
options. With no valid mapping, the workstation still opens with nine
valuators and keyboard REQUEST input. Open it again to bind a device
that was removed or disabled. Each dial starts at its initial value.
Fractional motion carries across samples. At a range limit, turning
back moves the measure immediately. The [nine-dial example](examples/nine_dials/README.md)
shows connection strings and REQUEST and EVENT operation.

## DXF input workstation

Open `GWSTYPE_DXF_INPUT` with an ASCII DXF path and replay its items
with `ggetgksm`, `greadgksm`, and `ginterpret`. It reads lines,
2D polylines and bulges, circles, arcs, and block inserts from model
space. It resolves entity and layer colors, BYBLOCK inheritance, and
visible layers. Visible entities outside this subset cause a
metafile input error.

The default fits the drawing with its aspect ratio intact. For a
physical plot use a connection such as `scale=0.5:plan.dxf` for half
size. The input uses DXF `$INSUNITS`, or an explicit `units=mm:`,
`units=cm:`, `units=m:`, `units=in:`, or `units=ft:` prefix for
a unitless drawing. An explicit unit also overrides the file setting.
Replay applies the physical size to active workstations with physical
coordinates, including HP-GL. It reports a viewport error if the
requested scale cannot fit the output.

## SVG input workstation

Open `GWSTYPE_SVG_INPUT` with a file path and replay its items through
the GKS metafile API. The input reads static paths, rectangles, circles,
ellipses, lines, polylines, and polygons. It applies group and element
transforms, maps the view box and its aspect ratio to the output, and
preserves even-odd and nonzero fills. Solid paints support hex, RGB,
and CSS color names. A clip path may contain one rectangle that stays
axis-aligned after transformation.

The supported subset uses butt caps and GKS stroke joins. Visible
text and images, stylesheets, gradients, patterns, filters, dashed
strokes, and partial opacity cause a metafile input error. SVGs made
by the GKS writer can be replayed when they use the supported geometry.

## Loadable outline fonts

Enable the `outline-fonts` vcpkg feature to load scalable faces with
FreeType. Include `<gks/outline_fonts.h>` and pass a UTF-8 path and a
zero-based face index to `GESC_LOAD_OUTLINE_FONT`. The escape is
available as soon as GKS opens. Loaded faces live until GKS closes.

```c
Goutlinefontload request = {"my-font.ttc", 0};
Gescin input = {0};
Gescout output = {0};
Gint font = 0;
input.workstation = (Gwsescapein){0, &request, sizeof(request)};
output.extension = &font;
if (gescape(GESC_LOAD_OUTLINE_FONT, &input, sizeof(font), &output, NULL) == 0)
{
    Gtxfp text_font = {font, GP_STROKE};
    gsettextfontprec(&text_font);
}
```

Stroke-capable workstations include registered faces in `ginqtextfacil`
and accept them in text bundles. The shared renderer maps each text
byte to its Latin-1 code point through the font's Unicode character map
when available. A byte without a mapping selects the missing glyph.

The registry owns the font data so retained segments can redraw or
copy after the source file is removed. A GKSM recording stores the
realized glyph fills, including counters, for playback in a separate
session. The recording uses the text attributes resolved at capture.

## Hershey stroke fonts

Use `gsettextfontprec` with a font index from `<gks/hershey_fonts.h>` and
precision `GP_STROKE` to select a Hershey face.
`ginqtextfacil` lists the available Hershey faces on stroke-capable
workstations. The existing font indices and defaults still apply.
The faces use the printable ASCII positions in the JHF files.

| GKS indices | JHF faces |
| --- | --- |
| -5000 to -5001 | futural, futuram |
| -5002 to -5004 | rowmans, rowmand, rowmant |
| -5005 to -5008 | timesr, timesrb, timesi, timesib |
| -5009 to -5011 | scripts, scriptc, cursive |
| -5012 to -5014 | gothiceng, gothicger, gothicita |

GKS uses the faces embedded in libhersheyfont by default, so deployed
applications can render the standard faces without separate JHF files.
To use custom JHF files, set `HERSHEY_FONTS_DIR` to their directory before
the first font inquiry or drawing call. Use the filenames in the table
with a `.jhf` extension.

The port installs the library, header, notices, and JHF files for
file-based loaders. It exports `hershey-fonts::hersheyfont` and
`hershey-fonts_DATA_DIR`. The library is GPL-2.0-or-later and the font
data has its own notices in `share/hershey-fonts/copyright`.

## PNG file workstation

Open `GWSTYPE_PNG` with an output path. The default image is 1024 by 768
pixels. Prefix the path with
`size=WIDTHxHEIGHT:` to select a different size, up to 16,777,216 pixels.
Cairo antialiases strokes, polygon edges, and loaded outline glyphs.
The picture is opaque RGB with its background set by color index zero.

Clear writes a nonempty picture and starts a fresh one. Update keeps the
picture open. Close writes any remaining picture, or a blank image if
no picture was written. The first frame uses the connection path.
Subsequent frames use numbered names such as `drawing-2.png`.

## Epson MX-80 Type II printer workstation

Open `GWSTYPE_MX80` with a file path to capture the printer byte stream.
Use `density=normal:` for 480 columns at 60 dpi or `density=double:` for
960 columns at 120 dpi. Normal density is the default. Both modes print
at 72 vertical dpi over an 8-inch wide, 11-inch form. GKS draws on a
square-pixel 120-dpi grid and maps the result to the printer's dot grid.
Light colors leave the paper unmarked.

Use MX-80 Type II or MX-80 F/T Type II graphics firmware with 11-inch
fanfold paper. Set the top of form and disable automatic line feed and
skip-over-perforation before sending the stream to the printer. Clear
and close send nonempty pictures with one form feed per picture.
Update leaves the current picture pending.

Both the MX-80 and LA34 accept
`serial:<flow>:<port>` for a configured serial endpoint. Use
`xonxoff`, `rtscts`, or `none` to match the printer or adapter.
For example, `density=double:serial:rtscts:COM4` uses the Epson
double-density encoder. Configure the port's speed, data bits, parity,
and stop bits beforehand. The Epson bit-image stream requires eight
data bits. A serial output error ends the current print job.

[Epson MX-80 Type II operation manual](https://files.support.epson.com/pdf/mx802_/mx802_u1.pdf)

## Tektronix 4014 locator echo

Use a `duplex:<device>` connection for locator input. Configure the
link to pass bytes unchanged and disable host echo. Prefix the
connection with `cr:`, `creot:`, or `no-terminator:` to match the
terminal's GIN strap.
Without a prefix, the driver accepts bare reports, CR, or CR followed
by EOT. For example, `creot:duplex:COM3` expects CR and EOT.

The 4014 uses the write-through beam for PET 4 locator lines and PET 5
rectangle outlines in REQUEST mode. The Enhanced Graphics Module uses
its native vector styles for both PETs. GIN reports retain 10-bit
precision in both terminal configurations. The serial link and the
terminal's Write-Thru Intensity control affect preview visibility.

[Tektronix 4014 user's manual](https://bitsavers.org/pdf/tektronix/401x/070-1647-00_4014_UsersMan_Nov79.pdf)

## Tektronix 4110 command family

The original 4112, 4113 and 4114 accept full five-byte 12-bit XY operands.
The B-series manual describes the same base format and signed packed
integers. Strings start with a packed byte count. The extended coordinate
modes documented for other models require their own firmware profile.

The driver uses straight TEK command streams. Configure the serial link's
speed, parity, stop bits and flow control to match the terminal before
opening a duplex connection. The terminal and serial link pace the stream.
A file connection captures command bytes. Block mode requires its own
framing, acknowledgments and retransmission and is not enabled.

[Original 4110 Series Command Reference](https://bitsavers.org/pdf/tektronix/411x/061-2566-03_4110_Series_Command_Reference_Nov1982.pdf)
[4110 Series Host Programmers Manual](https://bitsavers.org/pdf/tektronix/411x/070-4664-00_4110_Series_Host_Programmers_Manual_Jan1984.pdf)

## Tektronix graphics input devices

For native Locate or Stroke on a duplex connection, use
`tek-gin:<device>|duplex:<address>` as the connection string. Select
`keyboard` for keyboard Locate, `thumbwheels` for 4110-family thumbwheel
Locate, or `tablet0` and `tablet1` for an absolute tablet on the matching
peripheral port. Select `mouse` for a 4200-family mouse. The 4205 accepts
keyboard and mouse only. Stroke uses a tablet or mouse. The connection
prefix selects 12-bit coordinate mode and applies to regular opens.

## Tektronix 4115 workstation

Select `GWSTYPE_TEK4115`, `GWSTYPE_TEK4115_OPTION22`, or
`GWSTYPE_TEK4115_OPTION23` for a 1280 by 1024 terminal with four, six,
or eight graphics planes. The dedicated dialog overlay leaves all
installed planes available on the graphics surface.

The default connection uses 12-bit coordinates. Prefix the connection
with `tek32:` to select signed 32-bit operands. Both modes use a terminal
window in pixel-sized units and retain the same GKS viewport and physical
raster bounds. Duplex connections accept input in the selected mode and
use the 4115 dialog overlay for text entry.

[4110 Series Host Programmer's Manual](https://bitsavers.org/pdf/tektronix/411x/070-4664-00_4110_Series_Host_Programmers_Manual_Jan1984.pdf)

## Tektronix 4220 and 4230 workstation picture preservation

Use `GESC_TERMINAL_OPEN_PRESERVING` to keep the current view and
palette. Before opening, select a full-screen view on surface 1.
Use a window from (0,0) to (1023,767) on the 4224, or from (0,0) to
(1279,1023) on the 4225 and 4230 profiles. Match the surface's bit
planes to the workstation type. The standard 4235 uses four planes,
the standard 4237 uses twelve, and the remaining profiles use eight.

On a duplex connection GKS queries the current view's surface and
the surface definitions. Use three-character integer reports with
a carriage return or line feed as the report terminator. GKS rejects
incompatible or missing reports. For an output-only connection the
caller supplies the matching terminal setup.

## CalComp drum plotter workstations

Use `GWSTYPE_CALCOMP565` with a regular file path to record commands for the
Amsterdam adapter. The 565 profile uses 0.1 mm steps and a 250-step-per-second
limit. Its addressable plotting envelope is 11 inches across the carriage and
up to 120 feet along the paper. The origin assumes the operator has positioned
the pen at the left edge of the usable plotting area with paper loaded.

Use `GWSTYPE_CALCOMP563` for the 29.5-inch plotting width. It defaults to
0.010-inch steps at 200 steps per second. Prefix the path with
`step=0.005in:` or `step=0.1mm:` for the other documented gears, which
run at up to 300 steps per second. `step=0.010in:` selects the default
explicitly. The type inquiry reports the default and the open workstation
uses the viewport for the selected gearing.

Use `GWSTYPE_CALCOMP564` for the 29.5-inch plotter with fixed 0.005-inch
steps at up to 300 steps per second.

Use `GWSTYPE_CALCOMP566` for the 11-inch plotting width with fixed
0.005-inch steps at up to 300 steps per second.

The recording starts with `CALCOMP-DRUM 1 565 100`, identifying the format,
model, and step in micrometers. `OUT` sets the six adapter output bits using a
decimal mask, and `WAIT` holds that state for the given microseconds. The
file records timing for an external adapter. Use
`provider:/path/to/library|device-address` to send logical commands to a
hardware provider instead. Any 563 gearing prefix comes first. Closing
normally raises the pen and leaves the carriage in place. Use color
index 1 for ink and index 0 for paper. A clear discards queued output.
Start a new recording or load a fresh sheet to replace a transmitted plot.

[CalComp 563 instruction manual](https://www.pdp8online.com/pdp8cgi/query_docs/view.pl?id=190)
[Amsterdam CalComp 565](https://ub.fnwi.uva.nl/computermuseum/calcomp565.html)
[CalComp hardware providers and parallel-port sample](examples/calcomp_ppdev/ReadMe.md)
[CalComp 566 instruction manual](https://bitsavers.org/pdf/calcomp/Model_566_Plotter_Instruction_Manual_1963.pdf#page=8)
[CDC plotter specifications](https://bitsavers.org/pdf/cdc/3x00/periphIntf/60108800M_3000_Series_Peripheral_Equipment_Reference_Volume_2_Jan68.pdf#page=54)

## Tektronix 4116 workstation

Select `GWSTYPE_TEK4116` for the 25-inch direct-view storage terminal.
The terminal accepts 12-bit coordinates in both axes. GKS uses the
4096-by-3120 visible rectangle for monochrome vector graphics.
Picture-preserving open enters Tek mode. On duplex connections, PAGE
waits for a status report before drawing resumes. Small vector segments
use the refreshed display. Duplex connections check the largest free
contiguous memory block and keep an 8 KiB encoded refresh budget. The host
erases and replays segments that must be drawn into storage mode.
Duplex connections use native 12-bit thumbwheel reports for graphic
input and the refreshed dialog for keyboard entry.

[4110 Series Host Programmer's Manual](https://www.bitsavers.org/pdf/tektronix/411x/070-4664-00_4110_Series_Host_Programmers_Manual_Jan1984.pdf#page=19)
[Tekniques display specifications](https://w140.com/tekwiki/images/7/7e/Tekniques_Vol_8_No_01.pdf#page=11)

## Tektronix 4114 workstation

Select `GWSTYPE_TEK4114` for the 19-inch direct-view storage terminal.
The protocol accepts 12-bit addresses in both axes. GKS uses the
guaranteed visible rectangle from (0, 0) to (4095, 3127), with monochrome
vector facilities. A picture-preserving open enters Tek mode. On duplex
connections, PAGE waits for a status report before drawing can resume.
Terminal-resident vector segments run in refresh mode. Changes that need
the stored image removed use PAGE and replay the retained picture.
Graphic input uses 4010 GIN reports. Keyboard prompts use the terminal's
refreshed dialog area and leave stored drawing intact.

[Tektronix 4114 host programmer manual](https://bitsavers.org/pdf/tektronix/411x/4114/061-2564-01_4114_HostPgmg_Feb83.pdf)

## Tektronix 4113 workstation

The 4113 uses a 640 by 480 color raster with 12-bit terminal addresses.
Select `GWSTYPE_TEK4113` for three planes or `GWSTYPE_TEK4113_OPTION21`
for four. Standard open reserves one plane for the dialog overlay so
that prompts can leave the graphics intact. The graphics surface
exposes four indices on the base terminal and eight with Option 21.
Realized color inquiries report nominal 4-bit primary levels. Index zero
sets the background behind the graphics surface.

Raster writes select the graphics planes. Standard duplex connections
read unknown pixels with SAVE RUN. Write-only connections can return
pixels already recorded by the driver.

Vector segments share the original 4110 display-list commands. Raster
segments, segments beyond the resident memory budget, and segments on
picture-preserving connections use host replay.

[Tektronix 4113 host programmer manual](https://bitsavers.org/pdf/tektronix/411x/061-2616-01_4113_Host_Programmers_Manual_Oct_1982.pdf)

## Tektronix 4112 workstation

The 4112 uses a 640 by 480 monochrome raster and accepts 12-bit
terminal addresses. Standard open gives two of the three bit planes to
graphics and one to a dialog overlay. The graphics surface exposes four
indices. The driver maps RGB requests to the original 4112 gray levels.

For standard duplex connections the driver reads unknown pixels using
SAVE RUN and the graphics surface's pixel viewport. The workstation uses
a conservative resident display-list budget for base-memory terminals.
Raster cells and operations outside that budget use host replay.

[4112 raster and address space](https://w140.com/tekwiki/images/2/20/061-2566-03.pdf#page=643)
[4112 gray-level bands](https://w140.com/tekwiki/images/2/20/061-2566-03.pdf#page=614)

## Tektronix 4111 workstation

The 4111 profile uses a 1024 by 768 raster with 16 indexed colors. The
command reference gives those pixel bounds explicitly for the 4111.
The Tektronix product chart and the Galadriel implementation report
agree. A November 1985 service note lists a height of 780.

The driver uses the documented 12-bit compatibility format and escapes
DEL coordinate bytes. The command reference lists other models for the
extended coordinate mode switch. A 4111 firmware trace is needed before
enabling it.

A standard open on a duplex connection reads unknown pixels with the
normalized pixel viewport transfer to the host port. Captures and
preserving opens can read pixels known from GKS raster output.

[Tektronix pixel data formats](https://w140.com/tekwiki/images/d/d7/070-5141-01.pdf#page=90)
[Tektronix coordinate modes](https://w140.com/tekwiki/images/d/d7/070-5141-01.pdf#page=240)

[Tektronix 4110/4120 command reference, 070-5141-01](https://w140.com/tekwiki/images/d/d7/070-5141-01.pdf#page=177)
[Tektronix product chart](https://w140.com/tekwiki/images/9/9e/Tektronix_4100_graphics_terminals_and_workstations.pdf)
[Tektronix service note](https://www.manualslib.com/manual/4101372/Tektronix-4100-Series.html)
[Galadriel display characteristics](https://bitsavers.org/pdf/usenix/USENIX_1986_Winter_Technical_Conference_Proceedings_198601.pdf#page=16)

## Windows Direct2D workstation

Select the optional `direct2d` vcpkg feature to build `GWSTYPE_DIRECT2D`
on Windows. A null or empty connection opens a window and uses a hardware
render target when available. A connection such as `wic:640x480` renders to
an off-screen software bitmap. Use the WIC connection for GKS pixel
inquiries. It supports dimensions from 2 through 4096 pixels per side.

The window supports GKS input, logical display coordinates, the borrowed
HWND inquiry, and redraw notifications. Use `GWSTYPE_WIN32` for the GDI
drawing escape.

## DEC LA34 printer workstation

Open `GWSTYPE_LA34` with a file path to capture the byte stream for a
graphics-capable LA34-AA. The driver uses an 8-inch by 11-inch drawable
area at 132 horizontal dpi and 72 vertical dpi. It draws at square
132 dpi before resampling to the printer grid. Dark colors print as
ink, and light colors leave the paper unmarked.

Set the printer to the top of form and configure the transport to honor
the printer's flow control before sending the stream. Clear and close
each print any pending nonempty picture and advance one form. Update
keeps the picture pending.

[DECwriter IV technical manual, Appendices C and D](https://www.bitsavers.org/www.computer.museum.uq.edu.au/pdf/EK-LA34S-TM-001%20DECwriter%20IV%20Series%20Technical%20Manual.pdf#page=178)
[DEC VK100 technical manual, hardcopy data stream](https://www.bitsavers.org/www.computer.museum.uq.edu.au/pdf/EK-VK100-TM-001%20VK100%20Technical%20Manual.pdf#page=163)

## IBM 7371 two-pen plotter workstation

Use `curves:` after paper and ink options on a 7371 that supports the
HP 7470A circular instructions. Eligible arcs and hollow circles use
`AA` and `CI`. Other shapes keep the shared renderer.

Open `GWSTYPE_IBM7371` with a filename for a classic HP-GL capture.
ANSI A is the default. Prefix the connection with `paper=A4:` to
select ISO A4. The drawable bounds come from the HP 7470A reference
and need measurement on the IBM plotter. The default pens are black
and red. Use `ink=RRGGBB:` after the optional paper prefix to describe
the installed second ink. Color index zero leaves paper unmarked.

For an already configured RS-232 port use `duplex:<device>`. IBM PC
GKS documents 9600 baud and 8N1 for its setup. Configure the port and
flow control externally. `locator:duplex:<device>` opts into the HP-GL
panel locator sequence. Use a request on device 1, move the pen with
the panel controls, then press ENTER. Requests time out after 30 seconds. Buffer polling remains
disabled pending verification on the IBM model.

Use `pen-change:duplex:<device>` to enable pen exchange. Set
`Gescin.ibm7371PenExchange` with the workstation ID, a pointer to the
replacement ink, the confirmation callback, and its context. Pass the
record to `gescape` with `GESC_IBM7371_EXCHANGE_PEN`, a zero output buffer
size, and a null output record. The `gexchangeibm7371pen` convenience
function prepares the same record. With both features selected, put
`locator:` before `pen-change:`.
The operation writes the queued drawing, raises and returns the pen,
then calls the application to confirm that the plotter has stopped
and that the pen is parked. A second call requests the replacement
itself. The application returns zero at either stage to decline.
The workstation updates realized ink only after both acknowledgements.
Run the exchange from the controlling application and keep other GKS
calls out of its callbacks.

Use update to write queued marks. Clear or regeneration can replace
unsent drawing. Once a sheet has received marks, start a new job
with fresh paper before replay. An ambiguous interrupted transfer
also requires a new job. Physical verification is in slice 20.37.

[HP 7470A Interfacing and Programming Manual](https://scruss.com/wordpress/wp-content/uploads/2014/03/HP-7470A_Graphics_Plotter-Interfacing_and_Programming_Manual.pdf)
[NPS IBM 7371 and 7372 programming example](https://upload.wikimedia.org/wikipedia/commons/0/0b/Function_plotting_software_for_the_IBM-PC_and_IBM-7371-7372_plotters_%28IA_functionplotting00andr%29.pdf)

## PostScript file workstation

Open `GWSTYPE_POSTSCRIPT` with an output filename. The portable driver
writes Level 2 PostScript with DSC 3.0 document and page comments.
The default is color, portrait US Letter media with an 18-point margin
on each side. Prefix the filename with `landscape:` for landscape or
`gray:` for grayscale. Combine the prefixes as
`landscape:gray:drawing.ps`. Workstation viewport coordinates are
PostScript points at 72 points per inch, measured from the drawable
origin. A GKS clear commits a nonempty page. Close commits the last
page and writes the trailer. Updates can regenerate the pending page.

The workstation uses native paths, markers, repeating patterns and
cell images. Font 1 at string precision uses Courier with ISO Latin-1
for rightward text with zero extra character spacing. Other text uses
GKS strokes. Hatch fills use the shared GKS hatch geometry.

## EPS file workstation

Open `GWSTYPE_EPS` with an output filename. The workstation writes
one Level 2 EPSF 3.0 illustration per file, with integer and fractional
painted bounds in its header. It shares the PostScript renderer.
The default is color portrait with a zero-margin 543 by 790 point
drawable area from the Starlink A4 EPSF profile. Use `landscape:` for
Starlink's rotated landscape coordinates and `gray:` for grayscale.
For example, use `landscape:gray:drawing.eps`. Workstation viewport
coordinates are measured in points.

A nonempty clear completes the current file. The next illustration
uses a numbered filename such as `drawing-2.eps`. Derived filenames
are created exclusively. GKS updates regenerate the pending frame
when required. Close writes the pending illustration, or an empty
file with an EPS header and zero bounds when the connection was
unused.

The host document supplies the page and background. EPS paints a
nonwhite GKS background when the frame has visible drawing. Native
Courier text uses glyph bounds that cover Adobe Courier and the
Ghostscript substitute. These bounds can be conservative for rotated
glyph outlines or other font substitutions.

## PDF file workstation

Open `GWSTYPE_PDF` with an output filename. The workstation writes
PDF 1.4 with a classic cross-reference table. The default is color,
portrait US Letter with an 18-point drawable margin. The
`landscape:` and `gray:` prefixes select landscape and grayscale.
A nonempty GKS clear commits a page. Close finishes the document.
Closing an unused connection writes one blank page.

The renderer uses native paths, markers, tiling patterns, and image
XObjects. Native Courier string text has a Latin-1 Unicode mapping.
Other text uses GKS strokes. Hatch fills use shared hatch geometry.

Add `pdf-flate` to `VCPKG_MANIFEST_FEATURES` to build with zlib.
For example, a Win32 configure preset can specify `win32;pdf-flate`.
In an enabled build, use `flate:` to request compressed streams.
Combine prefixes in order, for example `landscape:gray:flate:output.pdf`.
Streams that would grow under compression are written uncompressed.

## SVG file workstation

Open `GWSTYPE_SVG` with a filename such as `drawing.svg`. The
workstation writes standalone UTF-8 SVG on a 500-by-500 logical
canvas. A nonempty GKS clear finishes the current frame. Later frames
use numbered files such as `drawing-2.svg`. Close finishes the pending
frame. Closing an unused connection writes one blank SVG.

Use `gray:` for grayscale. Paths, markers, fills, and tiles use SVG
geometry. Qualified Courier strings remain text. Other text uses GKS
strokes, and hatch fills use the shared GKS spans.

Cell arrays use grouped vector runs by default. Use `png:drawing.svg`
or `gray:png:drawing.svg` to request embedded PNG images. The renderer
uses vector runs if PNG encoding fails.

## Windows Metafile workstation

Enable the `win32` feature and open `GWSTYPE_WMF` with a filename
such as `drawing.wmf`. The workstation writes classic placeable WMF.
It uses a 500-by-500 logical extent at 75 logical units per inch.

A nonempty clear finishes the current frame. Subsequent frames use
names such as `drawing-2.wmf`. Close writes the pending frame or one
blank file for an unused connection.

Use `gray:` for grayscale. The workstation records vector paths,
markers and fills, and embeds device-independent bitmaps for cell
arrays. Qualified string-precision text uses Windows-1252 font
records and other text uses GKS strokes. Dash and hatch geometry
keeps its spacing when the drawing is scaled.

## Tektronix 4663 interactive digital plotter workstation

Open `GWSTYPE_TEK4663` with a filename to record an addressed serial
stream. The default is Format 3 with a horizontal C sheet, Drafting
margins and Full Page aspect ratio. Configure the plotter's Parameter
Entry card to match the selected media, orientation and format, with
ESC attention and DEL IGNORE off. The capture cannot verify the card
settings. Use `duplex:<device>` for an externally configured RS-232
endpoint. The 4663's optional GPIB interface is separate follow-up
work.

Connection options are parsed in this order. Use `address=A:` through
`address=H:`, then optional `paper=C:`, `paper=B:`, `paper=A:`,
`paper=A2:`, `paper=A3:`, or `paper=A4:`. Use `margins=graphing:` and
`vertical:` when selected on the plotter. C and A2 portrait profiles
need physical qualification of their clipped bounds. `format=2:`
uses addressed ASCII vectors and ASCII replies. `format=3:` uses
packed Graph vectors and the compatible reply format. `format=4:`
uses the same Graph encoding with the restricted 4662 reply format.
Verification and locator input still use Format 2.

Configure the two loaded inks with `pens=RRGGBB,RRGGBB:`. `option31:`
enables the 4663's circular interpolator. With Format 2, add
`option32:` after `option31:` when the character generator is installed.
The optional profile reserves font slot 12. The ID in
`<gks/tek4663_alpha.h>` selects the downloaded capital A.
An explicit `sheet-change:` requests manual media change at the end of a marked job. `roll=N:`
selects Option 36 roll advance at job close, with form length in
1/64-inch increments. Live roll sessions use Format 2 and check the
plotter's reported media readiness at open.

Duplex prefixes follow the drawing and media options. `flagging:`
uses DC1/DC3. `verify:` uses Format 2 to check identity, status, and
the full-page viewport. `locator:` enables request locator and
stroke input. `locator-modes:` also enables locator sample and event
modes. Input uses Format 2 and Continuous communication.
Alternatively, `block=N:` uses acknowledged blocks with a payload
limit from 16 to 512 bytes. Pick a block size suitable for the
available RAM. Use `reply=cr-eot:` or `reply=none:` when selected on
the plotter. The default output terminator is CR. Optional
`signature=X:` and `prompt=X:` follow the terminator setting and
must match the configured single characters. For example, use
`address=A:format=2:verify:locator:duplex:COM3`.

GKS updates write queued marks. Use a fresh sheet and reopen the
workstation after an ambiguous I/O failure. Physical verification of
both serial profiles and the installed options is tracked in slice
20.41.

[Tektronix 4663 Operator's Manual](https://w140.com/tekwiki/images/5/58/070-2670-00.pdf)

## Tektronix 4662 interactive digital plotter workstation

Open `GWSTYPE_TEK4662` with a filename for a binary capture of the
serial Continuous command stream. The standard profile uses one
pen and the non-Copy 15 by 10 inch page. Its 12-bit command grid
runs from (0, 0) through (4095, 2730). The plotter's physical
resolution and operator page settings determine the actual marks.
Color zero leaves paper unmarked.

Connection prefixes are optional and are parsed in the following
order. Use `address=A:` through `address=D:` to match the plotter.
Use `option31:` for the turret. Supply its eight loaded colors
in `pens=RRGGBB,...:` or supply a standard pen with `ink=RRGGBB:`.
For a turret with verified firmware level 5 or later, use
`firmware=N:` followed by an optional `speed=N:` in 10 mm/s steps
from 10 to 570. Use `units=modified:` for the alternate ADU grid.

Connect to an externally configured RS-232 endpoint with
`duplex:<device>`. Match line rate, parity, flagging, panel settings
and reply format before opening. Optional duplex prefixes, after
the drawing options, are `flagging:` for Option 31 DC1/DC3,
`verify:` to check SIZE and identification, and `block:` for
acknowledged Block delivery. Use `locator:` for requests or
`locator-modes:` to enable Continuous sample and event modes.
For sample mode, reserve the panel CALL switch for event or
request sessions. Reply settings follow these mode prefixes.
The default is CR. Use `reply=cr-eot:` or `reply=none:` to match
the device. Use `signature=X:` and `prompt=X:` for a configured
single-character signature or prompt. An example connection is
`address=A:block:locator:duplex:COM3`.

Update writes queued marks. Regeneration can replace unsent output.
Use a fresh sheet and session after marks have reached a sheet or
I/O has failed ambiguously. Qualify the panel, turret, pen dots,
serial settings, timing and a live GPIB adapter in physical slice
20.40. GPIB DAB/MSA and digitizing are exercised through the injected
controller interface. A file capture has no interactive locator.

[Tektronix 4662 Programmer's Reference](https://w140.com/tekwiki/images/5/51/070-4164-00.pdf)

## Tektronix 4661 calculator-bus plotter workstation

Open `GWSTYPE_TEK4661` with a filename to capture the Tektronix
21/31 calculator's Remote operations. The workstation is output
only. It uses the documented 15 by 10 inch drawing area with
0.005 inch steps. The default origin is at the lower left of
that area and the default ink is black. Color index zero leaves
paper unmarked.

Optional connection prefixes go in the order
`address=N:scale=X,Y:ink=RRGGBB:` before the filename or endpoint. Each prefix
can be omitted. The calculator address group defaults to `3`.
Use `full` or `half` for each axis and match the plotter's panel
settings. For example, `address=4:scale=half,full:ink=0000ff:job.txt`
records output for a plotter with X half scale and a blue pen.
The software uses a nominal pen spacing of two steps for wide
lines, dashes, filled spans and cell arrays.

The file starts with a header such as
`# 4661 ADDRESS 3 SCALE FULL,FULL`. Subsequent LF-delimited records are
`REMOTE dd` for pen operations or `REMOTE dd inches` for coordinate
operands. Decimal operands omit trailing fractional zeros and
keep every significant digit. Use a 21/31 calculator or a compatible
adapter to reproduce the operations. For manual replay, set the
plotter origin and panel first. For each coordinate record, enter
the operand as the calculator display value before issuing Remote
with the indicated two digits. See the manual's worked examples
for display normalization and the use of the retained X operand.

To use a calculator-bus bridge, open `duplex:<device>` after the
setup prefixes. The bridge receives the same LF-terminated header and
Remote records as a file capture. For each record it returns `OK\n`
after accepting the operation and becoming ready for another. The
bridge handles the calculator-bus signaling. A transfer error or
missing acknowledgment stops the job. Add `relative:` before the
endpoint for Remote 35 and 36 strokes.

Update transmits queued marks. Before ink is
transmitted, clear and regeneration can replace pending marks.
After marking or interrupted I/O, use a fresh sheet and a new job
for replay. Close leaves the pen raised and preserves the origin.
Live adapter signals and plotted results are covered by physical
verification slice 20.39.

[Tektronix 4661 Operator's Manual](https://w140.com/tekwiki/images/6/60/070-1804-00.pdf)

## IBM 7372 six-pen plotter workstation

Use `curves:` after paper and carousel options to enable compatible
HP 7475A arc and hollow-circle instructions. Solid interiors use the
shared renderer and the ink selected by the GKS fill color.

Open `GWSTYPE_IBM7372` with a filename for an HP-GL capture. ANSI A
is the default. Use `paper=A:`, `paper=A4:`, `paper=B:`, or
`paper=A3:` to choose the sheet. The drawable bounds are based on
the HP 7475A and are pending measurement on the IBM plotter.

The default station colors are black, red, green, blue, magenta
and cyan. Describe a loaded palette with six comma-separated
`RRGGBB` values using `pens=...:` after the optional paper prefix.
GKS realizes requested colors using the nearest loaded ink. Index
zero leaves the paper unmarked.

For externally configured RS-232 use `duplex:<device>`. IBM PC GKS
documents 9600 baud and 8N1 for its setup. Configure flow control
with the transport. Put `locator:` before `duplex:` to enable a
request on locator device 1. Move the pen with the panel controls
and press ENTER. The request times out after 30 seconds. One
example is `paper=B:locator:duplex:COM3`. The locator sequence is
pending verification on physical hardware. Serial credit polling
is disabled until the IBM reply format is verified.

The driver renders unsupported text and marker attributes with
vectors and draws fills with shared strokes. An update transmits
queued marks. Use a fresh sheet and open a new job to replay
after marking a sheet or after interrupted I/O. Physical checks
are listed in slice 20.38 of the workstation plan.

## CalComp 1043 GT plotter workstation

Open `GWSTYPE_CALCOMP1043GT` with a filename to capture integrated
CalComp PCI bytes. The OrCAD profile uses STX and ETX framing, radix 64,
and no checksum. The encoder limits records to 119 bytes including
framing. The receiver should use the capture's coordinate step size.
Live serial connections require the hardware checks tracked in plan
slice 20.36.

The default file profile uses an 8 by 10 inch drawable rectangle and
2032 PCI steps per inch. Set bounds for the loaded sheet with
`sheet=x,y,width,height,steps,orientation:filename`. Give the origin
and spans in PCI steps and the scale in steps per inch. Orientation
is `portrait` or `landscape`. Type-level display size reports the
default profile. An open workstation uses its selected drawable bounds.

The nominal palette assumes black, red, green, blue, yellow, cyan,
magenta and gray in slots 1 through 8. Color index zero leaves paper
unmarked. Lines and positioned dots use PCI pen motion. Wide lines,
dashes, outline markers, text, fills and indexed cells use shared
software rendering.

Drawing is deferred. Update writes pending marks and close ends a
marked job. Clear or regeneration can replace unsent drawing. Once
a job sends ink, open a new job on a fresh sheet before replaying
it. An interrupted record also requires a new job.

[OrCAD setup, Appendix E](https://www.bitsavers.org/pdf/orcad/OR9063C_OrCAD_Schematic_Design_Tools_Reference_Guide_V4.10_Aug91.pdf)
[Oce PCI command reference](https://files.lfpp.csa.canon.com/media/Assets/PDFs/TSS/external/9700_9800/98PGMR3_v1_m56577569830529457.PDF)

## CalComp 81 plotter workstation

Open `GWSTYPE_CALCOMP81` with a filename for a raw CalComp drawing
capture. The default is A4 sheet media. Use `paper=A3:`,
`paper=roll-A4:`, `paper=roll-A3:`, or `paper=roll-viewport:` before
the filename or serial connection to select a different profile.

The file contains native commands. An explicit
`starlink:duplex:<device>` endpoint uses the Starlink serial profile,
including bounded blocks and status replies. Configure the port
externally for the plotter. The 64-byte drawing block limit and
the interpretation of `A` as ready and `G` as busy with CR framing
are software profile assumptions pending physical verification.

The nominal WDT extents are 1900 by 2800 plotter units for A4 and
3380 by 2800 for A3 and viewport-length rolls. Install black, red,
green, blue, yellow, cyan, and magenta in slots 1 through 7 for the
default ink palette. Set colors are mapped to those nominal inks.
Index zero represents unmarked paper.

Clear can discard drawing still queued on a sheet. After
transmission, a sheet job needs fresh paper and a new connection
before clear or replay. A roll job advances the completed frame
before replay. In viewport-length mode the advance uses the
completed frame's X span.

Native text supports printable ASCII in the default plotter font
with nominal glyph metrics. Add `fonts:` after the optional paper
prefix when the alternate resident fonts are installed. Their IDs are
in `<gks/calcomp81_text.h>`. Other text uses shared strokes. An
ambiguous partial write stops the job. Establish a known parser
and media state on the hardware before starting another job.

[Starlink CalComp 81 driver](https://github.com/LegalizeAdulthood/starlink/tree/3dc54cb688014a25e284a2fe4b37d062a4e0c36a/libraries/gks/drivers/calcomp)

## HP 17623A tablet on HP 2623A and 2627A

Open either workstation with `tablet:duplex:<device>` to query for an
installed HP 17623A. Put `tablet:` before any `graphics=uk:`, `nodc1:`,
`crlf:`, or `rs:` prefixes. Match the status handshake and terminator to
the terminal configuration.

A detected tablet uses low-resolution ASCII status reports. A pen press
or Enter Point selects an echoed locator or pick. For strokes, hold the
pen down to enter successive points and press the period key to finish.
Sample mode reads the current cursor position. Requests with a hidden
cursor or host-drawn locator echo use the keyboard trigger. The built-in
keyboard cursor also works when no tablet is detected.

See the HP 2623A/2627A Reference Manual Supplement, part 02627-90020,
pages 2 through 7.

## Classic HP-GL plotter workstation

Prefix a connection with `curves=7475a:` to use native HP 7475A arcs,
hollow circles, and solid or hollow sectors where their geometry fits.
Put the prefix before media and transport options. Other profiles use
the shared curve renderer.

Open `GWSTYPE_HPGL` with a filename to capture raw HP-GL, or
`duplex:<device>` for an already configured serial port. Set the port
and plotter to matching baud rate, framing, and flow control. Use the
optional `buffer:` prefix before `duplex:` for HP 7475A-compatible
software buffer checking with the standard CR reply terminator.
For an endpoint that already accepts HP-GL/2, put `hpgl2:` first
in the connection string to allow seven-bit PE polylines when
they save bytes. The connection carries raw plotter commands.

A paper is the default. Select A4, B, or A3 by adding `paper=A4:`,
`paper=B:`, or `paper=A3:` before the endpoint or buffer prefix.
Match the plotter's physical paper setting. GKS device coordinates
use 0.025 mm plotter units. Install black, red, green, blue, magenta,
and cyan pens in slots 1 through 6 to match the nominal palette.
Index zero represents unmarked paper.

The baseline capture or serial job uses one sheet. Update sends
pending drawing. Clear can discard pending marks. After the
plotter has received marks, use a fresh sheet and a new job before
clearing or replaying them. Close raises and parks the pen.
An optional leading `feed=af:` enables automatic clear and replay
on a plotter whose selected media path implements `AF`, such as
a suitably configured HP 7550A. The HP 7475A treats `AF` as a no-op.

If output is interrupted, the job fails closed. Establish a known
command boundary and sheet state on the plotter before reopening.
Native labels use the horizontal ASCII layout. Label bounds and
software fill density use nominal glyph and nib measurements.
Physical validation is tracked in slice 20.34.

[HP 7475A Interfacing and Programming Manual](https://archive.org/details/HP7475AInterfacingandProgrammingManual)

## Wyse WY-370 workstation

Open `GWSTYPE_WY370` with a capture filename or a byte-transparent
`duplex:` connection for drawing and input. The workstation defaults to
10-bit addresses in an already-selected TEK 4010/4014 personality.
Use these connection prefixes before the filename or `duplex:` endpoint.

- `ansi:` enters TEK mode from Wyse Native, VT320/220, or VT100.
- `ascii:` enters TEK mode from a supported ASCII personality.
- `tek12:` selects 12-bit output coordinates.
- `escape-del:` substitutes ESC ? for Low Y DEL when the terminal's
  DEL = Low Y setting is off.
- `cr:` or `eotcr:` matches the GIN terminator selected on the terminal.
  With neither prefix, the workstation expects no terminator.

For example, `ansi:tek12:escape-del:wy370.bin` records ANSI entry and
12-bit Tektronix drawing in a file. The workstation returns to the previous
personality when it owns the transition. GIN always reports 10-bit
positions. Use an 8-bit connection for both mouse button codes.

GKS realized colors are nominal RGB values for the terminal's named fixed
colors. The 80-by-36 and 128-by-60 alpha layouts use nominal cell metrics.
Native GIN displays the terminal crosshair during graphical input. String
and valuator echo follow the GKS echo switch. Hardware-dependent behavior
is tracked in the WY-370 physical verification slice.

[WY-370 Programmer's Guide, Appendix H](https://bitsavers.org/pdf/wyse/WY-370/881133-02A_WY-370_Programmers_Guide_Jun90.pdf#page=255)

## CGM file workstations

CGM support is built into GKS. Run `cmake --workflow --preset cgm` to
configure, build, and test it in a dedicated build directory. The overlay uses
[CGM v1.0.0](https://github.com/LegalizeAdulthood/cgm/tree/v1.0.0).

Open `GWSTYPE_CGM_BINARY` or `GWSTYPE_CGM_CLEAR_TEXT` with a filename as
the connection ID. Both write ISO/IEC 8632 version 1 with 16-bit integer
VDC, an upward Y axis, and an eight-bit indexed RGB palette. Each
nonempty clear commits one picture. Updates can flush the file and
regenerate the current picture, which stays pending until clear or
close.

The workstations use native lines, markers, Courier string text, filled
polygons, indexed patterns, and cell arrays where the profile fits.
Shared geometry covers long dashes, clipped markers, other text, wider
hatches, and cell runs outside an intact rectangular grid.

Open `GWSTYPE_CGM_BINARY_INPUT` or `GWSTYPE_CGM_CLEAR_TEXT_INPUT` with a
filename as the connection ID. These are metafile input workstations
(`GMI`). Activate the output workstation, inspect each source item
with `ggetgksm`, allocate its reported length, consume it with `greadgksm`,
and pass the copied bytes to `ginterpret`. A read with length zero
skips the item. The end item has type zero. Subsequent reads report
`GERROR_NO_MORE_ITEMS`.

Input supports abstract pictures with integer or real VDC, indexed or
direct RGB, lines, disjoint lines, markers, text and simple continuation,
filled polygons, standard hatches, indexed patterns, and cell arrays.
Picture extents fit into normalized coordinates with their aspect
ratio preserved. A subsequent picture clears the destination. The
destination realizes the imported colors within its palette capacity.

An invalid or truncated stream reports `GERROR_INVALID_ITEM`.
Unsupported CGM features report `GERROR_CANT_INTERPRET_ITEM`.
I/O failures report `GERROR_IO_ERROR_WHILE_READING_WS`. Oversized
records report `GERROR_GKS_STORAGE_OVERFLOW`. The input limits each
decoded element and pending item data to 16 MiB, a path to 262,144
points, and a cell or pattern grid to 1,048,576 cells.
