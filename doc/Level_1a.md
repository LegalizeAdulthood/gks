# Level 1a audit

## Scope

Check the output-level function groups in ANSI X3.124-1985 Annex A
against the public interface, workstation descriptions, and tests. Use
Table 4 of the ANSI Pascal binding to cross-check function levels. The
[Level 0a audit](Level_0a.md) records inherited output requirements.

- [ANSI X3.124-1985, GKS functional description](https://bitsavers.trailing-edge.com/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)
- [ANSI X3.124.2-1988, GKS Pascal binding](https://nvlpubs.nist.gov/nistpubs/Legacy/FIPS/fipspub120-1-1988.pdf)

## Function groups

| Group | Evidence |
| --- | --- |
| Control and multiple workstations | Tests cover open and active lists, independent mappings and representations, deactivation, targeted messages, and explicit updates. |
| Dynamic output attributes | Tests cover mutable line, marker, text, fill, and pattern representations, bundled dispatch, extent, and retained segment replay. Color realization is covered by the Level 0a follow-up tests. |
| Normalization | Transform 0 is identity. Transforms 1 and 2 have independent settable windows and viewports. Tests enumerate the three numbers, exercise nonidentity output on both settable transforms, and reject invalid numbers. |
| Segments | Tests cover create, close, rename, delete, workstation associations, geometry, transforms, clipping, visibility, highlighting, explicit redraw, and priority in regenerated pictures. |
| Deferral and regeneration | Tests cover selection and inquiry of the deferral mode, pending workstation transforms, and allowed regeneration. Output scheduling and segment priority during incremental output need correction. |
| GKSM | The output workstation writes framed items. The input workstation inspects and reads items for interpretation. Tests replay a polyline and a transformed segment cell array and reject malformed data. Category validation and representation changes during segment replay need correction. |

Workstation-independent segment storage and transfer belong to Level 2a.
Logical input and picking remain in their scheduled input transitions.

## Workstation evidence

| Workstation | Facilities and evidence |
| --- | --- |
| X11 Xlib | Native output, standard line types, text and fill facilities, predefined patterns, backing-store pixel inquiries, and a window title for MESSAGE. |
| Win32 GDI | Native output, standard line types, text and fill facilities, predefined patterns, backing-store pixel inquiries including hidden windows, and a window title for MESSAGE. |
| Tektronix 4010 and baseline and enhanced 4014 | Storage-tube vector profiles with native line styles, monochrome representations, and stroke text and simulated fills. Captures verify supported rendering. Error 40 for pixel inquiry is permitted on non-pixel devices. |
| Tektronix 4105 and 4205 | Color raster profiles with native line styles, markers, Graphic Text, panels, and pattern fills. Captures verify rendering. Pixel readback and native pattern inquiry remain in 15.27, 15.28, and 15.31. |
| HP 2648A | Raster profile with line styles, monochrome output, hollow fill, stroke text, and cell array. Captures verify rendering. Pixel readback remains in 15.29. |
| GKSM input and output | File workstations exercise separate categories, inspection and reading, output records, and interpretation on active display workstations. |

The terminal backends currently inherit the no-op MESSAGE hook. The
deferred verification must record where a physical terminal can
display messages and verify regeneration and erase pacing.

## Software discrepancies at the audited revision

- Primitive submission and GKSM interpretation draw without consulting
  the selected deferral mode. In particular, they do not request a
  workstation update in ASAP mode. The backends use the update hook to
  flush or present pending output.
- Submitting a primitive to a lower-priority segment after a higher
  priority segment is visible draws it on top. Only highlighted
  segments mark regeneration pending during ordinary submission.
- The workstation window and viewport setters and the common bundle
  setter omit the metafile-input category guard. A request can mutate
  an input workstation or report a value error in place of error 33.
- The metafile stream records realized primitive attributes but omits
  mutable bundle representations and a segment primitive's bundle
  binding. A representation change followed by redraw can therefore
  produce a different segment picture on replay.

## Test evidence

Source revision 8c375c3.

- Terminal-only default workflow, Debug. 961 CTest entries passed.
- Win32, Release. 966 CTest entries passed.
- X11 on the WSL display. 966 CTest entries passed.

## Disposition

Slices 16.21 through 16.24 address the four software discrepancies.
The input-time boundaries for BNIG and BNIL are scheduled with
request-mode input. Metafile replay resolves bundle bindings against
the destination workstation and uses its representation validation.

The implementation continues to report GLMA. The Level 1a claim
depends on closing outstanding inherited requirements and recording
the required physical terminal evidence.
