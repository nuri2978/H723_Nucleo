/**
 * @file    crc32.c
 * @brief   Küçük (16 girişli tablo) CRC-32 ve bit bit CRC-16.
 */
#include "boot/crc32.h"

/** @brief Yansıtılmış poly 0xEDB88320 için 4 bitlik tablo. */
static const uint32_t k_crc_nibble[16] = {
    0x00000000UL, 0x1DB71064UL, 0x3B6E20C8UL, 0x26D930ACUL,
    0x76DC4190UL, 0x6B6B51F4UL, 0x4DB26158UL, 0x5005713CUL,
    0xEDB88320UL, 0xF00F9344UL, 0xD6D6A3E8UL, 0xCB61B38CUL,
    0x9B64C2B0UL, 0x86D3D2D4UL, 0xA00AE278UL, 0xBDBDF21CUL,
};

/** @brief CRC-32 güncelleme (her bayt için iki tablo bakışı). */
uint32_t crc32_update(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = data;

    while (len-- > 0U) {
        crc ^= *p++;
        crc = (crc >> 4) ^ k_crc_nibble[crc & 0x0FU];
        crc = (crc >> 4) ^ k_crc_nibble[crc & 0x0FU];
    }
    return crc;
}

/** @brief Son XOR. */
uint32_t crc32_final(uint32_t crc)
{
    return crc ^ 0xFFFFFFFFUL;
}

/** @brief CRC-16/XMODEM. */
uint16_t crc16_xmodem(const uint8_t *data, size_t len)
{
    uint16_t crc = 0;

    while (len-- > 0U) {
        crc ^= (uint16_t)((uint16_t)*data++ << 8);
        for (int i = 0; i < 8; i++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}
