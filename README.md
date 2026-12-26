# MPC bootloader

Freestanding C++20 flash bootloader for the MPC5566, MPC5674F and MPC56x.
The first build downloads and compiles the pinned
[FL0WL0W LLVM fork](https://github.com/FL0WL0W/llvm-project) in `build/_deps`.
Install CMake 3.25 or newer, Git, GNU Make, Python 3, and a native C/C++
compiler suitable for LLVM. The host tools are shared by all board builds;
the first compilation of LLVM can take considerable time and disk space.

```sh
cmake -S . -B build -G "Unix Makefiles" -DMPC_BOARD=ALL
cmake --build build --parallel
```

The default `ALL` selection builds every board in a separate subdirectory,
for example `build/boards/E38`. To build only one board, select its name
with `-DMPC_BOARD=E78` or build the `E78` target from an all-board configuration.
CMake derives the MCU from the board selection. The LLVM build defaults to
8 parallel jobs; change `E200_LLVM_BUILD_JOBS` to suit the host machine.
All boards use full link-time optimization for the C++ code in each firmware
image, including the bootloader, standalone stub, board support and kernel.

In VS Code, install the CMake Tools extension and run **CMake: Build** (`F7`).
The workspace settings select Unix Makefiles and all boards. No existing
cross-compiler installation is needed.

| `MPC_BOARD` | MCU | CPU |
|---|---|---|
| `ALL` (default) | All supported MCUs | All supported CPUs |
| `E78` | MPC5566 | e200z6 |
| `E39A` | MPC5566 | e200z6 |
| `E38` | MPC56x | rcpu |
| `E67` | MPC56x | rcpu |
| `E92` | MPC5674F | e200z7 |
| `GPEC2A` | MPC5674F | e200z7 |

Each board build copies its final binaries into `Release/` at the repository
root. An all-board build produces 18 files. Building one board updates only
its three files.

| File | Contents |
|---|---|
| `Bootloader-<target>.bin` | Compact bootloader |
| `Bootloader-<target>-Full.bin` | Full flash image with unused space filled with `0xFF` |
| `Kernel-<target>.bin` | Standalone programming kernel |

### Standalone programming kernel

Download `<board>-standalone-kernel.bin` to RAM and start execution at the
same address. These match ECU-Flasher-GUI's kernel slots.

| Board | Load and entry address |
|---|---|
| E38, E67 | `0x00240000` |
| E39A (E39 in the GUI) | `0x40008000` |
| E78 | `0x40014000` |
| E92, GPEC2A | `0x40010000` |

The downloader must already provide writable, executable RAM at that address.
On E38/E67 this requires external RAM access before the first stub instruction.

With an ST-Link V2 running bdmtoy-stlink and PySerial installed, load the
matching release image over BDM. Substitute the adapter's serial port.

```sh
python3 tools/load-kernel.py E67 --port /dev/ttyACM0 --chunk-size 32
```

The loader checks IMMR, periodically re-enters BDM to stay ahead of the
watchdog, restores the external RAM map, verifies each chunk and starts the
kernel. It then switches the adapter pins to floating inputs without
resetting the ECU. Use WiCAN for the CAN transfer.

If a bank reads as all zeros after a failed erase, stop flashing. On the
bench E67, disconnecting ECU power and ST-Link USB for 30 seconds restored
normal reads. Power the ECU first, reconnect the adapter and verify the
image before retrying.

The stub copies the same board support image as the bootloader to
`0x003f8080` on E38/E67 or `0x40000080` on MPC5xxx. It clears the retained
contract, initializes the board, services the watchdogs and enters the kernel.
Both launchers pass reference and system clock frequencies in PowerPC registers
r3 and r4. Kernel startup preserves these until the C++ entry point.

The build measures the stub including board support, aligns its end to 16 bytes
and generates `KernelLayout.ld` for the kernel and bootloader. The standalone
binary contains the stub followed immediately by `<board>-program-kernel.bin`.
The bootloader copies just that kernel to the linked entry after the stub.
Use the matching `<board>-program-kernel.elf` for kernel symbols.
Rebuild both images together when board support changes.

### Bootloader images

Each build produces a compact `<board>-bootloader.bin` with the kernel
payload immediately after the bootloader. Flash it at the default RCHW address
`0x00004000` on E78, E39A, E92 and GPEC2A (the MPC5xxx group in this project).
E38 and E67 install at address zero.

| Board | Erase blocks occupied |
|---|---|
| E78 and E39A | One 48 KiB block starting at `0x00004000` |
| E92 and GPEC2A | Two 16 KiB blocks starting at `0x00004000` and `0x00008000` |
| E38 and E67 | First eight 8 KiB sectors starting at `0x00000000` |

The MPC5xxx placements leave the RCHW at address zero available for recovery.
BAM skips `0x00040000` during its internal RCHW search. For normal boot,
leave all candidates ahead of the chosen bootloader slot erased unless
installing a recovery stub.

Each build also produces `<board>-Bootloader-Full.bin`, a raw image based
at address zero. It is 3 MiB for E78 and E39A, 4 MiB for E92 and GPEC2A,
and 2 MiB for E38 and E67. The
full image contains the compact binary at the selected
RCHW address and fills every other byte with `0xff`. Use the compact
binary for a targeted install that preserves other flash regions.

On MPC5xxx boards, to install at another BAM RCHW candidate, patch the reset vector in the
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
- Each `libraries/BoardSupport/<board>/CMakeLists.txt` selects the driver, MCU
  and CPU with `mpc_board`. Each `mpc_board_image` call selects a linker script
  and optional startup assembly, extra link options and link dependencies for
  one image. Startup and linker paths are relative to the board folder. Each
  script includes `Memory.ld` from its own directory. The bootloader's `ORIGIN`
  controls both the link address and binary placement. A custom driver keeps
  the selected board's layout.
- `libraries/BoardSupport/MPC5xxx` holds the shared startup assembly, linker
  scripts and hardware helpers for E78, E39A, E92 and GPEC2A.
  `libraries/BoardSupport/MPC56x` provides the equivalent files for E38 and
  E67. Each board selects its SIU configuration in its own CMake file.
- `libraries/IBoardSupport`, `libraries/IFlashDriver`, and `libraries/ICANDriver`
  provide the contracts as CMake interface libraries.
- `libraries/CANDriver/FlexCAN` provides the polled CAN driver for MPC5xxx MCUs.
- `libraries/CANDriver/TouCAN` provides the polled standard-frame CAN driver
  for MPC56x.
- `libraries/FlashDriver` holds implementations by MCU. The top-level
  build selects a library such as `FlashDriver_MPC5566` for the kernel
  when its implementation is present.

On MPC5xxx boards, at reset the flash bootloader copies the embedded board-support image to
`0x40000080`, immediately after the retained contract, and initializes it
through its shared `IBoardSupport` instance. The bootloader reserves the linked image's exact
size, with a 2 KiB link-time limit.
On MPC5xxx boards, in programming mode the bootloader checks the kernel payload length and
CRC-32, copies it to the linked kernel entry, synchronizes the caches, and branches to
the SRAM entry. The kernel initializes its own stack and workspace,
then uses the same RAM-resident `IBoardSupport` instance for watchdog service and timing.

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

CMake selects the program kernel implementation and drivers by MCU.
`MPC5xxx.cpp` defines the SRAM size, TLB entry count, and shadow regions
for MPC5566 and MPC5674F. `MPC56x.cpp` handles E38 and E67.

MPC5xxx flash reads and hashes retry a faulting word with ECSM reporting
enabled. A matching noncorrectable flash event supplies the corresponding
32-bit half of the captured bus data. If recovery fails, the kernel returns
four `0xFF` bytes. Flash programming checks require a successful direct read.
The kernel uses ISO-TP at 500 kbit/s on
request ID `0x7E0` and response ID `0x7E8`.

## Programming services

The kernel sends `99` when ready. A tester can send ReadDataByIdentifier
`22 F1 A0` at any time to check for a running kernel. The response
`62 F1 A0 4D 50 4B 01` contains the `MPK` signature and protocol version 1.
The request does not change the programming session or flash contents.

The kernel supports UDS ReadMemoryByAddress
(`23`), RequestDownload (`34`), RequestUpload (`35`), TransferData (`36`),
TransferExit (`37`), and the existing zero-seed response to `27 01`.
Transfers support raw data and independent LZ4 blocks. The kernel starts
hashing flash in 256-byte slices as soon as it hands `0x99` to the CAN
controller, even if no other node has acknowledged it yet. Background hashing
pauses while ISO-TP messages or flash operations are pending.
When another block finishes rewriting, the kernel resumes the current hash
before starting the next queued block. Routine `FF00`
streams the block layout and SHA-256 hashes. Routine `FF01` queues block
erases and reports queued, running, and terminal status. On every board, `10 02` starts a fresh session inside the running kernel.
`11 03` exits programming mode with a software reset after the `51 03`
response is transmitted. On MPC56x the reset is triggered by allowing the
watchdogs to expire. The kernel rejects either request while a flash
operation is queued or running.

On each entry the kernel saves the programming reason locally and clears
the entire retained boot contract, including the retry history and any
programming request. The next reset can boot a valid application. A board
can override `BootRecovery()` to force programming mode with the
`BoardRecovery` reason, for example while an external recovery pin is
asserted. The current boards use the default implementation, which
returns false.

The RAM programming kernel can erase and program all mapped flash blocks,
including the bootloader and embedded kernel. Verify the replacement image
before resetting, since an interrupted bootloader update may require external
recovery. C90 flash writes use eight-byte alignment and require a confirmed erase
for changed ECC units. MPC56x external flash writes use four-byte alignment. 
On MPC5xxx boards, RAM downloads start at `0x40002000` and extend through
`0x40007fff` on E39A/E78 or `0x4000ffff` on E92/GPEC2A. E78 places its
zero-initialized buffers and stack at `0x40008000` below the 48 KiB image window.

## Application interface

Reserve the first 128 bytes of internal SRAM at `0x40000000` on MPC5xxx
boards or `0x003f8000` on MPC56x. Include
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

All boards scan for an application RCHW at `0`, `0x4000`, `0x10000`,
`0x1c000`, `0x20000` and `0x30000` in order. The bootloader skips candidates
inside its own image. With the default bootloader placement, include
`linker/application-header.ld` inside `SECTIONS` before application code.
It writes `0x005a0000` at the start of `FLASH` (`0x10000`) followed by the
32-bit startup address (`_start`). The bootloader selects the first valid application.
It branches to the application's startup entry with
interrupts disabled and with the bootloader's exception overrides removed.
The application startup takes over watchdog service, runtime and exception setup.
A VLE application header selects the unsupported-application programming
reason. On MPC56x, hardware reset vectors start the bootloader, which interprets the application RCHW in software.

On MPC5xxx boards the bootloader leaves the platform SWT disabled and does not
access its registers. MPC56x uses its internal software watchdog.

Set `MPC_BOARD_SUPPORT_SOURCE` to a source that publishes a statically initialized
`IBoardSupport` instance in the RAM image. For example, inside `namespace mpc`:

```cpp
constinit MyBoard board;
constinit const BoardSupportHeader __board_support{.instance = &board};
```

The bootloader and kernel check the header signature and size before using the
instance. Bump `BoardSupportSignature` if the virtual interface layout changes.
Build both images with the same C++ ABI.

`Initialize()` establishes the clock
and returns the two frequencies in Hz by reference. `ServiceWatchdogs()`
services the active core and board watchdogs throughout boot.
`Now() const` returns the low 32 bits of the free-running time base. `TimerHz() const`
reports its frequency after initialization (1 MHz for E38/E67, the configured
system clock on MPC5xxx, or zero if unknown). The kernel samples this frequency
once and uses unsigned tick differences to handle counter wraparound.
`ConfigureApplicationWatchdog()` receives the selected application's 16-bit RCHW just
before handoff so the board can select its watchdog and timeout policy.

E78, E92 and GPEC2A use an 8 MHz reference. E39A uses 16 MHz and
initializes the core to 128 MHz. E78 initializes the core to
128 MHz. E92 and GPEC2A initialize the core to 256 MHz with a 128 MHz
platform clock. The bootloader reports a clock initialization
failure if the PLL does not lock and stays in programming mode. The BAM
fallback reports unknown clock frequencies.

E78 services the companion watchdog on DSPI-D PCS0 using its alternating
watchdog word. E92 uses the same DSPI module and its two-message sequence.
GPEC2A leaves DSPI-D untouched. E39A probes its companion watchdog on
DSPI-A PCS1 and sends the two parity-encoded watchdog words at 500 kHz. The core watchdog is configured at application
handoff according to the application's WTE bit. With WTE set, both clock
profiles use a time-base event interval of about 262 ms. The reset delay
depends on the phase of the time base and the number of watchdog events.

Validate the retained SRAM and flash probe behavior on target hardware.
A board that signals brownout solely through the external reset pin must
use a board-specific power-good indication if it needs to distinguish
that reset from an ordinary powered pin reset.


## MPC56x (E38 and E67)

These targets use the RCPU instruction set, TouCAN A at 500 kbit/s, external
AM29BDD160G flash (46 sectors), and QSPI watchdog service. The board support
uses the 4 MHz reference, 40 MHz system clock and 1 MHz time base from the
existing MPC56x kernel and ROM configuration. Both boards share the clock,
QSPI and watchdog startup sequence. Each board supplies its QSPI pin and
chip-select settings. Its CMake file defines `MPC_FLASH_WRITE_MASK` for
both GPIO direction and flash writes (C4 on E38, C4 and C5 on E67).

Before each erase or program request, the driver checks the device ID and
protection of every affected sector. It temporarily clears dynamic protection
bits (DYBs) as needed, then restores and verifies them on success or failure
before releasing the write-enable pins.

An ordinary sector erase automatically clears persistent protection if
the target has a persistent protection bit (PPB) set and the global lock
is open. **All PPBs on the chip stay clear after programming and reset**,
including those for sectors outside the request. The driver erases data
only in the target sector. It leaves PPBs untouched on unprotected erases and refuses direct
programming of a persistently protected sector. A locked PPB map prevents
erasing a protected sector.

The [Am29BDD160G datasheet](https://datasheet.octopart.com/AM29BDD160GB64CKE-AMD-datasheet-182222654.pdf#page=44)
specifies a minimum endurance of 100 PPB cycles. The driver preprograms
and verifies every PPB before a single bulk clear, then verifies all 46
sectors before issuing the data erase. An interruption during preprogramming
can leave additional sectors protected.

The driver rejects an erase if only the opposite bank shows activity.
Any flash failure, including a failed protection check or restore, blocks
queued writes until the kernel restarts.

E38 and E67 can queue 17 writes during erase, enough for a 64 KiB sector
with WiCAN's 4,000-byte transfers. TouCAN checks the receive flags before
scanning mailboxes. Once a word verifies, the flash driver starts the next
changed word in the same pass so programming overlaps CAN and watchdog
service. Flash commands continue in hardware while the kernel gives
priority to incoming ISO-TP frames.

| Address range | Use |
|---|---|
| `0x00000000`–`0x0000ffff` | Bootloader and kernel payload (writable) |
| `0x00010000`–`0x001fffff` | Application flash |
| `0x00240000`–`0x0025ffff` | External RAM, programming kernel |
| `0x003f8000`–`0x003f807f` | Retained boot contract, same ABI |
| `0x003f8080`–`0x003f887f` | Shared board support (maximum 2 KiB) |
| `0x003fa000`–`0x003fdfff` | Kernel RAM download scratch |
| `0x003fe000`–`0x003fe0ff` | Kernel hardware-relocated exception table |
| `0x003ff000`–`0x003fffff` | Programming kernel stack (4 KiB of CALRAM) |

The bootloader installs at zero and has reset branches at `0x8` (compact
reset mapping) and `0x100` (ordinary reset mapping). It uses ordinary low
exception addresses during boot. Startup configures the external chip selects
and preserves CALRAM's boot contract before entering common boot policy.
Use the shared application header described above and include
`linker/boot-contract.ld` in the CALRAM region named `SRAM`. The application
can reclaim board support and remaining RAM after taking ownership of watchdogs.

The bootloader branches directly to application startup with interrupts disabled
and ordinary exception mapping active. The application initializes its own
exception table and enables relocation when ready. For CALRAM relocation,
write absolute branch instructions at `0x003fe000 + vectorOffset / 32`, using
eight-byte entries, then configure BBCMCR (SPR 560) with ETRE and OERC=3
(`0x10c0`) and set MSR[IP] (`0x40`). Use `sync` and `isync` around the transition.
The reset/NMI entry must route back to the bootloader. Hard reset restores the
board reset configuration. See section 4.3 of the device reference manual for exception relocation.
The kernel installs its own CALRAM exception table before flash commands so
exception fetches are independent of the external flash array.

The bench E67 cold-booted from the complete installed bootloader. WiCAN
erased, programmed and read back an 8 KiB sector at `0x1fe000` and a
64 KiB sector at `0x10000`. After clearing both test areas, all 46 sector
hashes matched `Bootloader-E67-Full.bin`.

In a separate E67 RAM test, the driver restored a deliberately set DYB at
`0x1fe000` after erase, successful programming and a failed second word.
The test read the bit back before reset. With a PPB set on sector 45,
erasing sector 8 left that PPB set. An ordinary WiCAN flash of sector 45
then passed byte-for-byte readback and left all 46 PPBs clear after reset.

The application header is a new layout for firmware built to use this bootloader.
