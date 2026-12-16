# MPC bootloader

Freestanding C++20 flash bootloader for the MPC5566 and MPC5674F. Build with
the [FL0WL0W LLVM fork](https://github.com/FL0WL0W/llvm-project) used by the
MPC kernels. Point CMake at its built host tools, including `llvm-objcopy`.

```sh
cmake -S . -B build/E78 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/clang-powerpc.cmake \
  -DE200_LLVM_BIN_DIR=/absolute/path/to/e200_llvm-build/bin \
  -DMPC_BOARD=E78
cmake --build build/E78
```

Use a separate build directory for each board. CMake derives the MCU from
the board selection.

| `MPC_BOARD` | MCU | CPU |
|---|---|---|
| `E78` (default) | MPC5566 | e200z6 |
| `E92` | MPC5674F | e200z7 |
| `GPEC2A` | MPC5674F | e200z7 |

Each build produces a compact `<board>-bootloader.bin` with the kernel
payload immediately after the bootloader. Flash it at the default RCHW address
`0x00004000` on every board.

| Board | Erase blocks occupied |
|---|---|
| E78 | One 48 KiB block starting at `0x00004000` |
| E92 and GPEC2A | Two 16 KiB blocks starting at `0x00004000` and `0x00008000` |

These placements leave the RCHW at address zero available for recovery.
BAM skips `0x00040000` during its internal RCHW search. For normal boot,
leave all candidates ahead of the chosen bootloader slot erased unless
installing a recovery stub.

Each build also produces `<board>-Bootloader-Full.bin`, a raw image based
at address zero. It is 3 MiB for E78 and 4 MiB for E92 and GPEC2A. The
full image contains the compact binary at the selected
RCHW address and fills every other byte with `0xff`. Use the compact
binary for a targeted install that preserves other flash regions.

To install at another BAM RCHW candidate, patch the reset vector in the
binary. It is the big-endian word at file offset 4 and must equal the
selected flash address plus 8.

```sh
python3 tools/place-image.py build/E78/E78-bootloader.bin 0x1c000 \
  build/E78/E78-bootloader-1c000.bin
```

Install the resulting binary at `0x1c000`. Startup derives the RCHW address
from the program counter and uses it to locate the rest of the image.
Bootloader instructions execute from flash. SRAM holds its runtime
data, constants, stack, the retained contract, and shared board support.

Under normal internal boot, the BAM starts the first valid RCHW in its
search order. If an earlier candidate contains a valid application
header, the BAM will start that application directly. The bootloader
must have priority when the device should run it on every reset.

## Project layout

- `apps/Bootloader` builds the flash bootloader.
- `apps/ProgramKernel` builds the SRAM programming kernel with ISO-TP and
  UDS services.
- `libraries/IBoardSupport`, `libraries/IFlashDriver`, and `libraries/ICANDriver`
  provide the contracts as CMake interface libraries.
- `libraries/CANDriver/FlexCAN` provides the polled CAN driver for both MCUs.
- `libraries/BoardSupport/Bam` provides the current `BoardSupport_Bam`
  fallback implementation. E78, E92, and GPEC2A each select their own
  implementation from the corresponding board folder.
- `libraries/FlashDriver` holds implementations by MCU. The top-level
  build selects a library such as `FlashDriver_MPC5566` for the kernel
  when its implementation is present.

At reset the flash bootloader copies the embedded board-support image to
`0x40000080`, immediately after the retained contract, and initializes it
through its entry table. The bootloader reserves the linked image's exact
size, with a 2 KiB link-time limit.
In programming mode the bootloader checks the kernel payload length and
CRC-32, copies it to `0x40010000`, synchronizes the caches, and branches to
the SRAM entry. The kernel initializes its own stack and workspace,
then uses the shared board-support table for watchdog service.

## Programming kernel CAN driver

`CANDriver_FlexCAN` uses the oscillator frequency from the boot API and
the common mailbox registers of the MPC5566 and MPC5674F. The caller
configures the board's CAN pins and transceiver before initializing the
controller. Select a module, an exact supported bitrate (125, 250, 500, or
1000 kbit/s), and a standard or extended receive filter. The driver accepts
classical data frames of up to eight bytes.

The driver exposes an eight-mailbox receive FIFO ordered by the controller's
timestamps and a four-mailbox transmit FIFO. Poll within one 16-bit CAN
timer revolution (about 131 ms at 500 kbit/s) to preserve receive order.
Treat an overrun as a lost frame. The transmit FIFO activates only its head,
so CAN-ID arbitration cannot reorder queued frames. `TryTransmit()` reports
queue acceptance. Call `Service()` regularly, including during transmit-only
transfers. ISO-TP in the kernel must enforce block size and separation time.

`KernelSupport_<board>` applies the CAN-A routing and clock from the
existing kernels, selects the MCU flash driver, and supplies the board's
memory windows and ECC holes. The kernel uses ISO-TP at 500 kbit/s on
request ID `0x7E0` and response ID `0x7E8`.

## Programming services

The kernel sends `99` when ready. A tester can send ReadDataByIdentifier
`22 F1 A0` at any time to check for a running kernel. The response
`62 F1 A0 4D 50 4B 01` contains the `MPK` signature and protocol version 1.
The request does not change the programming session or flash contents.

The kernel supports UDS ReadMemoryByAddress
(`23`), RequestDownload (`34`), RequestUpload (`35`), TransferData (`36`),
TransferExit (`37`), and the existing zero-seed response to `27 01`.
Transfers support raw data and independent LZ4 blocks. Routine `FF00`
streams the block layout and SHA-256 hashes. Routine `FF01` queues block
erases and reports queued, running, and terminal status. On every board, `10 02` starts a fresh session inside the running kernel.
`11 03` exits programming mode with a software reset after the `51 03`
response is transmitted. The kernel rejects either request while a flash
operation is queued or running.

On each entry the kernel saves the programming reason locally and clears
the entire retained boot contract, including the retry history and any
programming request. The next reset can boot a valid application. A board
can override `BootRecovery()` to force programming mode with the
`BoardRecovery` reason, for example while an external recovery pin is
asserted. The current boards use the default implementation, which
returns false.

The flash driver protects every erase block overlapping the combined
bootloader image. Flash writes use eight-byte alignment and
require a confirmed erase for changed ECC units. RAM downloads are
restricted to the kernel's initialized scratch region at
`0x40002000`–`0x4000ffff` to protect the reserved boot contract and running code.

## Application interface

Reserve the first 128 bytes of internal SRAM at `0x40000000`. Include
`linker/boot-contract.ld` first inside the application's `SECTIONS` using
a memory region named `SRAM`. Exclude the region from every startup RAM
initialization pass, including ECC initialization. Keep the slot
cache-inhibited when using the provided application helpers.

Include `BootApi.hpp` in the application or kernel and call
`mpc::GetBootApi()` to validate the signature, ABI version, and table size.
The prefix stores the two flash function pointers and then
`referenceClockHz` and `systemClockHz`, immediately following the signature.
The table is refreshed before each application handoff.

```cpp
if (const auto* api = mpc::GetBootApi()) {
    api->publishProgress(counter);
    // When programming is requested, call api->requestProgrammingMode()
    // before triggering reset.
}
```

Publish progress from one execution context and use values that are
comparable across attempts.

The bootloader initializes the versioned signature and ignores retained
contents after power-on or when the reset cause or SRAM probe makes them
unusable. At each application launch it starts fresh progress while
preserving the bootloader-owned failure history. Each observed application
failure is compared to the first counter in its streak. A distance greater
than `MPC_PROGRESS_THRESHOLD` (default 5) starts a new streak at one
failure. `MPC_FAILURE_LIMIT` defaults to 3 matching failures.

The contract exposes the last counted progress value, raw reset status,
and the programming-mode reason. The API clock fields are expressed in
Hz at handoff. The application and programming kernel own their peripheral
clock setup. A clock or payload validation failure leaves the bootloader servicing watchdogs.

## Flash handoff and watchdogs

The application needs a Book E RCHW, with the boot identifier in the
first halfword and a 32-bit flash startup address in the following word.
The bootloader searches the BAM candidate addresses in order, skipping
the header at its detected flash address. It branches to the application's startup entry with
interrupts disabled and with the bootloader's exception overrides removed.
The application startup takes over watchdog service, runtime and exception setup.
A VLE application header selects the unsupported-application programming
reason. The MPC561 uses reset vectors instead of this BAM RCHW format.

The bootloader leaves the platform SWT disabled and does not access its registers.

Set `MPC_BOARD_SUPPORT_SOURCE` to a source that defines
`mpc::BoardSupport()` and returns a statically initialized
`mpc::IBoardSupport` implementation. `Initialize()` establishes the clock
and returns the two frequencies in Hz by reference. `ServiceWatchdogs()`
services the active core and board watchdogs throughout boot.
`ConfigureApplicationWatchdog()` receives the selected application's 16-bit RCHW just
before handoff so the board can select its watchdog and timeout policy.

All three boards use an 8 MHz reference. E78 initializes the core to
128 MHz. E92 and GPEC2A initialize the core to 256 MHz with a 128 MHz
platform clock. The bootloader reports a clock initialization
failure if the PLL does not lock and stays in programming mode. The BAM
fallback reports unknown clock frequencies.

E78 services the companion watchdog on DSPI-D PCS0 using its alternating
watchdog word. E92 uses the same DSPI module and its two-message sequence.
GPEC2A leaves DSPI-D untouched. The core watchdog is configured at application
handoff according to the application's WTE bit. With WTE set, both clock
profiles use a time-base event interval of about 262 ms. The reset delay
depends on the phase of the time base and the number of watchdog events.

Validate the retained SRAM and flash probe behavior on target hardware.
A board that signals brownout solely through the external reset pin must
use a board-specific power-good indication if it needs to distinguish
that reset from an ordinary powered pin reset.
