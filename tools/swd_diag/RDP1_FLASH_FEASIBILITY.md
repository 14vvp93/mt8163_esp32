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
