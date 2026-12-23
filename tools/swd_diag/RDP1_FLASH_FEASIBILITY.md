# N32G432 RDP1: non-destructive flash-programming feasibility gate

## Physical evidence (Raise RZ-MZD05, ESP32-S3 SWD v12)

- SWD DP ID: `0x2BA01477`; Cortex-M4 CPUID `0x410FC241`; debug ID `0x31244317`.
- Latched FLASH_OB: `0x03FFFC1E` (RDP1 asserted, RDP2 not asserted).
- Option words at `0x1FFFF800`: `F807FF00 FFFFFFFF FFFFFFFF FFFFFFFF FFFFFFFF`.
- FLASH_STS `0x00000020`; FLASH_CTRL `0x00000280` (controller locked); FLASH_WRP `0xFFFFFFFF`.
- Application VTOR `0x08002800`.
- SRAM-only DMA loopback: `DMA_LOOPBACK_OK_SRAM_ONLY`. DMA clock was restored from `0x00001015` to `0x00001014`.
- Original owner V0112 full-flash 128 KiB backup: SHA-256 `e04e37d908134553b905fc105344be117a23f454343e9d4c8a9415711b9bd9c0`.

## What this establishes

SWD DP/AP access, peripheral register reads, SRAM writes and a DMA SRAM-to-SRAM transfer work with RDP1 enabled. It does **not** establish Flash erase/program permissions, or that arbitrary code can execute from SRAM, or that the flash controller can be unlocked while RDP1 is active.

The DMA loopback never targets Flash. DMA transfers and Flash programming are different operations: writing to Flash through a bus master is not sufficient unless the Flash controller permits programming in the current protection state.

## Current implementation review

- `tools/swd_diag/src/backup.h`: DMA scratch SRAM and channel 1 are saved/restored. Only SRAM, DMA, and its clock are written.
- `tools/swd_diag/src/recovery.h`: `RecoveryMode::Info` reads the protection/options and controller state. Separate `Unlock` and `Restore` modes are destructive and MUST NOT be used to test RDP1 write feasibility.
- The existing restore path expects RDP0 and intentionally does not claim to work under RDP1.
- `FLASH_CTRL=0x280` indicates the Flash controller is locked in the captured state. This alone does not establish whether unlocking/programming is permitted at RDP1.

## Next qualification gates

1. Obtain and review the exact N32G43x/N32G432 vendor reference-manual rules on RDP1, Flash programming, and SRAM execution; distinguish direct CPU access from DMA/bus-master access.
2. Build a **read-only** controller-state preflight with strict fixed addresses and no key writes, option-byte writes, core halt/reset, Flash address writes, or DMA-to-Flash transfers.
3. Add CI model tests verifying the complete allowlist and rejecting all Flash/option-byte writes and unlock sequences in this preflight.
4. Only after the vendor restrictions are established, design a separately approved hardware experiment. Never probe programming by writing a real Flash word/page while preserving the existing bootloader is a requirement.

## Safety / recovery boundary

Changing RDP1 to RDP0 triggers main-Flash erasure after the required reload/power cycle. This is a different, explicitly destructive recovery strategy and requires separate user approval. Preserve the verified full backup and do not confuse an SRAM-only success with authorization to erase or program Flash.

No additional physical operation is authorized by this document.


## Physical recovery validation — 2026-12-23

Owner bench and vehicle tests confirmed the complete V0112 recovery cycle using ESP32-S3 SWD-DIAG v13 and the paced host uploader (commit 3911902; CI #32 passed).

- Full 131072-byte backup SHA-256: `e04e37d908134553b905fc105344be117a23f454343e9d4c8a9415711b9bd9c0`.
- Initial upload failed with incomplete data; 64-byte writes with 20 ms pacing resolved the observed failure. Buffer overflow remains a hypothesis.
- Upload-only test returned `UPLOAD VERIFIED; no target write command sent`.
- Unlock returned `RECOVERY_POWER_CYCLE_REQUIRED` and `RECOVERY DONE; pins high impedance`.
- After power cycle: FLASH_OB `0x03FFFC1C`, option word `0xF8075AA5`, FLASH_STS `0`, FLASH_CTRL `0x80`, WRP `0xFFFFFFFF`: RDP0 confirmed.
- Restore returned `RECOVERY_FULL_IMAGE_MATCH` and `RECOVERY DONE; pins high impedance`.
- After boot: FLASH_OB `0x03FFFC1E`, option word `0xF807FF00`, FLASH_STS `0x20`, FLASH_CTRL `0x280`, RCC_CTRL `0x030355C3`: RDP1 returned without an explicit host relock command.
- Owner confirmed adapter works in vehicle.

The full-image restore and readback are physically validated for this exact V0112 backup. The precise relock code path, arbitrary image programming, and other N32G432 devices remain unvalidated. Do not remove the pinned-image safety gate until a separate candidate validation and recovery design is reviewed.


# Candidate programming design

Keep v13 stock recovery unchanged as the independently validated fallback. Candidate programming is a separate future command, not a relaxation of the pinned stock SHA check.

## Image preparation

Build a 128 KiB image from the verified V0112 backup and a linked application for 0x08002800–0x0801F7FF (116 KiB). Preserve IAP (first 10 KiB) and service tail (last 2 KiB) byte-for-byte. Reject oversize images, invalid vector tables, wrong target, and mismatched hashes. Require a separately supplied expected candidate SHA-256 and verify it on the probe. Never treat a hash as proof of compatibility.

## Acceptance gates

1. Offline candidate construction and tests, no target writes.
2. Separate probe command with candidate verification; stock recovery commands remain pinned.
3. Confirm stock backup and recovery availability before any destructive operation.
4. Require explicit candidate programming confirmation and RDP0. Reuse page erase/program/readback implementation.
5. Verify entire image before power cycle; check boot and RDP state after reset.
6. Vehicle functional validation; retain exact stock recovery artifact.

## Limitations

Stock V0112 recovery is physically validated; candidate programming is not. Stock startup returned to RDP1, so the precise relock path must be investigated before assuming RDP0 persists. Do not alter the IAP or service tail as part of application-only development. This document is a design proposal, not an implemented programming command.
