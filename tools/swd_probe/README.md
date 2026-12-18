# Raise SWD probe / ESP32-S3 Super Mini

Separate temporary ESP firmware, based on Espressif ESP USB Bridge (commit
`09a160432555ba936a47a1b32ca7fbf17922d709`). This replaces the CAN sniffer on the ESP only, not the Raise firmware.
The probe exposes the standard USB CMSIS-DAP interface. It is write-capable:
the first session is for identification only, with no target flash commands.

## Flash the ESP only

1. Disconnect the Raise and SN65HVD230 completely.
2. Download the `raise-swd-esp32s3-4mb-v2` GitHub Actions artifact.
3. Confirm the ESP has at least 4 MB of flash. Put it in ROM download mode
   (hold BOOT, tap RESET, release BOOT).
4. Flash `raise-swd-esp32s3.bin` to the ESP32-S3 at address `0x0`. This is a
   merged image; do not add the CAN sniffer image. In Espressif Flash Download
   Tool select ESP32-S3, USB/COM port and the file/address; do not enable erase-all.
5. Reset the ESP, verify the USB CMSIS-DAP device enumerates in Windows.
   USB data cable required. If it does not appear, do not connect Raise.

## Target wiring — conditional, not verified on this Raise board

Power Raise separately on the bench using its verified normal supply, not the
vehicle. With power applied but the ESP disconnected, measure pad 1 relative
to confirmed GND pad 3. Verify pad identity and the target's 3.3 V logic domain
before connecting any signal. If uncertain or not 3.3 V, stop. Turn both devices
off before wiring.

| ESP32-S3 | Candidate Raise pad |
| --- | --- |
| GND | 3 (GND) |
| GPIO8 | 2 (SWDIO) |
| GPIO10 | 4 (SWCLK) |

Leave VDD (pad 1) and NRST (pad 5) disconnected. No UART, BOOT or reset
connections. Do not power Raise from ESP. Never connect these pads to 12 V.
The pad assignment is a hypothesis, not a qualified pinout.

## First session

Verify USB enumeration without Raise. Next identify the target SWD port and
MCU; use a low SWD clock. Do not unlock read protection, erase, write flash,
or guess the flash geometry. If protection blocks access, stop and document
the result. A verified backup and recovery path are required before generating
an installable Raise firmware. No Raise write image is included.

Upstream: https://github.com/espressif/esp-usb-bridge

## USB compatibility revision

The original bridge reused its JTAG subclass/protocol (FF/01) in SWD mode. This
causes strict CMSIS-DAP v2 discovery to reject the interface even when Windows
lists it. The build patches the SWD descriptor to 00/00 and confirms the
resulting descriptor bytes in the application binary. JTAG mode is unchanged.
