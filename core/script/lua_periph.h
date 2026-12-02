/**
 * @file    lua_periph.h
 * @brief   Çevre birimi (ADC/DAC/PWM/I2C/SPI/UART) Lua bağlamaları.
 */
#ifndef LUA_PERIPH_H
#define LUA_PERIPH_H

#include "lua.h"

/** @brief Global fonksiyonları ve i2c/spi/uart sınıflarını kaydeder. */
void lua_periph_register(lua_State *L);

#endif /* LUA_PERIPH_H */
