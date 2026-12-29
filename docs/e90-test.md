# E90 standalone kernel bench check

Use **Kernel-E90.bin** for the RAM test. Keep the bootloader images off
the ECU during this check. There is no periodic heartbeat or additional
fault traffic. After the ready frame, silence is expected until a request.

## Loader handoff

Load the complete file at **`0x40008008`** and start execution at
**`0x40008008` in VLE mode**. The file already includes the 200-byte
bridge. Disable any tester option that adds a bridge or adjusts the entry.
For a serial BAM download, set the VLE flag and use the full binary length.
The kernel initializes the clocks, pins, M_CAN_0 and shared message RAM.
M_CAN_1 stays in INIT. Verify that the external transceiver is powered and
enabled on the bench. The kernel does not drive a separate enable pin.

| File offset | Address | Entry mode |
|---|---|---|
| `0x0000` | `0x40008008` | VLE, first byte of the supplied file |
| `0x00C8` | `0x400080D0` | Book E, standalone startup after the bridge |

The loader must map lower SRAM (`0x40000000–0x4003FFFF`). The bridge
temporarily aliases this range at `0x50000000` during the mode switch.
The bridge and physical loader handoff still require verification on E90.

## CAN setup

Test both a fresh serial BAM launch and a stock-loader launch. Listen at
**500 kbit/s Classic CAN** when the kernel starts, even if the download
used a different bitrate. Begin capturing before the handoff.

The build assumes a 20 MHz crystal. The bench image's PLL dividers and
its 500 kbit/s timing record (40 time quanta per bit, prescaler 1) both
indicate 20 MHz. The kernel uses the crystal directly for SYSCLK and
divides it by two for the M_CAN host and engine. It sets 20 time quanta
per bit with an 80% sample point.

| Check | Expected value after startup |
|---|---|
| SIU PCR83 / PCR84 | `0x0EC4` / `0x0DC0` |
| SIU IMUX1 low two bits | `1` |
| M_CAN_0 timing at `0xFFE3001C` | `0x06000E03` (NBTP) or `0x00000E33` (early BTP) |
| M_CAN_0 / M_CAN_1 INIT | `0` / `1` |

## Read-only checks

1. Capture CAN from launch. Look for `01 99` on `0x7E8`. Send ISO-TP
   requests on `0x7E0` and collect responses on `0x7E8`.
2. Send UDS `22 F1 A0`. Expect `62 F1 A0 4D 50 4B 01`. Repeat after
   a minute to check that the kernel stays alive.
3. Compare a raw upload with a known-good dump. Main flash starts at
   `0x00800000` and is `0x00800000` bytes long. Check the last 256 bytes
   of block 33 at `0x00EFFF00`, the boundary at `0x00F00000` and the
   end at `0x00FFFFFF`. Compare a second upload using LZ4.
4. Request inventory with `31 01 FF 00`. Allow response pending
   (`7F 31 78`) and collect 38 block records. Compare the SHA-256 values
   for blocks 6–37 against the 32 consecutive 256 KiB chunks of the dump.
   Blocks 0–3 belong to a separate 256 KiB low/mid region.
5. When idle, `11 03` should return `51 03` before resetting.

**Exclude blocks 4 and 5 from erase jobs.** Their inventory hashes use
synthetic `0xFF` data. The contributed protocol accepts their erase IDs
but provides no way to read or restore them. Unreadable bytes elsewhere
also return `0xFF`, so a matching inventory alone cannot prove the hardware
read succeeded.

For any failure, retain the CAN log, transfer mode, load and entry
addresses, first mismatching address and whether the ECU reset.
