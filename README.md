# Mazda CAN Sniffer

ESP32-S3 Super Mini + SN65HVD230, Mazda 3 BK. Initial v0.1 firmware; 4 MiB provisional flash profile. Hardware not yet tested.

## Features

- Local Wi-Fi access point `Mazda-CAN` (password `mazda-sniffer`), web UI at http://192.168.4.1; no Internet required.
- Start/stop passive TWAI reception, 125/500 kbit/s selection (physical bus must match).
- ID/DLC/data/count/last-interval frequency, changed bytes since previous snapshot, ID filter.
- Latest 1024 frames in a RAM ring, CSV export; explicitly reports overwritten frames, ID table overflow and TWAI missed/overrun counters. No SD card, continuous unlimited log, exact bus timestamp, interpretation of physical quantities or CAN TX.
- Starts stopped. Dedicated RX task, fixed storage, no transmit queue or transmit API. Switching to a new running mode resets capture. Stop retains capture; switch physical wiring with ignition off.

## Build / first flash

GitHub Actions builds named 4 MB artifact and runs native model test. See [FLASH.md](docs/FLASH.md). Confirm actual Flash size and exact board before flashing. Test on USB with no car attached first.

## Bench and vehicle wiring

Proposed GPIO4 TX and GPIO5 RX, 3.3V VCC and common ground. Verify actual board labels and SN65HVD230 module pinout. For a strictly passive device, set transceiver RS high (3.3V, driver disabled while receiver remains active) **only if the exact SN65HVD230 and RS wiring are verified**; never tie a hard-grounded RS pad to power. On boards where RS cannot be configured, verify passive operation before connecting to vehicle. Prefer hardware driver disable in addition to software listen-only.

OBD2: MS-CAN H=3, L=11, 125 kbit/s; HS-CAN H=6, L=14, 500 kbit/s; signal ground pin 5. Verify Mazda-specific wiring before connection. No additional 120 ohm resistor across an already terminated vehicle bus. Disconnect power before wiring/ohmmeter checks; do not bridge bus pairs. Power ESP from USB, not raw car 12V. First test stationary, no vehicle commands. No PCB modification on the car or Raise adapter.

## Research

Prior Raise work is preserved at https://github.com/14vvp93/mt8163_canbus and https://github.com/14vvp93/public_worker. No Raise code or hardware writes are included in this initial passive sniffer.
