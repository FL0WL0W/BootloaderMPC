Put MCU flash driver implementations in one subdirectory per MCU. For
example, `MPC5566/CMakeLists.txt` defines a `FlashDriver_MPC5566` library
that implements `IFlashDriver`. Each driver supplies the flash block layout.

`CanWrite` checks the range and alignment of a program request. By default,
`CheckErase` applies that check to the whole block at the requested index.
Drivers with separate erase permissions can override it. `BeginInventory`
lets a driver end its erase/rewrite session before hashing starts.

The RAM programming kernel can erase and program the bootloader and
embedded kernel. On MPC5777C the physical block list also contains high
blocks 4 and 5. UDS can erase these blocks but cannot read or rewrite them.
See the [E90 notes](../../docs/e90-test.md).
