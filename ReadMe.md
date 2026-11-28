Basic GKS implementation

[ANSI Standard Functional Description](https://bitsavers.org/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)

## Optional X11 workstation

With vcpkg, select the `x11` feature to install `libx11` and enable the
Xlib workstation. From the source directory, configure, build, and test:

```sh
cmake --workflow --preset x11
```

On Linux, the vcpkg port normally uses the system X11 development
libraries. Install those libraries before configuring the feature.

## Optional Win32 workstation

On Windows, select the `win32` feature to enable the GDI workstation. It
uses the GDI and windowing libraries from the Windows SDK. From the source
directory, configure, build, and test:

```sh
cmake --workflow --preset win32
```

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
