# Level 0a audit

## Scope
Compare the public interface and workstation behavior with ANSI
X3.124-1985, section 4.10, Table 2, section 5, and Annex A. Read
this alongside [Level_ma.txt](Level_ma.txt) for the inherited output entry points.

[ANSI X3.124-1985](https://bitsavers.trailing-edge.com/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)

## Annex A coverage
- Control includes operating state, emergency close, and escape.
- Output includes cell array and GDP. The available GDP list is empty
  for the supported types, and unsupported GDP calls return errors.
- Attribute selection includes aspect source flags, bundle indices,
  line width, marker size, text attributes, fill style, and pattern
  geometry. Predefined bundle inquiries cover line, marker, text,
  fill, and color. Pattern inquiries are implemented for X11 and Win32.
- Normalization numbers 0, 1, and 2 are available. Workstation
  inquiries cover open IDs, category, class, state, deferral and
  update state, and the current and requested transforms.
- The pixel inquiries share current mapping, rounding, clipped array
  geometry, and capability checks. X11 and Win32 read their backing
  stores and return indexed results.
- Metafile operations are callable and return errors for the existing
  workstation categories. No metafile workstation is registered.

## Workstation evidence
X11 and Win32: Tests exercise native backing-store readback, clipping,
regeneration, device facilities, and output. The Win32 suite also
checks backing-store reads with a hidden window.

Tektronix 4010, 4014, and enhanced 4014: Captures exercise the storage
tube output paths. Pixel inquiries return error 40, as permitted for
non-pixel devices.

Tektronix 4105 and 4205: Captures exercise drawing, color, and cell
array output. These raster profiles currently return error 40, and
their advertised native patterns lack predefined inquiry arrays.
Readback and pattern work remain in slices 15.27, 15.28, and 15.31.

HP 2648A: Captures exercise vector, hollow fill, text, and cell array
output. Optional solid, pattern, and hatch interiors are omitted.
The raster profile currently returns error 40. Readback remains in
slice 15.29.

## Software discrepancies
- Sections 4.11.2 and 5.9.1 specify that inquiries report errors
  through the indicator alone. Older GKS and workstation inquiries
  still invoke the error callback. GDP and pixel inquiries already
  return the indicator directly.
- SET WINDOW and SET VIEWPORT form a table reference before validating
  the transform number and omit its upper-bound check.
- Color inquiries return only the requested value. Section 5.9
  distinguishes requested and realized representations. The backend
  color mapping needs coverage, including fixed monochrome profiles.

## Test evidence
Recorded from source 44b539a and the X11 build at ae37856. The later
source change is confined to the Win32 backend and its tests.

- Default terminal-only workflow: 920 CTest entries passed.
- Release Win32: 925 CTest entries passed.
- WSL X11: 925 CTest entries passed on the WSL display.

Terminal command captures were used. Physical device output and
model-specific emulator fidelity remain outside this evidence.

## Disposition
The implementation continues to report GLMA. Complete the software
corrections and deferred terminal checks before claiming Level 0a.
