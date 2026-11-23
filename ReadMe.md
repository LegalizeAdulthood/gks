Basic GKS implementation

[ANSI Standard Functional Description](https://bitsavers.org/pdf/ansi/X3/X3.124-1985_Graphical_Kernel_System_GKS_Functional_Description.pdf)

## Optional X11 workstation

With vcpkg, select the `x11` feature to install `libx11` and enable the
Xlib workstation. From the source directory, configure with:

```sh
cmake --preset default -DVCPKG_MANIFEST_FEATURES=x11
```

On Linux, the vcpkg port normally uses the system X11 development
libraries. Install those libraries before configuring the feature.
