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
- Pick now uses marker strokes for non-dot markers. Native text
  continues to use its extent for picking. Verify the applicable
  pick aperture and remaining request echo findings from Level 2b.
- Verify prompt, echo, and native output restoration on physical
  terminals. The 4105 and 4205 must preserve the graphics picture
  while switching between dialog input and cursor reports. Keep
  the inherited hardware checks in slices 20 through 20.4.

## Test evidence

Source revision 17adebd.

- Terminal-only Debug passed all 1,238 CTest entries.
- Release Win32 passed all 1,243 CTest entries.
- X11 on the WSL display passed all 1,240 CTest entries.

GKS continues to report GLMA. Resolve the remaining software and
physical checks, including the inherited output requirements,
before reporting Level 2c.
