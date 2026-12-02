/** @file retval.c  @brief Test: izin listesi dışı pin reddi ve negatif dönüş değeri. */
#include "h723.h"

/** @brief Giriş noktası. */
__attribute__((export_name("run"))) int32_t run(void)
{
    if (pin_claim(PORT_A, 1) != -2) {   /* PA1 = RMII REF_CLK, asla izinli değil */
        return -100;
    }
    log_str("ret");
    return -5;
}
