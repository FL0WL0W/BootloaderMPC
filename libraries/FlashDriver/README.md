Put MCU flash driver implementations in one subdirectory per MCU. For
example, `MPC5566/CMakeLists.txt` defines a `FlashDriver_MPC5566` library
that implements `IFlashDriver`. Board-specific flash mappings and
protection policy can be supplied to the driver by the programming kernel.
