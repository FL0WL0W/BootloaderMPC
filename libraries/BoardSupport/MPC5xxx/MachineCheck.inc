# MPC5566 e200z6 uses critical save/restore for IVOR1. The e200z7
# has a separate machine-check save/restore pair.
#if defined(MPC5566)
#define MACHINE_CHECK_PC 58  /* CSRR0 */
#define RETURN_FROM_MACHINE_CHECK rfci
#elif defined(MPC5674F) || defined(MPC5676R) || defined(MPC5777C)
#define MACHINE_CHECK_PC 570 /* MCSRR0 */
#define RETURN_FROM_MACHINE_CHECK rfmci
#else
#error Unsupported machine-check return convention
#endif
