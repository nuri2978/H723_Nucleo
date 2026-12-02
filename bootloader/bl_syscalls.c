/**
 * @file    bl_syscalls.c
 * @brief   Bootloader için newlib sistem çağrısı karşılıkları (dosya sistemi yok).
 */
#include <errno.h>
#include <sys/stat.h>

/** @brief Yazma desteklenmez (çıktı bl_puts ile yapılır). */
int _write(int fd, const char *buf, int len) { (void)fd; (void)buf; errno = ENOSYS; return len; }
/** @brief Okuma desteklenmez. */
int _read(int fd, char *buf, int len) { (void)fd; (void)buf; (void)len; errno = ENOSYS; return -1; }
/** @brief Kapatma desteklenmez. */
int _close(int fd) { (void)fd; return -1; }
/** @brief Konumlandırma desteklenmez. */
int _lseek(int fd, int off, int whence) { (void)fd; (void)off; (void)whence; return -1; }
/** @brief Karakter aygıtı. */
int _fstat(int fd, struct stat *st) { (void)fd; st->st_mode = S_IFCHR; return 0; }
/** @brief Terminal. */
int _isatty(int fd) { (void)fd; return 1; }
