/**
 * @file    crc32.h
 * @brief   CRC-32 (IEEE 802.3 / zlib) ve CRC-16/XMODEM.
 */
#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

#define CRC32_INIT 0xFFFFFFFFUL

/**
 * @brief CRC-32'yi parça parça günceller.
 *        Başlangıç: crc = CRC32_INIT, bitiş: crc32_final(crc).
 */
uint32_t crc32_update(uint32_t crc, const void *data, size_t len);

/** @brief Son XOR'u uygular. */
uint32_t crc32_final(uint32_t crc);

/** @brief CRC-16/XMODEM (poly 0x1021, init 0) — YMODEM paketleri için. */
uint16_t crc16_xmodem(const uint8_t *data, size_t len);

#endif /* CRC32_H */
