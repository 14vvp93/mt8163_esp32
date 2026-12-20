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


## v11: two-pass stock backup on an isolated bench

The new optional DUMP command is a fixed 1 KiB block of the 128 KiB stock
flash, using DMA channel 1 as demonstrated on the reference N32G432.
Reference: https://github.com/razziedazzel/mazda6-canbox-firmware/blob/17233a1e073b1f7e9e05caedfaeb0fd2ec31d441/tools/dma-dump.tcl (MIT).
The probe first checks the existing SWD identification, RDP1/RDP2 and
DBG_ID, and requires application VTOR 0x08002800. On each block it checks
DMA flags and all eight channel enable bits, saves channel 1 configuration
and 1 KiB SRAM at 0x20004000, copies, validates transfer completion,
reads the block, confirms that the DMA channel has stopped, restores and
verifies the SRAM and channel configuration, and
releases SWD. Only this SRAM range, channel 1 registers/flags and the DMA
clock bit are writable. No reset, flash programming, erase or option-byte
changes are implemented. The target CPU remains running, so RAM and DMA
ownership assumptions require an isolated, powered bench and interrupting
a session can leave volatile state disturbed. If any command stops, power
cycle the isolated Raise after disconnecting SWD; retain the session log.
Never use this on a connected vehicle. The V0112 hardware is not yet
tested with v11. CI is a protocol/transfer model and ESP build, not a
physical readout.

1. Disconnect Raise from the ESP32 before flashing the ESP32-only merged
   `raise-swd-diag.bin` to its own flash at 0x0. See existing wiring above.
   On Windows, with the artifact extracted and COM8 replaced as needed:

       py -m pip install esptool==4.8.1 pyserial
       py -m esptool --chip esp32s3 --port COM8 write_flash 0x0 raise-swd-diag.bin
2. Reconnect only GPIO8, GPIO10 and common GND to confirmed pads with
   supplies off. Power Raise separately, no CAN or head-unit connection.
3. On Windows, close miniterm. Install pyserial if needed (`py -m pip install pyserial`).
   Run in the extracted artifact directory:

       py backup_raise.py COM8

   Replace COM8 with the actual ESP32 serial COM port. Allow several minutes.
   If the fast connection fails, power-cycle the isolated Raise, then use
   `py backup_raise.py COM8 --slow --output raise-backup-slow`.
   Do not run overlapping sessions. The output directory must not exist.

The Python tool saves two separate 131072-byte passes, requires correct
block addresses, CRC-32, complete responses, identical bytes, plausible
loader and app vector tables, and the V0112 version tag before writing
full-flash-128k.bin and SHA256SUMS.txt. A partial/mismatched pass remains
available for investigation and is not labelled a qualified backup.
No automatic installation or data upload. Power-cycle Raise after the
session with SWD disconnected. Retain both passes and session.log.
