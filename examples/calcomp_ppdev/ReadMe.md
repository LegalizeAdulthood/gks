# CalComp parallel-port provider

Build the sample on Linux from the GKS source tree. It uses the kernel's
ppdev interface and needs no GKS library or vcpkg dependencies.

```sh
cmake -S examples/calcomp_ppdev -B build-calcomp-ppdev
cmake --build build-calcomp-ppdev
```

The driver needs an available `/dev/parportN` device and permission to
open it. GKS opens the plotter at the origin you establish before
opening the workstation. It raises the pen on open and on normal close
if needed. Pass the shared library path, a vertical bar, and the device
address in the workstation connection string.

```c
gopenws(1, "provider:/path/libcalcomp-ppdev.so|/dev/parport0", GWSTYPE_CALCOMP565);
```

For the 563, put the optional `step=0.005in:` or `step=0.1mm:` prefix
before `provider:`. GKS passes the model, gearing, and step rate to the
provider. The sample takes the lower of the model rate and 250 Hz.

Use a remapped cable from a standard PC parallel port to the sample
circuit's original DB-25 input. The museum circuit used a BMC PIO48II
card. Confirm the mapping, voltage levels, grounds, and idle state
before connecting a plotter.

| PC port signal | PC DB-25 pin | Amsterdam DB-25 pin | Adapter input |
|---|---:|---:|---|
| D0 | 2 | 1 | Carriage right |
| D1 | 3 | 14 | Carriage left |
| D2 | 4 | 2 | Drum up |
| D3 | 5 | 15 | Drum down |
| D4 | 6 | 8 | Pen up |
| D5 | 7 | 16 | Pen down |
| Signal ground | 18-25 | 13 | External circuit ground |

The sample holds each pulse for at least 1 ms, sets all outputs to
zero between pulses, and allows an additional 100 ms after pen
transitions. A diagonal pulses both axis lines together. Linux
userspace scheduling can extend these delays. Verify timing and
signal levels on the specific port and adapter with the plotter
disconnected. The sample infers completion from the pulse sequence
and has no plotter position feedback.

To substitute another interface, build a shared library for the same
host architecture against `<gks/calcomp_provider.h>` and export
`gks_calcomp_provider_v1`. Install the header independently with
`cmake --install build-gks --component CalcompProviderSDK --prefix sdk`.
Select the new library and its own device
address in the same connection string. The library path ends at the
first vertical bar, and the provider receives everything after it.

A serial provider can use a port name or a URL as its address and let
the Arduino firmware generate timed pulses. Count a command as
confirmed only after the firmware reports that it has executed it.
A GPIO provider can time the pulses directly and report a command
after the full pulse, idle period, and any pen settling time. In both
cases stop on an unconfirmed command and let close attempt to idle
the interface. Before resuming with a new connection, reestablish
the plotter's physical origin.

[Amsterdam CalComp 565 interface and driver](https://ub.fnwi.uva.nl/computermuseum/calcomp565.html)
[Linux ppdev interface](https://codebrowser.dev/linux/linux/include/uapi/linux/ppdev.h.html)
