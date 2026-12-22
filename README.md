# Mazda CAN Sniffer

## Current USB-only firmware
Wi-Fi and HTTP are disabled. Use the Windows logger artifact and native USB data cable. USB queue 4096 frames; CAN RX and USB tasks pinned to separate cores. Existing CSV protocol and desktop tools retained. Start 125 for MS-CAN. Physically disconnect GPIO4 from CTX and pull CTX to 3.3 V through 10–12 kΩ; GPIO6 unwired. The phone instructions below are historical and do not apply to this build. Hardware validation pending.

ESP32-S3 Super Mini + SN65HVD230, Mazda 3 BK. Phone logger firmware; 4 MiB provisional flash profile. Hardware not yet tested.

## Phone recording (Ukrainian UI)

Connect to Mazda-CAN (password mazda-sniffer), stay connected without internet, open http://192.168.4.1 in a normal browser tab. Use one tab and one controller. Select 125 for MS or 500 for HS after verifying the physical pair. Start, optionally add marks, Stop, wait for stopped status and download each CSV part. Keep the screen awake. Same-rate Start after Stop makes a new session. Use a stationary vehicle or a passenger.

The phone commits binary batches to IndexedDB for this browser/origin. Reopening resumes the current ESP run. The ESP holds 4096 frames: outages, screen lock, a slow phone or storage limits can lose data. Gaps are counted separately from driver counters. A reboot or new capture discards any unread tail; it cannot be measured after reset. Export before clearing site data or changing devices. The current run is protected from deletion until stopped and drained. Use no private browsing. Storage is not guaranteed permanent. One CSV part holds up to 50,000 frames. Sequence starts at 1 per run. Device time is reception time in microseconds since boot. Flags distinguish extended and remote frames. A mark annotates the last committed frame at tap time, not a synchronized physical timestamp. The hex filter only affects the recent view. /monitor retains the grouped ID display and RAM-only CSV.
 
## Features

- Local Wi-Fi access point `Mazda-CAN` (password `mazda-sniffer`), web UI at http://192.168.4.1; no Internet required.
- Start/stop passive TWAI reception, 125/500 kbit/s selection (physical bus must match).
- ID/DLC/data/count/last-interval frequency, changed bytes since previous snapshot, ID filter.
- Latest 4096 frames in a RAM ring, legacy CSV snapshot limited to latest 1024 frames; explicitly reports overwritten frames, ID table overflow and TWAI missed/overrun counters. No SD card, unlimited on-device log, exact bus timestamp, interpretation of physical quantities or CAN TX.
- Starts stopped. Dedicated RX task, fixed storage, no transmit queue or transmit API. Switching to a new running mode resets capture. Stop retains capture; switch physical wiring with ignition off.

## USB recording on Windows

Download both workflow artifacts: firmware and `mazda-can-windows-logger`. Extract and launch MazdaCANLogger.exe (no Python installation needed for the packaged executable). Source mode: install tools/requirements.txt and run tools/can_logger.py with Python 3.11.

1. Connect ESP32 via its native USB data port. Close any serial monitor.
2. Select the COM port, click Connect and save CSV, choose a file.
3. Select 125/500 for the actual physical bus and click Start CAN. Wi-Fi UI remains available; do not change bus independently during a test.
4. Enter action labels and click Mark just before/after each test. The GUI stores both the requested marker and the device-timed acknowledgement.
5. Stop CAN, wait for the status to show 0, then Disconnect. Wait for confirmation before unplugging.

The USB recorder is disk-limited, not limited to the 4096-frame phone ring. Capture records contain device receive timestamp (microseconds since boot), sequence, bitrate, ID, format, DLC, hex and periodic loss/status records. The USB task uses a 1024-frame nonblocking queue. USB loss is conservative for partial writes, sequence gaps show missing received frames, and TWAI missed/overrun counters track hardware/driver loss. The device may restart or lose USB; retain status and marker rows and check for gaps. Status counters are snapshots, not exact per-frame timestamps, and TWAI counters reset at each new active mode. Marker acknowledgements are device command-processing timestamps, not a measurement of the physical action. No throughput or board-level test has been performed yet. GUI is not intended for driving. Use a stationary car or an independent passenger operating the computer.

CSV columns are documented by their headers. Rows can appear out of device-time order due to the USB queue; sort by device_us within each boot if needed. Host timestamps are receipt time, not bus time. Firmware logs only classic CAN. No vehicle transmission commands are supported.

## Build / first flash

GitHub Actions builds named 4 MB artifact and runs native model test. See [FLASH.md](docs/FLASH.md). Confirm actual Flash size and exact board before flashing. Test on USB with no car attached first.

## Bench and vehicle wiring

GPIO4 held HIGH (CTX), GPIO5 RX, internal TWAI TX routed to GPIO6 (leave GPIO6 unwired), 3.3V VCC and common ground. Verify actual board labels and SN65HVD230 module pinout. For a strictly passive device, set transceiver RS high (3.3V, driver disabled while receiver remains active) **only if the exact SN65HVD230 and RS wiring are verified**; never tie a hard-grounded RS pad to power. On boards where RS cannot be configured, verify passive operation before connecting to vehicle. Prefer hardware driver disable in addition to software listen-only.

OBD2: MS-CAN H=3, L=11, 125 kbit/s; HS-CAN H=6, L=14, 500 kbit/s; signal ground pin 5. Verify Mazda-specific wiring before connection. No additional 120 ohm resistor across an already terminated vehicle bus. Disconnect power before wiring/ohmmeter checks; do not bridge bus pairs. Power ESP from USB, not raw car 12V. First test stationary, no vehicle commands. No PCB modification on the car or Raise adapter.

## Research

[Full research strategy](docs/RESEARCH_STRATEGY.md) and [experiment matrix](docs/test_matrix.csv): passive-first target verification, evidence rules and phased work plan.


Prior Raise work is preserved at https://github.com/14vvp93/mt8163_canbus and https://github.com/14vvp93/public_worker. No Raise code or hardware writes are included in this initial passive sniffer.

## Signal Explorer (experimental desktop research)

Open Signal Explorer in the desktop logger after connecting and starting CAN.
- Known candidates: live decoded hypotheses from [BK raw signals](https://github.com/14vvp93/mt8163_canbus/blob/HEAD/docs/research/can/N12_BK_RAW_SIGNALS.md), [telemetry cross-check](https://github.com/14vvp93/mt8163_canbus/blob/HEAD/docs/research/can/RAISE_MS_CAN_TELEMETRY_CROSSCHECK.md) and [public capture audit](https://github.com/14vvp93/mt8163_canbus/blob/HEAD/docs/research/can/RAISE_BK_FULL_PUBLIC_CAPTURE_AUDIT.md). Candidate 201 RPM/speed, 420 coolant, 433 door-related bit and MS 265 left indicator. No physical mapping is marked confirmed on target 2007 ZJ.
- All CAN frames: latest payloads by bus/ID/format/DLC, hidden after three seconds without updates.
- Changed stable bits: enter an action label, capture baseline (hold state still until done), perform the action, then capture new state. Each window is two seconds of device receive timestamps; only overlapping frame types with at least three samples in each window participate. Stable bits that flip are candidates, including unknown IDs. This does not detect transient events reliably, nor establish quantitative formulas. Repeat inverse action and independently validate. Live raw values and CSV still support investigating numerical signals.
- Select a candidate and Save selected observation; the action and physical bit are recorded as a local human observation in CSV, not silently promoted to a verified global map. The desktop viewer shows up to 1000 bit candidates. Baseline is invalidated on observed sequence gaps, reset, bus change and changed loss counters. Windows may be delayed by USB backlog; no claim of exact action synchronization. No new CAN transmission.

## Automated Test Wizard (stationary stable-state signals)

Open Test Wizard after connecting and starting the correct physical bus, select a test, then follow prompts. Eleven initial stable-state tests (individual doors, trunk, parking/low/high beam, A/C request, recirculation, defrost) can be repeated on either bus. Only perform them safely while parked, after hardware transmit-disable/termination qualification. The GUI does not change any vehicle state.

The program runs two same-state negative-control windows, then five baseline/action/reverse cycles, 17 two-second windows in total. You perform the instructed physical action and press State ready — capture. It sends a USB marker, anchors the window to the device acknowledgement time, waits for frame and status confirmation, and automatically advances. The analysis requires stable bits in both directions with at least three samples per state, excludes changes found in the control windows, ranks repeated candidates (hits/5). It cancels on observed loss, bus changes, driver errors, device reset, invalid records, or timeout. A full 5/5 score is still an observed candidate, not physical proof; repeat in a separate independent capture.

The same CSV contains wizard_start, wizard_window_start/end, wizard_cycle, wizard_result and wizard_cancel rows (JSON in note) with run ID, device time bounds, raw-frame evidence and candidate results. Keep original CSV. No new firmware needed; uses existing v0.2 USB marker protocol. This wizard is for stable states: pulsed steering keys, turn indicators and quantitative / formula discovery need dedicated methods, not this steady-state comparison. No vehicle commands or automated control.

Numeric modes N01–N04 (coolant, RPM, ambient temperature, voltage) use four stationary reference points measured independently, with three points used to fit and the fourth held out for validation. Set your reference tolerance in the same unit, enter a distinct measured value at each plateau, then capture. Research tool scans byte-aligned 8/16-bit signed/unsigned and endian variants, median values, affine fits, plateau variation and holdout error. A candidate passing the tolerance is not definitive: retain independent evidence and repeat; packed/nonlinear signals, transient dynamics and reference-free absolute calibration are outside this version. Do not interact with the program while driving. If an independent coolant reference is unavailable, skip quantitative calibration and keep the raw warm-up trace. Numeric results are saved in the same CSV. 

## RX isolation and buffer update
GPIO4 is held HIGH after setup; GPIO6 must remain unwired. This is software isolation, not hardware transmit disable during reset. RX queue 512, phone ring 4096, legacy CSV snapshot 1024. Phone cursor advances only after IndexedDB transaction commits. Hardware timing and free heap under Wi-Fi load remain unverified.
