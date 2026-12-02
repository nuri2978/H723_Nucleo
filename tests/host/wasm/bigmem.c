/** @file bigmem.c  @brief Test: 64 KB'tan büyük statik veri -> 1 sayfa sınırında reddedilmeli. */
#include "h723.h"

static volatile uint8_t g_big[100 * 1024] = { 1 };

/** @brief Giriş noktası. */
__attribute__((export_name("run"))) int32_t run(void)
{
    return g_big[sizeof g_big - 1];
}
