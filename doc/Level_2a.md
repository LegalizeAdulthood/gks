# Level 2a audit

## Scope

ANSI X3.124-1985 sections 4.7.5, 4.7.6, and 5.6.1 cover WISS and its
transfer rules. Annex A identifies association, copy, and insertion
as the Level 2a functions. Table 2 adds one WISS to the inherited
output and metafile workstation facilities. The [Level 1a audit](Level_1a.md)
records the inherited requirements and deferred terminal work.
[ANSI X3.124-1985](https://nvlpubs.nist.gov/nistpubs/Legacy/FIPS/fipspub120-1.pdf)

## Software evidence

| Requirement | Evidence |
| --- | --- |
| WISS lifecycle | The in-memory workstation is discoverable, rejects a second open, appears in the active list, and can reopen after close. A segment created with only WISS active survives deactivation. Registration and workstation capacity allow WISS alongside display, MI, and MO workstations. The four-category combination lacks a single regression test. |
| Association | Tests cover idempotence on an inactive destination and redraw after a source transform changes. Both workstations share segment identity. Retained primitives keep their stored clip and resolve bundles on the destination. |
| Copy | Tests verify transformed geometry goes only to the requested workstation and survives source deletion and redraw. Copy has no destination segment identity. |
| Insertion | Tests verify noncommuting transform order, insertion into an open segment, and rejection of self-insertion. The code replaces the stored clip and associates inserted geometry with the open segment. |
| GKSM | Association, copy, and insertion round trips exercise named redraw and placement on a display with WISS closed. |
| Inherited normalization capacity | Identity transform 0 and ten settable transformations meet the Table 2 minimum. Tests cover enumeration, bounds, and mapping through transforms 3 through 10. |
| Picking prerequisites | Association retains the segment identity. Insertion retains its geometry under the destination segment's identity. Copied and other nonsegment output has no pickable identity. Pick identifiers, detectability, and hit testing remain in the request-input transition. |

## Transfer error matrix

The API guards were compared with section 5.6.1. Tests exercise only
part of this matrix. GKS has no registered input-only workstation on
which to exercise error 35 through the public API.

| Condition | Associate | Copy | Insert |
| --- | --- | --- | --- |
| Wrong operating state | 6 | 6 | 5 |
| Invalid or closed destination | 20 or 25 | 20 or 25 | No explicit destination |
| WISS closed | 27 | 27 | 27 |
| MI or input-only destination | 33 or 35 | 33 or 35 | No explicit destination |
| WISS destination | Already associated, success | 36 | Allowed for an open destination segment |
| Invalid segment name | 120 | 120 | 120 |
| Segment absent from WISS | 124 | 124 | 124 |
| Inserting the open segment into itself | Wrong operating state | Wrong operating state | 125 |

## Findings at the audited revision

- `ginqwsmaxnum` reports zero associated workstations even though
  associations may span the eight open slots. The specified inquiry
  reports a positive maximum.
- `ginqtextextent` reaches the renderer for WISS and returns a font
  capability error. The applicable category error is 39. Xgks checks
  for an output or output/input workstation before measuring.
- GKSM viewport replay checks the bounds of all active workstations,
  including WISS. WISS can reject a viewport valid on every display
  even though the update itself targets only display workstations.
- `ginsertseg` checks for a null matrix. Nonfinite coefficients or
  overflow from composition can still reach retained entries and
  renderers. `gsetsegtran` already rejects nonfinite coefficients.
- Add focused evidence for concurrent output, WISS, MI, and MO;
  transfer error precedence; destination bundle selection; insertion
  clip replacement; and retained text vectors and affine cell
  geometry. Current transfer round trips primarily use polylines.

## Test evidence

The source revision is 383bf02.

- Default terminal-only Debug workflow passed all 1,002 CTest entries.
- Release Win32 passed all 1,007 entries in a serial rerun. This
  supersedes the parallel run with unreadable window pixels.
- X11 on the WSL display passed all 1,007 CTest entries.

Terminal suites exercise captured streams. Physical verification
remains in the deferred slices, including 20.2 for Level 2a transfers.

## Follow-up verification

Slices 17.10 through 17.12 correct the reported association limit,
text extent category, GKSM viewport validation, and nonfinite
insertion handling. Slice 17.13 adds tests for simultaneous WISS,
display, MI, and MO workstations, transfer error precedence, bundle
selection, clip replacement, text vectors, and affine cell redraw.
A shear followed by a scale exposed an off-diagonal composition
error. Segment transfer now shares the basis-vector math used by
the transformation utilities.

## Disposition

GKS continues to report Level ma. The inherited requirements and
physical verification remain open, including slice 20.2.
