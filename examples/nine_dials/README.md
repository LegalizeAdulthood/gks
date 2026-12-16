# Nine dial valuators

Build the examples with the X11 feature enabled. Run `nine_dials`
with the connection, duration in seconds and an optional keyboard
REQUEST dial number.

```text
nine_dials dials=12: 30
nine_dials dials=12,16,19: 30
nine_dials dials=12,0,-19: 30 4
nine_dials "" 10 9
```

`xinput list --long` shows the device IDs and valuator descriptions
on the X server. GKS prefers XI 2.1 or newer, accepts XI 2.0, and
uses XI1 on servers where XI2 is unavailable and XI1 is supported.

| Connection | XInput device axes in ascending order | GKS valuators |
| --- | --- | --- |
| `dials=12:` | All nine axes of device 12 | 1–9 |
| `dials=12,16,19:` | Three axes each from devices 12, 16 and 19 | 1–3, 4–6, 7–9 |
| `dials=12,0,-19:` | Device 12, no device, device 19 in reverse direction | 1–3, 4–6 by keyboard, 7–9 |

The mappings apply to both XInput protocols. Focus the GKS window
before turning a dial. The window redraws when a measure changes.

Each dial starts at 50 in a range of 0–100. A relative change of 256
counts spans that range. Absolute axes map their reported range onto
0–100. A changed measure triggers EVENT input and changes in the
same device report are queued as one simultaneous group. The optional
keyboard REQUEST accepts numeric entry with Enter and cancels with
Escape.

The software tests use scripted XI1 and XI2 packets. Real dial box
verification and the HP 2393A/2397A HP-HIL check remain in the
physical verification section of the project plan.
