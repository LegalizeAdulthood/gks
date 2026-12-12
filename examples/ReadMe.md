# GKS example programs

Build these examples with `-DGKS_BUILD_EXAMPLES=ON` on your chosen CMake
configure preset. Use the matching build preset. When testing is enabled,
CTest runs the examples against the SVG workstation without a display.
Each sample has its own source directory. The executables are in the
build tree under examples (examples/Release for a Visual Studio build).

Run an example with `--help` for supported arguments. By default, the
examples use an available windowed workstation. Use `--win32`, `--x11`,
`--opengl`, or `--direct2d` to select a workstation enabled in the build.
Use `--svg output.svg` to capture a single frame.

- `bubble_sort` highlights successive swaps of adjacent markers. SVG
  export shows the sorted positions.
- `analog_clock` displays local time with a Roman-numeral dial and gloved
  hands. SVG export shows a fixed time so it is reproducible.
- `towers_of_hanoi` animates four colored disks along the transfer path
  between the pegs. SVG export shows the last transfer and solved stack.
- `metafile_viewer FORMAT INPUT` replays `dxf`, `svg`, `cgm-binary`,
  `cgm-text`, or `gksm` files. Try the files in `metafile_viewer/samples`.
  For example, `metafile_viewer svg chevron.svg --svg preview.svg`
  replays the source into a new SVG file.
- `usa_map` draws the packaged outline from the Xgks coordinate data.
  Each pen-up record starts a separate contour.
- `hardware_illustrations` switches between the PWG logo, line printer,
  Ramtek display, and HP 9000 using an on-screen menu. Each menu label is
  also accepted as a command-line scene selection.
- `sled_picture_editor` uses on-screen tools and a palette to draw,
  select, recolor, move, rotate, and scale boxes and triangles.
- `gks_exhibition` switches between a castle and trees drawn with GKS
  cell arrays, a vector car, and a canvas for capturing strokes.

- `board_picking` uses the GKS pick device to select pieces, then moves
  their retained segments to free squares selected with the locator.
- `roman_clock` tilts its Roman numerals around the dial and uses text
  for the hour and minute hands at 10:08.
- `stroke_markers` requests pointer strokes and marks the sampled points
  in a drawing viewport. SVG export shows a predefined nine-point stroke.
- `ship_viewports` draws a broadside, bridge, and bow from the same ship
  geometry using three GKS windows and viewports.
- `ship_segment_priorities` shows two overlapping ships and a horizon.
  Click to redraw in priority order and remove the unsegmented stars.
  Use `before` or `after` to select a stage for SVG export.
- `scene_writer FORMAT OUTPUT` draws one harbor scene to a display and
  an active file workstation. Use `cgm-binary`, `cgm-text`, `gksm`, `svg`,
  `pdf`, `ps`, `eps`, or `hpgl`. Builds with Win32 also offer `wmf`.
  For example, `scene_writer pdf crossing.pdf --svg preview.svg`
  writes a PDF and captures the displayed scene without a window.
- `planar_double_pendulum` integrates the motion of two coupled rods and
  bobs. Select a frame number when exporting SVG. Click to stop playback.
- `projected_double_pendulum` uses the planar sample's integration and
  frame numbers. Export the same frame from each to compare the flat
  drawing with the perspective view, shaded rods, and shaded bobs.
- `rotatable_molecule INPUT.xyz` infers bonds from XYZ atom distances.
  Use the on-screen controls to rotate and export the current SVG view.
  For a headless capture, pass yaw and pitch in degrees with `--svg`.
  Try `rotatable_molecule methane.xyz 42 22 --svg methane.svg` using the
  XYZ file in the sample directory.
- `planar_damped_pendulum` shows instantaneous velocity and acceleration
  arrows, with time, angle, speed, and acceleration readouts.
- `projected_damped_pendulum` shades the rod and bob and projects both
  motion arrows. Export the same frame as the planar sample to compare
  the arrow geometry and read the identical simulation values.

## The XHIB exhibit

The Xgks `gksdemo` and `xhib` references share their drawing controls and
car geometry. Their cell-array exhibits differ. GKSDEM uses 9 by 9 arrays
for the castle and tree and pauses between studies. XHIB adds a 20 by 20
array and uses varying rectangle sizes in the exhibit. The `Cells` view
keeps that distinction in one executable with the shared drawing, castle,
and car views.
