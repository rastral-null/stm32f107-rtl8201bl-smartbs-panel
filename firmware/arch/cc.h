/**
 * arch/cc.h - lwIP compiler/platform abstraction for bare-metal ARM (Cortex-M3).
 *
 * lwIP's arch.h includes this file and then defines its own stdint typedefs, so
 * this file only needs the byte order and the platform assert/diagnostic hooks.
 * We override both hooks to no-ops because this firmware has no printf/libc.
 */

#ifndef __ARCH_CC_H__
#define __ARCH_CC_H__

#include <stdint.h>

/* Cortex-M3 is little-endian */
#define BYTE_ORDER LITTLE_ENDIAN

/* Bare metal: no printf / libc, so silence lwIP's diagnostics. */
#define LWIP_PLATFORM_ASSERT(x) do { } while (0)
#define LWIP_PLATFORM_DIAG(x)   do { } while (0)

#endif /* __ARCH_CC_H__ */
