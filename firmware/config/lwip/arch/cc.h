/**
 * @file    cc.h
 * @brief   lwIP derleyici/platform tanımları (arm-none-eabi-gcc, newlib).
 */
#ifndef LWIP_ARCH_CC_H
#define LWIP_ARCH_CC_H

#include <stdint.h>
#include <stdlib.h>

#define LWIP_ERRNO_STDINCLUDE   1
#define LWIP_TIMEVAL_PRIVATE    0
#define BYTE_ORDER              LITTLE_ENDIAN

uint32_t rng_u32(void);
void     log_printf(const char *fmt, ...);
void     app_assert_failed(const char *file, int line);

#define LWIP_RAND()                 rng_u32()
#define LWIP_PLATFORM_DIAG(x)       do { log_printf x; } while (0)
#define LWIP_PLATFORM_ASSERT(x)     app_assert_failed(x, __LINE__)

#endif /* LWIP_ARCH_CC_H */
