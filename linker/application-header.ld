/* Include in SECTIONS before application code. The FLASH region starts at
   0x10000 and the application defines its startup entry as _start. */
.application_header ORIGIN(FLASH) :
{
    LONG(0x5a5a0000)
    LONG(_start)
} > FLASH
ASSERT(ORIGIN(FLASH) == 0x10000, "Application must start at 0x10000")
ASSERT(_start >= ORIGIN(FLASH) + 8, "Application entry overlaps header")
