/** @file unclaimed.c  @brief Test: sahiplenilmemiş pine yazma -> "pin not claimed". */
#include "h723.h"

/** @brief Giriş noktası. */
__attribute__((export_name("run"))) int32_t run(void)
{
    pin_write(PORT_B, 14, 1);
    return 0;
}
