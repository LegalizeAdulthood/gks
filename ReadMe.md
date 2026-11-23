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
