# Verify an installed GKS package

The C consumer uses its own vcpkg manifest. It checks the default Hershey
and SVG/PNG features and exercises both error handler targets.

From the GKS source checkout, configure with the shared overlay directory
and the vcpkg toolchain.

```sh
cmake -S test/package -B build-package \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake \
  -DVCPKG_OVERLAY_PORTS=/path/to/gks/ports
cmake --build build-package --config Release
ctest --test-dir build-package -C Release --output-on-failure
```

Set `VCPKG_MANIFEST_FEATURES=win32` on Windows or `x11` on Linux to also
check the respective workstation. Use the native triplet appropriate
for the downstream build. Repeat for Debug. With a single-config
generator, use a separate build directory and set `CMAKE_BUILD_TYPE`
to the configuration being tested.

For the relocation check, move the test installation to a different
prefix and move the `.jhf` files out of its `share/hershey-fonts`
directory. Configure a fresh consumer with `VCPKG_INSTALLED_DIR` set
to the relocated root and `VCPKG_MANIFEST_INSTALL=OFF`. Keep the
toolchain, triplet, and feature selection from the original consumer.
The glyph test clears `HERSHEY_FONTS_DIR` for its process.
