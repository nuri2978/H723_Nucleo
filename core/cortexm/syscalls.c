/**
 * @file    syscalls.c
 * @brief   newlib sistem çağrısı karşılıkları. Dosya sistemi yok; stdout UART'a gider.
 */
#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <reent.h>

#include "FreeRTOS.h"
#include "task.h"

#include "sys/clock.h"
#include "sys/log.h"

/** @brief stdout/stderr yazımlarını UART loguna yönlendirir. */
int _write(int fd, const char *buf, int len)
{
    if (fd == 1 || fd == 2) {
        log_write_raw(buf, (unsigned)len);
        return len;
    }
    errno = EBADF;
    return -1;
}

/** @brief Okuma desteklenmez. */
int _read(int fd, char *buf, int len)
{
    (void)fd; (void)buf; (void)len;
    errno = EBADF;
    return -1;
}

/** @brief Kapatma desteklenmez. */
int _close(int fd)
{
    (void)fd;
    return -1;
}

/** @brief Konumlandırma desteklenmez. */
int _lseek(int fd, int off, int whence)
{
    (void)fd; (void)off; (void)whence;
    return -1;
}

/** @brief Tüm tanımlayıcılar karakter aygıtı kabul edilir. */
int _fstat(int fd, struct stat *st)
{
    (void)fd;
    st->st_mode = S_IFCHR;
    return 0;
}

/** @brief Tüm tanımlayıcılar terminal kabul edilir. */
int _isatty(int fd)
{
    (void)fd;
    return 1;
}

/** @brief Süreç kimliği (tek süreç). */
int _getpid(void)
{
    return 1;
}

/** @brief Sinyal gönderme desteklenmez (abort() bunu çağırır). */
int _kill(int pid, int sig)
{
    (void)pid; (void)sig;
    errno = EINVAL;
    return -1;
}

/* Linker script: newlib heap sınırları (._user_heap bölümü, AXI SRAM) */
extern char end[];
extern char _heap_limit[];

/**
 * @brief malloc'un heap'i büyütmesi. Linker'da ayrılan bölgenin dışına çıkmaz;
 *        nosys sürümünün aksine sınır kontrollüdür.
 */
void *_sbrk(ptrdiff_t incr)
{
    static char *brk = end;
    char *prev = brk;

    if (incr < 0 || brk + incr > _heap_limit) {
        errno = ENOMEM;
        return (void *)-1;
    }
    brk += incr;
    return prev;
}

/**
 * @brief newlib malloc kilidi: zamanlayıcıyı askıya alır (task'lar arası güvenlik).
 *        İç içe çağrılabilir (malloc içinden malloc); FreeRTOS askıya almayı sayar.
 *
 * Not: Koşul "zamanlayıcı başlatıldı mı" olmalıdır. "Çalışıyor mu" denetimi,
 * askıya aldıktan sonra unlock'ta hiç sağlanmaz ve zamanlayıcı askıda kalır
 * (kartta script çalıştırınca queue.c assert'i bu yüzden oluşuyordu).
 */
void __malloc_lock(struct _reent *r)
{
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        vTaskSuspendAll();
    }
}

/** @brief newlib malloc kilidini bırakır (__malloc_lock ile birebir eşleşir). */
void __malloc_unlock(struct _reent *r)
{
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        (void)xTaskResumeAll();
    }
}

/** @brief time() için: RTC'den saniye (geçersizse 0). */
int _gettimeofday(struct timeval *tv, void *tz)
{
    (void)tz;
    if (tv != NULL) {
        tv->tv_sec  = (time_t)clock_now();
        tv->tv_usec = 0;
    }
    return 0;
}

/** @brief Dosya açma desteklenmez (dosya sistemi yok; Lua dosya fonksiyonları kapalı). */
int _open(const char *path, int flags, int mode)
{
    (void)path; (void)flags; (void)mode;
    errno = ENOSYS;
    return -1;
}

/** @brief Süreç süreleri desteklenmez. */
clock_t _times(struct tms *buf)
{
    (void)buf;
    errno = ENOSYS;
    return (clock_t)-1;
}

/* ======================================================================== */
/*  Boyut: kullanılmayan büyük libc/libgcc parçalarının yerine                */
/* ======================================================================== */

/**
 * @brief Kısa strerror: Lua'nın dosya/süreç hata yollarında (bizde yok) çağrılır;
 *        newlib'in 2,8 KB'lık mesaj tablosunu bağlamaz.
 */
char *strerror(int errnum)
{
    (void)errnum;
    return (char *)"hata";
}

/**
 * @brief C++ istisna çözücü kişilik rutinleri. newlib setjmp'ın unwind tablosu
 *        bunlara başvurur; C kodunda istisna olmadığı için hiç çağrılmazlar
 *        (libgcc'nin ~3,5 KB'lık unwind kodu bağlanmaz).
 */
void __aeabi_unwind_cpp_pr0(void)
{
}

/** @brief Bkz. __aeabi_unwind_cpp_pr0. */
void __aeabi_unwind_cpp_pr1(void)
{
}

/** @brief Bkz. __aeabi_unwind_cpp_pr0. */
void __aeabi_unwind_cpp_pr2(void)
{
}
