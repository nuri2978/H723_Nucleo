/**
 * @file    storage.h
 * @brief   Kalıcı anahtar/değer deposu (FlashDB KVDB, dahili flash sektör 5-7).
 *
 * Anahtarlar dosya yolu gibi adlandırılır: "cfg/net.json", "scripts/3.bin".
 * Okumalar çağıran task'ta (mutex altında) yapılır; tüm yazma/silme işlemleri
 * tek "Storage" task'ında sıraya alınır ve çağıran sonuç gelene kadar bekler.
 */
#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include <stddef.h>

#define STORAGE_OK          0
#define STORAGE_NOT_FOUND  (-1)
#define STORAGE_FULL       (-2)
#define STORAGE_ERROR      (-3)

/**
 * @brief Anahtar gezinme callback'i.
 * @return Gezinmeye devam etmek için true
 */
typedef bool (*storage_iter_fn)(const char *key, size_t len, void *ctx);

/** @brief Veritabanını açar (gerekirse biçimlendirir). Zamanlayıcıdan önce çağrılabilir. */
bool storage_init(void);

/** @brief Yazma kuyruğunu işleyen Storage task'ını başlatır. */
void storage_start_task(void);

/**
 * @brief Değeri okur.
 * @return Değerin gerçek uzunluğu (cap'ten büyükse yalnızca cap bayt kopyalanır)
 *         veya STORAGE_NOT_FOUND
 */
int storage_read(const char *key, void *buf, size_t cap);

/**
 * @brief Değerin bir parçasını okur (büyük değerleri küçük buffer'la akıtmak için).
 * @return Kopyalanan bayt sayısı (değer sonunda 0) veya STORAGE_NOT_FOUND
 */
int storage_read_part(const char *key, size_t offset, void *buf, size_t len);

/** @brief Değerin uzunluğu, yoksa STORAGE_NOT_FOUND. */
int storage_size(const char *key);

/** @brief Değeri yazar (eskisini değiştirir). STORAGE_OK / STORAGE_FULL / STORAGE_ERROR. */
int storage_write(const char *key, const void *data, size_t len);

/** @brief Anahtarı siler. Yoksa da STORAGE_OK döner. */
int storage_delete(const char *key);

/** @brief Öneki eşleşen tüm anahtarlar için fn'i çağırır. */
void storage_foreach(const char *prefix, storage_iter_fn fn, void *ctx);

#endif /* STORAGE_H */
