# Mazda CAN Sniffer

ESP32-S3 Super Mini + SN65HVD230, Mazda 3 BK. v0.2 firmware; 4 MiB provisional flash profile. Hardware not yet tested.

## Features

- Local Wi-Fi access point `Mazda-CAN` (password `mazda-sniffer`), web UI at http://192.168.4.1; no Internet required.
- Start/stop passive TWAI reception, 125/500 kbit/s selection (physical bus must match).
- ID/DLC/data/count/last-interval frequency, changed bytes since previous snapshot, ID filter.
- Latest 1024 frames in a RAM ring, CSV export; explicitly reports overwritten frames, ID table overflow and TWAI missed/overrun counters. No SD card, unlimited on-device log, exact bus timestamp, interpretation of physical quantities or CAN TX.
- Starts stopped. Dedicated RX task, fixed storage, no transmit queue or transmit API. Switching to a new running mode resets capture. Stop retains capture; switch physical wiring with ignition off.

## USB recording on Windows

Download both workflow artifacts: firmware and `mazda-can-windows-logger`. Extract and launch MazdaCANLogger.exe (no Python installation needed for the packaged executable). Source mode: install tools/requirements.txt and run tools/can_logger.py with Python 3.11.

1. Connect ESP32 via its native USB data port. Close any serial monitor.
2. Select the COM port, click Connect and save CSV, choose a file.
3. Select 125/500 for the actual physical bus and click Start CAN. Wi-Fi UI remains available; do not change bus independently during a test.
4. Enter action labels and click Mark just before/after each test. The GUI stores both the requested marker and the device-timed acknowledgement.
5. Stop CAN, wait for the status to show 0, then Disconnect. Wait for confirmation before unplugging.

The USB recorder is disk-limited, not limited to the 1024-frame web snapshot. Capture records contain device receive timestamp (microseconds since boot), sequence, bitrate, ID, format, DLC, hex and periodic loss/status records. The USB task uses a 1024-frame nonblocking queue. USB loss is conservative for partial writes, sequence gaps show missing received frames, and TWAI missed/overrun counters track hardware/driver loss. The device may restart or lose USB; retain status and marker rows and check for gaps. Status counters are snapshots, not exact per-frame timestamps, and TWAI counters reset at each new active mode. Marker acknowledgements are device command-processing timestamps, not a measurement of the physical action. No throughput or board-level test has been performed yet. GUI is not intended for driving. Use a stationary car or an independent passenger operating the computer.

CSV columns are documented by their headers. Rows can appear out of device-time order due to the USB queue; sort by device_us within each boot if needed. Host timestamps are receipt time, not bus time. Firmware logs only classic CAN. No vehicle transmission commands are supported.

## Build / first flash

GitHub Actions builds named 4 MB artifact and runs native model test. See [FLASH.md](docs/FLASH.md). Confirm actual Flash size and exact board before flashing. Test on USB with no car attached first.

## Bench and vehicle wiring

Proposed GPIO4 TX and GPIO5 RX, 3.3V VCC and common ground. Verify actual board labels and SN65HVD230 module pinout. For a strictly passive device, set transceiver RS high (3.3V, driver disabled while receiver remains active) **only if the exact SN65HVD230 and RS wiring are verified**; never tie a hard-grounded RS pad to power. On boards where RS cannot be configured, verify passive operation before connecting to vehicle. Prefer hardware driver disable in addition to software listen-only.

OBD2: MS-CAN H=3, L=11, 125 kbit/s; HS-CAN H=6, L=14, 500 kbit/s; signal ground pin 5. Verify Mazda-specific wiring before connection. No additional 120 ohm resistor across an already terminated vehicle bus. Disconnect power before wiring/ohmmeter checks; do not bridge bus pairs. Power ESP from USB, not raw car 12V. First test stationary, no vehicle commands. No PCB modification on the car or Raise adapter.

## Research

Prior Raise work is preserved at https://github.com/14vvp93/mt8163_canbus and https://github.com/14vvp93/public_worker. No Raise code or hardware writes are included in this initial passive sniffer.
