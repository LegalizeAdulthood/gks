# Level 2c audit

Compare the implementation with ANSI X3.124-1985 sections 4.8, 5.7,
and 5.9, Annex A, and Table 2. Cross-check the input function groups
against Table 4 of the Pascal binding. Inherited output and request
input requirements are recorded in the [Level 2a audit](Level_2a.md)
and [Level 2b audit](Level_2b.md).

- [ANSI X3.124-1985, GKS functional description](https://bitsavers.trailing-edge.com/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)
- [ANSI X3.124.2-1988, GKS Pascal binding](https://nvlpubs.nist.gov/nistpubs/Legacy/FIPS/fipspub120-1-1988.pdf)

## Software coverage

| Requirement | Evidence |
| --- | --- |
| SAMPLE for all six classes | The current measure starts from device initialization and responds to available input without waiting for a trigger. Tests cover all classes through scripted input and all supported terminal profiles. Native motion tests exercise the Xlib and Win32 dispatch paths. |
| EVENT and GET for all six classes | A trigger captures an owned report. AWAIT EVENT publishes the oldest queued report, and GET can read that report repeatedly. Tests cover wrong-class GET and larger-buffer retries. |
| Queue capacity and overflow | The queue holds 20 reports. A group that does not fit is rejected together. Overflow is reported by the next queue removal and retains device identity. An empty AWAIT EVENT permits new reports again. |
| Simultaneous events and flush | Reports from the same trigger share a group. MORE tracks remaining reports in that group. Flush services pending backend input and removes reports for the selected device. A mixed-mode test verifies event delivery while another workstation is sampling. |
| Await, timeouts, and cleanup | Tests cover zero and finite waits, invalid timeouts, removal on workstation close, connection loss, and workstation ID reuse. An idle Win32 window can close during a wait. |
| Native input | Xlib and Win32 decode native pointer and keyboard events. Tests cover requests and EVENT reports for all six logical classes. Duplex terminal tests cover fragmented reports, session switching, rearming, and Tektronix dialog restoration. |

## Optional facilities

| Facility | Win32 GDI and X11 Xlib |
| --- | --- |
| Fill and pattern tables | Report the Level 2c minima. Undefined pattern entries use the realized entry 1. Pattern tiles follow both axes of the transformed pattern box. |
| Segment priority | Use continuous priorities. Higher-priority visible segments take precedence for drawing and picking. For equal priorities, later primitives take precedence. |
| Locator | Types 1 through 6. Crosshairs, rubber bands, and numeric positions use temporary feedback. |
| Stroke | Types 1 through 4. Numeric, marker, and line feedback follows the stored stroke. |
| Valuator | Types 1 through 3. Graphical and digital feedback track the returned measure. |
| Choice | Types 1 through 5. Choice records and segment menus are owned by the input device. |
| Pick | Types 1 through 3. The temporary highlight covers the selected primitive, all primitives with its identifier in that segment, or the whole segment. |

The supported prompt and echo masks are available through the default
device and device state inquiries. Bit zero denotes type 1. REQUEST
feedback is removed when the request ends. SAMPLE and EVENT show the initial measure when enabled and
clear feedback when echo is disabled or the mode ends.

Terminal input uses the native type 1 interaction. Optional graphics
echoes require a transient surface or a way to restore the picture.
Terminal dialogs have fixed placement. The optional prompts use the
supplied echo area. The final section of the workstation plan records
the physical verification checks.

## Remaining verification

- The implementation services input cooperatively through SAMPLE
  and AWAIT EVENT. Reports from different workstation connections are
  ordered as the library polls them. Ordering by the actual time of
  triggers across connections has not been verified.
- Each character terminal has one active protocol session on its
  duplex stream. A SAMPLE call selects its device. AWAIT EVENT
  services armed event devices, advancing after a trigger or break.
  Check the resulting mixed-mode behavior, physical report timing,
  and recovery after a partial report in slice 20.4.
- Pick uses marker strokes for non-dot markers and text extents for
  native text. Check the pick aperture on physical terminals.
- Verify prompt, echo, and native output restoration on physical
  terminals. The 4105 and 4205 must preserve the graphics picture
  while switching between dialog input and cursor reports. Keep
  the inherited hardware checks in slices 20 through 20.4.

## Test evidence

Source revision 17adebd.

- Terminal-only Debug passed all 1,238 CTest entries.
- Release Win32 passed all 1,243 CTest entries.
- X11 on the WSL display passed all 1,240 CTest entries.

### Optional capability qualification

- Win32 Release passed all 3,650 CTest entries, including the native
  Win32 suite. The run used the `temp` preset.
- X11 under WSL passed 3,578 library tests and 86 native window tests.
  The native locator cleanup test also passed ten consecutive runs.

GKS continues to report GLMA. Resolve the remaining software and
physical checks, including the inherited output requirements,
before reporting Level 2c.
