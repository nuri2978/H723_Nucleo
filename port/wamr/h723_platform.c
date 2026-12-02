/**
 * @file    h723_platform.c
 * @brief   WAMR platform katmanı: bellek, log, zaman, mutex, "mmap", cache.
 *
 * Runtime Alloc_With_Pool ile çalışır (128 KB havuz). AOT kodu ve linear
 * memory de os_mmap üzerinden aynı havuzdan alınır (MMU yok).
 */
#include "platform_api_vmcore.h"
#include "platform_api_extension.h"
#include "bh_platform.h"

#include "stm32h7xx.h"

void log_write_raw(const char *s, unsigned len);

/** @brief Platform başlatma (bir şey gerekmiyor). */
int bh_platform_init(void)
{
    return 0;
}

/** @brief Platform kapatma. */
void bh_platform_destroy(void)
{
}

/** @brief Havuz dışı ayırma (havuz modunda kullanılmaz; FreeRTOS heap'ine gider). */
void *os_malloc(unsigned size)
{
    return pvPortMalloc(size);
}

/** @brief Yeniden boyutlandırma desteklenmez. */
void *os_realloc(void *ptr, unsigned size)
{
    (void)ptr;
    (void)size;
    return NULL;
}

/** @brief Havuz dışı serbest bırakma. */
void os_free(void *ptr)
{
    vPortFree(ptr);
}

/** @brief Bellek raporu desteklenmez. */
int os_dumps_proc_mem_info(char *out, unsigned int size)
{
    (void)out;
    (void)size;
    return -1;
}

/** @brief WAMR iç loglarını UART'a yazar. */
int os_vprintf(const char *format, va_list ap)
{
    char buf[128];
    int n = vsnprintf(buf, sizeof buf, format, ap);

    if (n > 0) {
        log_write_raw(buf, (unsigned)(n < (int)sizeof buf ? n : (int)sizeof buf - 1));
    }
    return n;
}

/** @brief printf biçimli log. */
int os_printf(const char *format, ...)
{
    va_list ap;
    int n;

    va_start(ap, format);
    n = os_vprintf(format, ap);
    va_end(ap);
    return n;
}

/** @brief Açılıştan beri mikrosaniye (tick çözünürlüğünde). */
uint64 os_time_get_boot_us(void)
{
    return (uint64)xTaskGetTickCount() * (1000000ULL / configTICK_RATE_HZ);
}

/** @brief Thread CPU süresi (desteklenmez, boot süresi döner). */
uint64 os_time_thread_cputime_us(void)
{
    return os_time_get_boot_us();
}

/** @brief Çalışan task'ın tanıtıcısı. */
korp_tid os_self_thread(void)
{
    return xTaskGetCurrentTaskHandle();
}

/**
 * @brief Native stack'in alt sınırı: interpreter bu değeri stack taşması
 *        kontrolünde kullanır.
 */
uint8 *os_thread_get_stack_boundary(void)
{
    TaskStatus_t st;

    vTaskGetInfo(NULL, &st, pdFALSE, eRunning);
    return (uint8 *)st.pxStackBase;
}

/** @brief JIT yok. */
void os_thread_jit_write_protect_np(bool enabled)
{
    (void)enabled;
}

/** @brief Mutex oluşturur. */
int os_mutex_init(korp_mutex *mutex)
{
    *mutex = xSemaphoreCreateMutex();
    return *mutex != NULL ? BHT_OK : BHT_ERROR;
}

/** @brief Özyinelemeli mutex oluşturur. */
int os_recursive_mutex_init(korp_mutex *mutex)
{
    *mutex = xSemaphoreCreateRecursiveMutex();
    return *mutex != NULL ? BHT_OK : BHT_ERROR;
}

/** @brief Mutex'i siler. */
int os_mutex_destroy(korp_mutex *mutex)
{
    if (*mutex != NULL) {
        vSemaphoreDelete(*mutex);
        *mutex = NULL;
    }
    return BHT_OK;
}

/** @brief Mutex'i kilitler. */
int os_mutex_lock(korp_mutex *mutex)
{
    return xSemaphoreTake(*mutex, portMAX_DELAY) == pdTRUE ? BHT_OK : BHT_ERROR;
}

/** @brief Mutex kilidini açar. */
int os_mutex_unlock(korp_mutex *mutex)
{
    return xSemaphoreGive(*mutex) == pdTRUE ? BHT_OK : BHT_ERROR;
}

/**
 * @brief "mmap": MMU olmadığından WAMR havuzundan sıfırlanmış bellek verir.
 *        AXI SRAM çalıştırılabilir olduğundan AOT kodu da buraya yüklenir.
 */
void *os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file)
{
    void *p;

    (void)hint; (void)prot; (void)flags; (void)file;
    if (size == 0U || size > UINT32_MAX) {
        return NULL;
    }
    p = BH_MALLOC((uint32)size);
    if (p != NULL) {
        memset(p, 0, size);
    }
    return p;
}

/** @brief "munmap": havuza iade. */
void os_munmap(void *addr, size_t size)
{
    (void)size;
    if (addr != NULL) {
        BH_FREE(addr);
    }
}

/** @brief Bellek koruması yok. */
int os_mprotect(void *addr, size_t size, int prot)
{
    (void)addr; (void)size; (void)prot;
    return 0;
}

/** @brief Yeniden eşleme: yeni blok ayırıp kopyalar. */
void *os_mremap(void *old_addr, size_t old_size, size_t new_size)
{
    return os_mremap_slow(old_addr, old_size, new_size);
}

/** @brief Tüm D-cache'i belleğe yazar. */
void os_dcache_flush(void)
{
    SCB_CleanDCache();
}

/** @brief Yeni yazılan AOT kodunun çalışabilmesi için D-cache temizle, I-cache geçersiz kıl. */
void os_icache_flush(void *start, size_t len)
{
    uintptr_t s = (uintptr_t)start & ~(uintptr_t)31U;
    uintptr_t e = ((uintptr_t)start + len + 31U) & ~(uintptr_t)31U;

    SCB_CleanDCache_by_Addr((uint32_t *)s, (int32_t)(e - s));
    SCB_InvalidateICache();
}

/** @brief Ayna adres yok. */
void *os_get_dbus_mirror(void *ibus)
{
    return ibus;
}
