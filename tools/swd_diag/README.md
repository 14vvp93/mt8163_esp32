# Raise SWD diagnostic, independent of CMSIS-DAP

ESP32-S3 4 MB, USB CDC, GPIO8 SWDIO and GPIO10 SWCLK. Both pins remain high
impedance until an explicit PROBE command. No target reset, AP access, flash
reads/writes, erase, unlock, or option-byte commands. Only DPIDR reads; raw
three-bit ACK, parity, and turnaround level are printed at two timings and
three activation sequences, with weak pull-up and pull-down variants.

Flash the merged `raise-swd-diag.bin` to ESP at 0x0 (disconnect target).
Open the new COM port at 115200, e.g. `py -m serial.tools.miniterm COM9 115200`
(replace COM9). Send SELF while target is disconnected; expected 1,0. Then
with both supplies off connect confirmed common GND, GPIO8 to Raise pad 2,
GPIO10 to pad 4. Leave pads 1 and 5 disconnected. Power Raise normally, then
ESP; avoid driving an unpowered target. Send PROBE. Capture all output.
Do not use a car connection for this test. No physical validation yet.

## v2

Match CMSIS-DAP clock phase (clock ends high, change direction while high,
then sample after falling edge before rising edge). Print both phase samples
as raw 38-bit LSB-first streams, with independent post-edge ACK. The earlier
stable ACK=4 may be a real FAULT or a one-bit phase shift; do not assume either.
