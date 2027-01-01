# E82 bench notes

This target is experimental. The stock loader handoff, clock setup, watchdog
timing, CAN bus and flash operations still need hardware validation. Start
with the standalone RAM kernel. Keep a verified backup and an independent
recovery method available before changing flash.

## Evidence from the stock bootloader

The inspected binary has a VLE reset header at `0x20000`. Its startup
drives GPIO4 high. The PLL configuration uses a 40 MHz crystal, a 360 MHz
VCO and a divider ramp from 16 to 2 for a 180 MHz core and 90 MHz platform.
The board code reuses the locked configuration when present. FlexCAN A
uses the crystal for 500 kbit/s and pads 83 and 84.

Both initialization paths at `0x288A6` and `0x28F4A` select the watchdog
descriptor at `0x21BF4`. Its single callback group at `0x21C04` initializes
the on-chip SWT at `0x2857C` and services it at `0x285CC`. The service
routine checks the executing core. Core 0 writes `0xA602`, then `0xB480`
to SWT_A.SR at `0xFFF38010`. The configured period is 3,600,000 ticks.
The GPIO watchdog routines in this image are absent from the active list.
The E82 target services the enabled core watchdog and SWT_A. No external
watchdog sequence was identified. A board-level supervisor may still exist.

## Images and address spaces

* Load all of `Kernel-E82.bin` at `0x40020000` and enter there in VLE.
  This is inside the RAM buffer initialized by the stock loader. Acceptance
  of this download and entry point is a bench assumption. The 200-byte
  VLE bridge switches the lower 256 KiB SRAM page to Book E and continues
  at `0x400200C8`. The kernel uses scratch RAM at `0x40002000–0x4001FFFF`.
* The MPC5676R reference manual (Rev. 5, table 24-1) gives contiguous
  array offsets. The inspected E82 TLB table at `0x2191C` and the split
  MPC5676R programmer layout use the upper window shown below. The kernel
  replaces the flash mappings from SRAM to expose contiguous file offsets.
* `Bootloader-E82.bin` is a custom Book E bootloader at `0x20000`, the
  first internal boot candidate (table 6-5). This replaces the stock
  bootloader. Application headers must use mapped execution addresses.
  The bootloader accepts Book E applications only.
* **Do not use `Bootloader-E82-Full.bin` to restore factory firmware.**
  It contains only the custom bootloader and embedded kernel, padded with
  `0xFF` to 6 MiB. Programming the full image erases the application and
  calibration.

| File and kernel range | E82 flash window | Erase block IDs |
|---|---|---|
| `0x000000–0x03FFFF` | `0x000000–0x03FFFF` | 0–9 |
| `0x040000–0x0FFFFF` | `0x840000–0x8FFFFF` | 10–13 |
| `0x100000–0x5FFFFF` | `0x900000–0xDFFFFF` | 14–23 |

The high blocks pair both controllers. The two shadow regions are separate
from the image and mapped read-only.

## Validation

After an all-board build, run `bash tests/diagnostics.sh` and
`python3 tests/c90.py` with Unicorn 2.1. The emulator starts after the
bridge, checks its bytes and models the MMU registers and peripheral responses.

1. On an isolated bench, confirm the entry handoff and stable replies on
   CAN IDs `0x7E0` and `0x7E8`. Check for resets during idle and sustained reads.
2. Get the 24-block inventory. Read the complete 6 MiB twice and compare
   with a known-good image, particularly both sides of offsets `0x40000`
   and `0x100000`. Investigate any discrepancy before considering writes.
3. Verify recovery and shadow backups independently. Use a spare unit for
   initial erase, program, readback, power cycle and startup checks.
