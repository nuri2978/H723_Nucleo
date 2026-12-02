/**
 * @file    syscalls.c
 * @brief   newlib sistem çağrısı karşılıkları. Dosya sistemi yok; stdout UART'a gider.
 */
#include <errno.h>
#include <sys/stat.h>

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
