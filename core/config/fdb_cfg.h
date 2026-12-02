/**
 * @file    fdb_cfg.h
 * @brief   FlashDB ayarları: yalnızca KVDB, FAL modu, 256 bit yazma birimi (H7 ECC).
 */
#ifndef FDB_CFG_H
#define FDB_CFG_H

#define FDB_USING_KVDB
#define FDB_USING_FAL_MODE
#define FDB_WRITE_GRAN          256
#define FDB_KV_NAME_MAX         40

void storage_printf(const char *fmt, ...);
#define FDB_PRINT(...)          storage_printf(__VA_ARGS__)

#endif /* FDB_CFG_H */
