# Level 2b audit

## Scope

Review ANSI X3.124-1985 sections 4.8, 5.7, and 5.9, Table 2, and
Annex A for request-mode input. Cross-check function levels against
Table 4 of the Pascal binding. The [Level 2a audit](Level_2a.md)
records inherited output and workstation-independent storage.

- [ANSI X3.124-1985, GKS functional description](https://bitsavers.trailing-edge.com/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)
- [ANSI X3.124.2-1988, GKS Pascal binding](https://nvlpubs.nist.gov/nistpubs/Legacy/FIPS/fipspub120-1-1988.pdf)

## Request-mode coverage

| Requirement | Implementation and evidence |
| --- | --- |
| Input categories, counts, and device defaults | X11, Win32, and each duplex terminal profile expose all six input classes. Plain terminal connections accept output only. Tests cover type-level counts, device IDs, defaults, and connection capability. |
| Initialize, set mode, and inquire state | The public C interface covers all six classes. Each device supports REQUEST and stores its own initialization, echo switch, and echo area. Tests cover invalid parameters and per-workstation state. SAMPLE and EVENT belong to Level 2c. |
| Requests | Locator, stroke, valuator, choice, and string enter at mb. Pick enters at 1b. All six run through the same request lifecycle and distinguish trigger, cancellation, and I/O failure. Each native window adapter and terminal profile has tests for all six classes. |
| Input mapping and pick | Tests cover viewport input priority, device-to-world conversion, detectability, clipping, retained pick identifiers, and the choice of segments under a cursor. |
| Table 2 capacities | Defaults provide 64 stroke points and 72 string characters. Tests cover default inquiries, bounded editing, request output capacity, and stroke normalization. |
| Prompt and echo | Each logical input device advertises one prompt and echo type. Dialog text on the 4105 and 4205 is separate from graphics cursor input. X11 and Win32 use the cursor and window title. Echo fidelity on terminals requires the checks below. |
| Deferral and cleanup | Tests cover BNIG and BNIL, measure reset, and cleanup after completion, break, connection closure, and I/O failure. |

## Terminal interaction

Use a caller-configured duplex connection, for example
`duplex:COM3`. Use a printable key to capture a stroke point and a
period to capture the final point. The HP profile also accepts
Return to capture the final point. The Tektronix storage profiles
use cursor position for valuator requests. The color Tektronix and
HP profiles accept typed decimal valuators. Enter a digit then
Return for choice, and Return to submit a string. Escape or Ctrl-C
cancels when received by the adapter.

The HP adapter uses the ASCII cursor-with-wait report and DC1
handshake. Physical verification must check these settings, the
terminal's local echo configuration, and the Tektronix GIN report
suffix and crosshair behavior.

- [Tektronix 4105 programmer's reference](https://w140.com/tekwiki/images/7/71/070-4526-03.pdf)
- [Tektronix 4200 series reference guide](https://bitsavers.trailing-edge.com/pdf/tektronix/420x/070-6046-01_4200_Series_Computer_Display_Terminals_Reference_Guide_198702.pdf)
- [HP 2648A user's manual](https://bitsavers.org/pdf/hp/terminal/2648/02648-90001_2648A_Graphics_Terminal_Users_Manual_197901.pdf)

## Open findings

- The current pick implementation uses a radius around marker
  centers and an extent for text. Check those hit regions against
  visible ink and the applicable pick aperture before certifying
  pick behavior.
- All terminal tests drive scripted streams. Confirm the native
  cursor, keyboard and cancellation reports, dialog visibility and
  restoration, and graphics preservation on each physical profile.
  Storage and HP keyboard requests currently rely on local keyboard
  echo. The Tektronix cursor sessions enter GIN even with echo off.
  Check these limitations against the minimum prompt and echo
  requirements in slice 20.3.
- The inherited audits retain output requirements and hardware
  checks. The implementation continues to report GLMA until the
  applicable requirements and verification are complete.

## Test evidence

Source revision 6a306e6.

- Release Win32 terminal request tests passed all 54 entries,
  including 42 cases parameterized across the six terminal profiles.
- Terminal-only Debug passed all 1,119 CTest entries.
- Release Win32 passed all 1,124 CTest entries.
- X11 on the WSL display passed all 1,121 CTest entries.
