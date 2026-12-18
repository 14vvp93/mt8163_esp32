# Mazda 3 BK CAN research strategy

Scope: 2007 European Mazda 3 BK, 1.4 ZJ-VE, manual gearbox, automatic HVAC, factory LCD, MT8163 Android head unit. One ESP32-S3 Super Mini (4 MiB assumed until measured), SN65HVD230, Windows laptop, multimeter. Research is passive-first; FORScan and other tools are optional sources of reference, not prerequisites.

## 1. Goals and boundaries

Build a reproducible map of standard and extended Classic CAN frames on MS-CAN (125 kbit/s) and HS-CAN (500 kbit/s). Distinguish actual wire traffic, diagnostic PID/DID responses and Raise UART transport. Map only signals physically available on the target variant. No CAN injection, OBD requests, ECU programming, steering-wheel simulation, LCD writes, or Raise firmware flashing during this study. Future active experiments need their own scope, safeguards, test environment, and approval. Do not use the research decoder for vehicle control or driver-safety decisions.

Primary repository: mt8163_esp32 (sniffer, logger, schema, test matrix, decoder, evidence and reports). Supporting mt8163_canbus (Raise reverse engineering) and public_worker (earlier captures/artifacts) remain unchanged unless specifically necessary. Reference source commits and hashes rather than cloning unrelated artifacts.

## 2. Existing software and readiness gates

Firmware v0.2: USB stream with device receive timestamps, sequence, CAN ID/format/RTR/DLC/payload, rate, queue/loss counters; starts stopped; no TX API; 1024-frame web history, unlimited-in-principle disk recording with bounded USB queue. Desktop logger: CSV, user marks plus device acknowledgement, CAN start/stop. Signal Explorer: live known candidate values, raw frames, two-second stable-bit comparison. Runtime on target hardware not yet verified. CI run 50306874920 passed; this is a software build, not automotive qualification.

G0 — Verify hardware off vehicle:
- Identify actual ESP32-S3 chip, flash size and pin labels, native USB link, SN65HVD230 marking, module RS wiring and any built-in 120-ohm resistor. Confirm 3.3 V supply and common ground. Never connect raw OBD battery voltage.
- Require verified hardware transmit disable via SN65HVD230 RS-high (driver off, receiver on). Do not drive a hard-grounded RS pad high. Do not assume software listen-only is electrically silent: Espressif documents a listen-only dominant-error-bit issue on ESP32-S3. Verify that the receiver still works, including at 500 kbit/s, before vehicle connection. If hardware disable cannot be established, stop and resolve it before any vehicle test.
- Ensure no added terminator on existing terminated car bus; check module unpowered, and do not use an ohmmeter on a powered circuit. Confirm connector orientation and vehicle-specific OBD mapping before attachment. No probing connectors carrying airbag/safety circuits, or bridging buses.
- Flash only after confirming board/flash; open USB GUI, validate stopped state, start/stop logger and file creation with no car attached. Confirm USB remains usable while Wi-Fi is enabled. Complete bench RX/USB capacity test with suitable known CAN traffic if available; if not, initial stationary receive-only vehicle test is conditional on completed electrical checks, followed by short capture qualification.
- The ESP is powered by USB; use laptop battery for first tests, avoid unverified external power paths. Use one bus at a time with ignition off and logger stopped before changing connection. No manipulation of wiring while vehicle is moving.

G1 — Qualify stationary acquisition:
- Start on the MS bus, OBD pins 3/11 and signal ground 5 only after verification. HS pins 6/14 are the separate bus; do not connect both at once.
- Short baseline (10–30 s), then 60–120 s, then 5–10 min on each bus individually. Save entire CSV, status and markers; record interface/firmware commit and hardware setup.
- Confirm plausible traffic, monotonic receive time within a boot, frame integrity, stable throughput, no unexpected electrical/vehicle symptoms. Check USB loss, malformed records, sequence gaps, driver missed/overrun, and reset status. Test Start/Stop and disconnect drain. If new vehicle warnings, error spikes or instability arise, stop and disconnect safely; do not continue.
- Pass if no observed loss during a qualifying window, no reset, no unexplained active bus error increase; record actual frame rate and disk size. This is no observed loss, not proof every bus frame reached the controller. Lossy sessions are retained for reference but not accepted as clean calibration evidence.

## 3. Offline research (before and alongside car sessions)

Sources in priority order:
1. Target-car observed raw traffic with independent physical/reference measurement.
2. 2007 Mazda workshop CAN signal chart (logical senders and signal existence, not numeric CAN IDs).
3. Our Raise binary and AutoCAN decoder notes in mt8163_canbus: exact CAN input byte operations and UART output separately.
4. First-generation Mazda public captures and tables (She-Devel, Madox, StarLine); variant metadata required.
5. AiM Mazda3 2004–2009 CAN J68C and Race Technology protocol docs; identify passive vs diagnostic channels.
6. Public SAE J1979 and Mazda-specific diagnostic PID/DID references, optional FORScan profile/logs or IDS material when legitimately available. A diagnostic request/response does not establish an unsolicited broadcast mapping. Do not copy BL/SkyActiv maps as BK facts.

Source URLs:
- https://www.mazdaspeedguide.com/i/manuals/mazda3/mazda3/b3e094055430t04
- https://she-devel.com/Mazda3_Controller_Area_Network_Experimentation.html
- https://she-devel.com/Mazda3_raw_CAN_monitor.txt
- https://www.madox.net/blog/projects/mazda-can-bus/
- https://support.starline.ru/communities/10/topics/127122-mazda-3-2006
- https://aim-sportline.com/download/ecu/stock/mazda/Mazda3_2004-2009_104_eng.pdf
- https://race-technology.com/wiki/index.php/ECUType/MAZDA3From2004-2009
- https://github.com/14vvp93/mt8163_canbus/tree/HEAD/docs/research/can
- https://www.ti.com/product/SN65HVD230
- https://docs.espressif.com/projects/esp-idf/en/v5.4.4/esp32s3/api-reference/kconfig.html (TWAI erratum)

Offline output: candidate map with source and exact variant; missing byte definitions preserved as unknown, not guessed. Current high-value candidates (zero-based byte indexing):
- 0x201, DLC8: RPM bytes 0–1 big-endian, raw-scale hypothesis; speed bytes 4–5 big-endian, divide by 100 hypothesis. Observed on MS/HS in a public 2005 capture, exact target scale not verified.
- 0x420, DLC8: coolant byte 0 minus 40 hypothesis; byte 2 cyclic counter candidate, not fuel level or calibrated consumption.
- 0x433, DLC8: byte 0 bit 7 door-related (individual doors/trunk unresolved); byte 3 bit 6 high-beam candidate; ambient arithmetic from Raise research must remain independent from physical temperature calibration.
- 0x265, DLC2, MS: byte 0 bit 5 left-indicator phase candidate; right and hazard not mapped.
- 0x285 ignition, 0x295 A/C, 0x2A0 HVAC, 0x43E additional body source, 0x460 disputed restraint/ignition meaning: ID-level leads only unless more evidence is imported. 0x430 observed HS-only in one public log, no confirmed fuel-level identity.
- 0x400, 0x401 and other Raise dispatcher IDs: preserve source note and exact wire/host distinction. A Raise UART message is not a CAN frame.
- Standard OBD example: service 01 PID 05 ECT, 0C RPM, 0D speed; these are diagnostic references, not broadcast frame IDs.

## 4. Capture method and experiment matrix

The user performs controlled physical actions and labels them on the Windows logger. No FORScan is required for first pass. Execute test_matrix.csv in order by priority, only where equipment exists and action is safe. Rows are proposals, not executed measurements.

Baseline:
- Record ignition/accessory state, engine stopped/running, HVAC mode, parking and parking brake state, ambient conditions, existing Raise connection, bus, firmware and logger versions, and any reference instrument. Save untouched factory state; do not change configuration.
- Run a no-action negative-control session, and two quiet control windows before a set of actions. Record labels before and after each action, no ambiguous overlapping changes. Let other actuators settle.
- Hold steady state for at least 3–5 s around each two-second comparison window. Capture baseline, wait for completion, act, then compare. Repeat in both directions, at least five complete A→B→A cycles, split over at least two clean sessions when possible. For lights/indicators, buttons and other brief/pulsed signals, retain full timeline, use action markers, not only the steady-state tool.
- Unknown bits that change together are all candidates. Negative controls, changing unrelated functions, independent door tests and repeats remove confounding counters, checksums, mirrored signals and coupled actions. Record evidence if multiple signals remain inseparable.
- User observation saved from the GUI is local evidence, not an automatic validated decode. Keep raw logs even for failed experiments.

Quantitative tests:
- Coolant: cold start, warm-up curve in a well-ventilated stationary location, no prolonged unattended idling; reference actual temperature via independent instrument or a diagnostic reading only if available. Without real temperature reference, label a warming-correlated field, not an exact °C calibration.
- RPM: stationary, neutral, parking brake set, short safe stable plateaus at idle and moderate RPM; compare tachometer, do not rev a cold engine. Use at least three distinct points and a separate held-out point/repeat.
- Speed: only legal safe driving, an independent passenger operates laptop, or use passive logging initiated before driving and reference recorded GPS by passenger. No logging interaction by driver. Never simulate speed on stands or force wheel spin. Compare at several steady speeds; speedometer/GPS have uncertainty. If passenger/reference unavailable, defer this test.
- Ambient: compare stock display and external thermometer at several naturally occurring temperatures, allow sensor settling; not a cabin-temperature project. Fuel level: stable parked on level ground, compare gauge and real refills across sessions. Gauge/volume/consumption are separate.
- HVAC: all control settings with variations one at a time; distinguish requested setpoint/mode, indicators and actual compressor engagement. Do not infer measured cabin temp from requested setpoint.
- Steering buttons: short/long press, repeat/release as supported; observe CAN and existing Raise/stock behavior. ADC or steering control may be outside accessible CAN. No transmission or spoofing.
- No airbag/seatbelt/ABS manipulations while driving. No brake/ABS/emergency tests beyond normal parked pedal/indicator observation. No deliberate fault creation or safety-system activation. No opening doors while driving.

Single ESP constraint:
- MS and HS runs are sequential, not simultaneous; repeat the same scripted actions on both if necessary. Key every decoded signal by bus, ID, format and valid DLC. A mirrored ID on both buses may have distinct freshness/latency or payload. Do not claim exact forwarding delay between asynchronous sessions. A second independent interface would be required for a synchronized gateway/latency study.

## 5. Offline analysis pipeline and tool roadmap

Current GUI already shows candidate map/raw frames/stable bit differences. Next development milestones, not implemented by this strategy:
- Import and replay recorded CSVs without device; session browser, device-time timeline, user marks, raw frame search and filters, per-ID count/rate, DLC variants, missing frames and newly seen IDs. Export evidence excerpts with exact source CSV hash and timestamp bounds.
- Correlation: bit toggle versus marker, event onset/offset, phase or periodicity, repeated trials, negative controls, rank by reproducibility and penalize unrelated changes. Show "candidate" or "ambiguous", not invented exact identity.
- Numeric discovery: scan plausible bit widths (8/16 first, then packed fields, signedness, endianness), fit scale/offset on training points, verify on separate reference points; compare correlation, residual error, monotonicity, saturation/sentinels. Detect cyclic rolling counters, constant fields and multiplexing; use manufacturer evidence for checksums and never label correlation as physical meaning without a reference.
- Candidate management: signal database plus explicit validation workflow, operator evidence, competing hypotheses, per-bus source history and status. Do not overwrite earlier source evidence or promote automatically.
- Regression replay: synthetic malformed/short/RTR/extended frames, wrong bus/format, reset, loss, stale/sentinel values, independent sources, conflicting observations; then exact target captures. No unbounded memory, reject invalid/mismatched input. Add candidate definitions only with provenance.
- Desktop UI improvements: predefined experiment buttons, baseline/current action panel, repeat count, confidence/evidence table, numeric reference entry, plots, nearest marker timeline and offline session import. GUI still independent of real-time vehicle control.

## 6. Evidence and confidence policy

Keep separate statuses:
- unknown: observed ID/byte/bit but no established physical meaning.
- candidate: plausible source or temporal relationship; may show tentative decoded value.
- observed: correlated with labeled target action in clean captures; exact identity/scale not yet independently validated.
- verified_on_target: repeated clean positive/negative and reverse trials; independent reference where required; no competing equivalent hypothesis, exact mapping and valid ranges documented. This applies only to this target configuration unless separate variants tested.
- rejected/unsupported: evidence contradicts candidate or signal not seen after stated tests; absence in one capture never proves absence from vehicle.
Diagnostic-only is a separate transport classification, not a confidence level.

Record each signal: unique name, bus rate, CAN ID, 11/29-bit type, DLC constraints, start byte/bit, mask/length, endian, signedness, factor/offset, unit, enums, invalid/sentinel values, expected update rate, freshness timeout measured from real corpus, candidate source path/commit, capture IDs and SHA256, exact time spans, physical reference/uncertainty, repeat counts, known limitations, status. Do not publish a hard-coded freshness timeout until measured. If link stops, invalidate old data; do not treat zero as universal missing marker. Never silently choose one conflicting source; record source age and discrepancy, flag ambiguity.

Suggested target for boolean verification: >=5 complete reverse cycles across >=2 clean sessions, no contradictory negative-control transition, test similar neighboring controls. For numbers: >=3 distinct training points and >=1 independent held-out reference; additional repeats/range as feasible; tolerance defined from reference uncertainty and signal resolution, not arbitrary universal error. For transient keys/turn signals: repeated timing pattern and exact event evidence, including release. A known code without physical evidence stays a candidate.

## 7. Data organization and reproducibility

Keep original CSV immutable. Suggested layout within a research data directory (local by default; opt in before publishing raw vehicle logs):
- captures/<date>/<session_id>.csv
- captures/<date>/<session_id>.json (manifest)
- reports/<session_id>.md or generated JSON summary
- data/signals.json (reviewed database)
- tests/fixtures/ (small sanitized reproducible excerpts)
- docs/ (strategy, test matrix, source notes)

Manifest: vehicle variant (no VIN needed), bus and pins, board/transceiver settings, fw/logger commit, date/time/timezone, ignition/engine/HVAC state, active/inactive Raise, experiment IDs, reference instrument, operator notes, frame counts/loss counters, file hash, boot/reconnect boundaries, any unusual observations. Save device receipt timestamps and original host UTC. Mark timestamps reflect command handling, not physical edge. Order frames by device time only within same boot and retain sequence; marker/order may interleave due to USB backlog. Do not merge across boot sessions. Do not publish VIN, device identifiers, location or other personal traces without review. Start with short batches; disk capacity limits continuous logging.

Each offline batch produces an ID census, known/unknown matrix, candidate changes with source/evidence references, failures/limitations, suggested next tests. Maintain separate work items for physical tests and tasks possible with existing public or target logs. Never claim percentage complete relative to an unknowable total; report counts by confidence and coverage of the named experiment matrix.

## 8. Work order and deliverables

P0 Qualification: hardware and first USB capture (blocked until verified).
P1 MS-CAN stationary: doors individually/trunk, lights/indicators, steering buttons, HVAC, handbrake, ignition, ambient. Import known candidates; exact identities and negative controls first.
P2 HS-CAN and numeric calibration: coolant warmup, RPM, speed if safely possible, pedals, voltage, fuel candidates. Repeat shared actions on second bus; refine priorities.
P3 Unknown discovery: per-ID census on both buses, event and numeric correlation, multiplex/counter investigation, source comparisons; no guessing.
P4 Verified passive decoder: reviewed signal DB, tests and confidence/evidence report; invalid/stale/source conflict logic.
P5 MT8163 integration: only once supported fields are verified; deliver independent passive data service/API and display integration (speed, door status, lights, ambient, HVAC, buttons) without dependence on AutoCAN where practical. Keep Raise in place until required compatibility is proven. Active BC/LCD gestures or custom text are separate future research, not part of this passive milestone.

First requested user deliverable after hardware checks: MS quiet 30–60 s CSV, then a five-cycle door/boot/lights/button batch following the matrix. Then HS cold-to-warm and RPM if safe. Share CSV plus manifest; no FORScan required for the first batch.
