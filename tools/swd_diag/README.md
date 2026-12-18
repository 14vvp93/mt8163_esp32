# Raise SWD diagnostic, independent of CMSIS-DAP

ESP32-S3 4 MB, USB CDC, GPIO8 SWDIO and GPIO10 SWCLK. Both pins remain high
impedance until an explicit PROBE command. No target reset, flash writes, erase, unlock, or option-byte commands. PROBE performs only DPIDR reads; raw
three-bit ACK, parity, and turnaround level are printed at two timings and
three activation sequences, with weak pull-up and pull-down variants.

Flash the merged `raise-swd-diag.bin` to ESP at 0x0 (disconnect target).
Open the new COM port at 115200, e.g. `py -m serial.tools.miniterm COM9 115200`
(replace COM9). Send SELF while target is disconnected; expected 1,0. Then
with both supplies off connect confirmed common GND, GPIO8 to Raise pad 2,
GPIO10 to pad 4. Leave pads 1 and 5 disconnected. Power Raise normally, then
ESP; avoid driving an unpowered target. Send PROBE. Capture all output.
Do not use a car connection for this test. V2 DPIDR physically confirmed by user. V3 identification is not yet bench validated.

## v2

Match CMSIS-DAP clock phase (clock ends high, change direction while high,
then sample after falling edge before rising edge). Print both phase samples
as raw 38-bit LSB-first streams, with independent post-edge ACK. The earlier
stable ACK=4 may be a real FAULT or a one-bit phase shift; do not assume either.

## v3: IDENT

User's v2 capture (2026-12-18): 10/12 trials returned ACK=1, DPIDR
0x2BA01477, correct parity using the pre-rising-edge phase. First two
LINE trials on the inactive port followed pull levels. Post-edge ACK=4
is not the accepted sampling phase.

Send IDENT at 115200, using unchanged wiring on an isolated bench. Classic
activation and 50 us half-period. Reads DPIDR, initial CTRL/STAT, requests
debug/system power and clears sticky debug-port errors (not flash
protection). Reads AP0 IDR/BASE/CFG/CSW; continues only for AHB MEM-AP with
DeviceEn. Configures CSW and TAR, reads CPUID, then only four fixed words
at stock loader/app flash bases. AP reads are posted and retrieved through
DP RDBUFF. No target memory writes, halt, reset, mass erase, protection
change, or generic arbitrary-address commands. Stops on unexpected ACK,
parity, disabled AP, power timeout or invalid CPUID and releases both pins.
Debug domain power and debug register writes are not target flash writes.
Zero or erased-looking values do not establish readout permission.
Inspect all output before planning a backup or further write operations.

Host regression checks request bytes, posted reads, exact allowed writes,
WAIT bound, FAULT, parity, and unsupported overrun stop. No physical
validation of IDENT yet.

## v4: STATUS

Physical V3 returned DPIDR 2BA01477, AP IDR 24770011, CPUID 410FC241
(Cortex-M4 r0p1), then FAULT on first flash word. RDP is plausible,
not confirmed. STATUS repeats the working debug initialization and
reads candidate N32G43x latched FLASH_OB (4002201C) and FLASH_STS
(4002200C), plus candidate debug ID (E0042000). It does not read Flash
content, write option bytes, unlock, halt, reset, or erase.
FLASH_OB bit 1 and bit 31 are reported as candidate RDP1 and RDP2 flags,
conditional on MCU identity. Reference: N32G43x user manual v2.5.0
sections 2.2.1.8–9 and 2.2.4.1.
No protection changes; L1 to L0 would erase main Flash on N32G43x.
The physical V4 result is not yet known.
