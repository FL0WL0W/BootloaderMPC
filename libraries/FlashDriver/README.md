Put MCU flash driver implementations in one subdirectory per MCU. For
example, `MPC5566/CMakeLists.txt` defines a `FlashDriver_MPC5566` library
that implements `IFlashDriver`. Each driver supplies the flash block layout.
The RAM programming kernel can erase and program every mapped block,
including those containing the bootloader and embedded kernel.
