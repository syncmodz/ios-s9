# Teste GPU com Log Persistente — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a bounded Adreno bring-up test that writes a recoverable log to a reserved raw-UFS area, runs the existing CP canary only after GX activation, and stops with an instruction to return to TWRP.

**Architecture:** Extend the existing repo M12 shim rather than the inferior parallel shim. Add a small raw-UFS writer beside the existing read-only UFS probe, a fixed 64-KiB two-slot journal at the tail of the 64-MiB boot partition, and a host reader that pulls/validates the journal from TWRP. The M12 flow records every already-proven stage, records the GX/RSC/CM3 failure, and only executes `RBBM_STATUS`, `CP_ME_INIT`, `CP_NOP`, and `CP_MEM_WRITE` after GX succeeds.

**Tech Stack:** freestanding AArch64 C shim, existing UFSHCI/SCSI code in `s9/shim/ufs.c`, existing M12 CP/SMMU code, TWRP `adb shell dd`, host Python 3 with `-I`, SHA-256/CRC32.

## Global Constraints

- Write only the reserved tail of the 64-MiB `boot` partition; never write userdata, recovery, GPT, modem, persist, or bootloader.
- Use 4096-byte aligned UFS writes and readback verification for every journal commit.
- Refuse to write until partition capacity and the reserved interval are validated.
- Preserve two journal copies; never treat a `RUNNING` record as success.
- Do not retry GPU or UFS operations automatically after a fault or timeout.
- The shim must not auto-reboot after the test; it must display “TESTE TERMINOU — VOLTE AO TWRP PARA LER O LOG”.
- Every device flash uses push → on-device hash → dd → sync → readback hash comparison.
- Run host tests before any device flash; label device results as unverified until the journal is pulled and CRC-validated.

---

## File Map

- **Modify:** `s9/shim/ufs.h` — expose capacity validation, aligned block read/write, and UFS status types.
- **Modify:** `s9/shim/ufs.c` — retain existing read-only probe and add bounded SCSI WRITE(10), block readback, and boot-tail validation.
- **Create:** `s9/shim/gpu-log.h` — packed journal/header/event definitions, states, event IDs, CRC API, and fixed layout constants.
- **Create:** `s9/shim/gpu-log.c` — two-slot journal implementation using the UFS interface; no GPU logic.
- **Modify:** `s9/shim/m12.c` — initialize journal, emit events, alter final screen/no-auto-reboot, and record CP/GX results.
- **Modify:** `s9/build.sh` — compile `ufs.c` and `gpu-log.c` into M12 and reject oversized images overlapping the journal region.
- **Create:** `s9/tools/pull-gpu-log.sh` — pull exactly 64 KiB from TWRP without rebooting.
- **Create:** `s9/tools/read-gpu-log.py` — validate both slots, CRCs, generation, and print events.
- **Modify:** `s9/shim/host_test_m12.c` — host-test journal encoding/CRC/layout and existing CP invariants.
- **Modify:** `s9/NOTES.md` — record implementation, hashes, device result, and remaining GPU blocker.

---

### Task 1: Validate the raw boot-partition geometry on host and TWRP

**Files:**
- Create: `s9/tools/check-gpu-log-region.sh`
- Modify: `s9/tools/flash-twrp.sh:1-25`

**Interfaces:**
- Produces `BOOT_BYTES=67108864`, `LOG_OFFSET=67043328`, `LOG_BYTES=65536` (64 MiB minus 64 KiB) for later tasks.
- Exits nonzero if the image size is greater than `LOG_OFFSET` or the target partition is not exactly 64 MiB.

- [ ] **Step 1: Write the failing geometry check.**

The script must run with `ADB_LIBUSB=1`, resolve `/dev/block/platform/soc/1d84000.ufshc/by-name/boot`, call `blockdev --getsize64`, and reject any size other than `67108864`.

- [ ] **Step 2: Run it in TWRP.**

Run:

```bash
cd "/home/caelestia/iOS port para o S9/ios-s9/s9"
ADB_LIBUSB=1 tools/check-gpu-log-region.sh
```

Expected: print the device path, `boot_bytes=67108864`, `log_offset=67043328`, and `log_bytes=65536`.

- [ ] **Step 3: Add the flash guard.**

Before pushing an image, `flash-twrp.sh` must compare `stat -c %s "$img"` to `67043328` and abort with `image overlaps persistent GPU log tail` when too large. Do not use `adb reboot` in the script.

- [ ] **Step 4: Re-run the check and commit.**

```bash
git add tools/check-gpu-log-region.sh tools/flash-twrp.sh
git commit -m "s9: guard boot tail reserved for GPU logs"
```

---

### Task 2: Add safe UFS block writes with readback

**Files:**
- Modify: `s9/shim/ufs.h`
- Modify: `s9/shim/ufs.c`

**Interfaces:**
- `int ufs_boot_log_geometry(uint64_t *boot_bytes, uint64_t *log_lba, uint32_t *log_blocks);`
- `int ufs_read_blocks64(uint64_t lba, uint32_t blocks, void *dst);`
- `int ufs_write_blocks64(uint64_t lba, uint32_t blocks, const void *src);`
- `int ufs_write_verify_blocks64(uint64_t lba, uint32_t blocks, const void *src);`

- [ ] **Step 1: Add host-testable CDB construction tests.**

Test that WRITE(10) uses opcode `0x2A`, big-endian 32-bit LBA, big-endian 16-bit block count, and data-in/out flags are opposite. Keep the test helper independent of MMIO.

- [ ] **Step 2: Implement WRITE(10) beside existing `read_blocks`.**

Refactor the existing `scsi()` direction argument into `enum ufs_direction { UFS_NONE, UFS_READ, UFS_WRITE }`. Set command flags to `0x40` for device-to-host and `0x20` for host-to-device, and set `utrl[0].dw0` data direction accordingly. Preserve the existing timeout, OCS, response UPIU, and single-slot ownership checks.

- [ ] **Step 3: Implement geometry validation.**

Read capacity, require 4096-byte logical blocks, compute `boot_last_lba` from the known 64-MiB boot partition, and set `log_lba = boot_last_lba - 16 + 1`. Reject overflow, a capacity smaller than the boot partition, non-4-KiB blocks, or a log range outside the partition.

- [ ] **Step 4: Implement write-then-read verification.**

Write one aligned block, read it back, compare all 4096 bytes, and return distinct errors for capacity, command timeout, OCS/status, or mismatch. Never issue a write outside the validated 16-block range.

- [ ] **Step 5: Run host tests and the read-only TWRP probe.**

Run:

```bash
cc -I shim shim/host_test_m12.c -o /tmp/host_test_m12
/tmp/host_test_m12
ADB_LIBUSB=1 tools/check-gpu-log-region.sh
```

Expected: host tests pass; geometry check passes. Do not write UFS yet.

- [ ] **Step 6: Commit.**

```bash
git add shim/ufs.c shim/ufs.h
 git commit -m "s9: add bounded verified UFS block writes"
```

---

### Task 3: Implement the two-slot persistent journal

**Files:**
- Create: `s9/shim/gpu-log.h`
- Create: `s9/shim/gpu-log.c`
- Modify: `s9/shim/host_test_m12.c`

**Interfaces:**
- `int gpu_log_begin(void);`
- `void gpu_log_event(uint16_t stage, uint16_t kind, uint32_t code, uint64_t value);`
- `void gpu_log_finish(uint32_t final_state, uint32_t reason);`
- `int gpu_log_readback_test(void);`

- [ ] **Step 1: Define the packed format.**

Use the approved `gpu_log_header` and `gpu_log_event` layout from `docs/superpowers/specs/2026-11-24-gpu-persistent-test-design.md`. Use `magic = "S9GPULOG"`, `version=1`, `GPU_LOG_SLOT_BYTES=32768`, `GPU_LOG_TOTAL_BYTES=65536`, and states `EMPTY=0`, `RUNNING=1`, `DONE=2`, `FAIL=3`.

- [ ] **Step 2: Add CRC32 and host tests.**

Implement the standard reflected CRC32 polynomial `0xEDB88320`, initial value `0xFFFFFFFF`, final XOR `0xFFFFFFFF`. Test: empty payload, known string `"123456789"` equals `0xCBF43926`, header CRC excludes its own CRC field, and a flipped payload byte invalidates the slot.

- [ ] **Step 3: Implement transactional slot commits.**

Read both slots, choose the highest valid generation, construct the next slot in a 32-KiB aligned buffer, write payload blocks first, write the header with `RUNNING`/final state last, and verify by reading the entire slot back. On a failed write/readback, keep the previous valid copy and stop the test.

- [ ] **Step 4: Add event-specific wrappers.**

Use event IDs for energy, SMMU, GMU, HFI, PERF, BW, TEST, RSC, GX_OOB, AO_IRQ, FENCE, SPTPRAC, RBBM, CP_ME_INIT, CP_NOP, CP_MEM_WRITE, and final state. Each event writes the stage/code/register and value; no event depends on the display.

- [ ] **Step 5: Run host tests.**

```bash
cc -I shim shim/host_test_m12.c shim/gpu-log.c -o /tmp/host_test_m12
/tmp/host_test_m12
```

Expected: all existing CP/PAS/SQE tests plus journal/CRC/layout tests pass.

- [ ] **Step 6: Commit.**

```bash
git add shim/gpu-log.h shim/gpu-log.c shim/host_test_m12.c
git commit -m "s9: add transactional persistent GPU test journal"
```

---

### Task 4: Integrate journal events and final no-reboot screen in M12

**Files:**
- Modify: `s9/shim/m12.c:shim_main, gmu_boot_with_hfi, hfi_talk, gx_rail_on, cp_bringup, pas_zap_probe`
- Modify: `s9/build.sh`

**Interfaces:**
- M12 calls `gpu_log_begin()` before any risky GPU-core access.
- Existing `gpu_log_event()` calls record every diagnostic value.
- `gpu_log_finish(GPU_LOG_DONE, reason)` runs only after all requested stages complete; any bounded failure uses `GPU_LOG_FAIL`.

- [ ] **Step 1: Include and compile the journal.**

Add `gpu-log.c` to the M12 source list in `build.sh`. Keep M12’s existing CP/SMMU implementation unchanged except for event calls and final control flow.

- [ ] **Step 2: Record existing stages.**

After each existing `showhex` or ACK, call `gpu_log_event` with the corresponding stage and register/code. Record `GMU2HOST_INTR_INFO`, `GMU_AO_HOST_INTR_STATUS`, `GMU_AHB_FENCE_STATUS`, `GMU_RPMH_POWER_STATE`, SPTPRAC, and GX GDSCR both before and after OOB.

- [ ] **Step 3: Make CP test conditional on GX success.**

Keep the existing guard: if GX OOB or SPTPRAC fails, log `GPU_LOG_FAIL` and do not read any 3D-core MMIO. If GX succeeds, run the existing fault-isolated `RBBM_STATUS` canary, then CP_ME_INIT, CP_NOP, and CP_MEM_WRITE with bounded waits. Log expected and observed scratch values.

- [ ] **Step 4: Stop without reboot.**

Replace `countdown_reboot(...)` on this test path with a final screen that says exactly:

```text
TESTE TERMINOU
VOLTE AO TWRP PARA LER O LOG
NAO REINICIAR AUTOMATICAMENTE
```

Keep the watchdog fed while waiting in a bounded display loop or park safely after the final UFS commit. Do not call `reboot()`.

- [ ] **Step 5: Build and validate relocations.**

```bash
CROSS_COMPILE="/home/caelestia/iOS port para o S9/s9port/toolchain/root/usr/bin/aarch64-linux-gnu-" \
EXTRA_CFLAGS="-DM11G_TRY_GX_RAIL=1 -DM12_TRY_CP=1" ./build.sh m12
```

Expected: build succeeds, no `ABS64` relocations, image size is less than `67043328` bytes, and host tests pass.

- [ ] **Step 6: Commit.**

```bash
git add shim/m12.c build.sh
git commit -m "s9: persist GPU bring-up result and stop for TWRP"
```

---

### Task 5: Add TWRP log extraction and decoder

**Files:**
- Create: `s9/tools/pull-gpu-log.sh`
- Create: `s9/tools/read-gpu-log.py`
- Modify: `s9/NOTES.md`

**Interfaces:**
- `tools/pull-gpu-log.sh OUTPUT` pulls exactly 65536 bytes from the boot tail and writes `OUTPUT.raw` plus `OUTPUT.raw.sha256`.
- `tools/read-gpu-log.py OUTPUT.raw` prints the newest valid slot and exits nonzero for no valid slot or `RUNNING` only.

- [ ] **Step 1: Implement raw extraction.**

Resolve the boot by-name path, require recovery/TWRP state, compute `skip = 67043328 / 4096`, use `dd bs=4096 skip=$skip count=16`, then `adb pull` a temporary file. Never run `adb reboot`. Preserve the raw file and SHA-256.

- [ ] **Step 2: Implement decoder.**

Parse little-endian packed header/events, validate magic/version, bounds, header CRC, payload CRC, and generation. Print every event in sequence order, clearly distinguish `RUNNING`, `DONE`, and `FAIL`, and return exit 2 for an interrupted `RUNNING` record.

- [ ] **Step 3: Add a synthetic decoder fixture test.**

Generate two slots in `/tmp`, corrupt the newest slot, and verify the decoder chooses the older valid generation. Then generate a valid `DONE` with CP_MEM_WRITE expected/observed equal and verify exit 0.

- [ ] **Step 4: Commit.**

```bash
git add tools/pull-gpu-log.sh tools/read-gpu-log.py s9/NOTES.md
 git commit -m "s9: add TWRP GPU log extraction and decoder"
```

---

### Task 6: Device validation, one supervised flash and one test boot

**Files:**
- Modify only generated output under `s9/out/`; do not alter bootloader or userdata.

**Interfaces:**
- Uses the validated M12 image from Task 4 and the extraction tools from Task 5.

- [ ] **Step 1: Verify TWRP identity and image hash.**

```bash
ADB_LIBUSB=1 adb devices
sha256sum out/boot-m12-persistent.img
```

Expected: exactly one `recovery` device; record the hash in `NOTES.md`.

- [ ] **Step 2: Flash with full verification.**

Push the image, hash it on-device, `dd` to the known boot path, `sync`, read back exactly the image length, compare SHA-256, and abort on mismatch. Do not boot until the comparison passes.

- [ ] **Step 3: Boot once and wait for the final screen.**

Use `adb shell "echo b > /proc/sysrq-trigger"`; do not use `adb reboot`. The owner takes a photo only if desired; the persistent log is authoritative. Wait for the screen instructing return to TWRP, then return manually.

- [ ] **Step 4: Pull and decode the log.**

```bash
ADB_LIBUSB=1 tools/pull-gpu-log.sh logs/gpu-m15
python3 -I tools/read-gpu-log.py logs/gpu-m15.raw
```

Expected: valid CRC/generation and a terminal `DONE` or `FAIL` event. A `RUNNING` terminal state means the test stopped unexpectedly and is not success.

- [ ] **Step 5: Record the result.**

Update `s9/NOTES.md` with image SHA-256, flash/readback SHA-256, boot outcome, journal state, exact failing stage or CP readback, and unfinished work. Commit only the notes/result, never raw device dumps or firmware.

---

## Self-review

- The design’s raw-UFS destination, two-copy journal, CRC, event list, final no-reboot screen, TWRP extraction, and CP canary each have an implementation task.
- No task assumes that UFS writing is already safe; Task 2 validates geometry and readback before Task 6.
- The existing M12’s proven SMMU/GMU/HFI/CP logic remains in place; only logging and final control flow are integrated.
- No task flashes the device before host build, relocation, journal, extraction, and readback checks pass.
- No unresolved placeholders, TODOs, or unspecified function names remain.
