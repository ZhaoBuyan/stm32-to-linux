/* Newlib-nano platform layer. There is no file system or standard I/O on this
 * target: application I/O uses the three board UARTs explicitly. */
#include "FreeRTOS.h"
#include "task.h"
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <reent.h>

extern unsigned char __heap_begin__,__heap_end__;
static uintptr_t brk;
void *_sbrk(ptrdiff_t amount) {
    uintptr_t start=(uintptr_t)&__heap_begin__,end=(uintptr_t)&__heap_end__;
    if (!brk) brk=start;
    uintptr_t prev=brk;
    if ((amount>=0 && (uintptr_t)amount>end-prev) ||
        (amount<0 && (uintptr_t)(-(amount+1))+1u>prev-start)) {
        errno=ENOMEM;
        return (void *)-1;
    }
    brk+=(uintptr_t)amount;
    return (void *)prev;
}

/* Only tasks use libc. The scheduler lock is recursive and leaves IRQs enabled. */
void __malloc_lock(struct _reent *r) {
    (void)r;
    if (xTaskGetSchedulerState()!=taskSCHEDULER_NOT_STARTED) vTaskSuspendAll();
}
void __malloc_unlock(struct _reent *r) {
    (void)r;
    if (xTaskGetSchedulerState()!=taskSCHEDULER_NOT_STARTED) (void)xTaskResumeAll();
}
int _close(int fd) {
    (void)fd;
    errno=EBADF;
    return -1;
}
ssize_t _read(int fd,void *buf,size_t n) {
    (void)fd;(void)buf;(void)n;
    errno=EBADF;
    return -1;
}
ssize_t _write(int fd,const void *buf,size_t n) {
    (void)fd;(void)buf;(void)n;
    errno=EBADF;
    return -1;
}
off_t _lseek(int fd,off_t offset,int whence) {
    (void)fd;(void)offset;(void)whence;
    errno=EBADF;
    return (off_t)-1;
}
