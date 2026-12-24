#pragma once
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
#include <sys/socket.h> /* definisce struct iovec */
ssize_t readv(int, const struct iovec*, int);
ssize_t writev(int, const struct iovec*, int);
#ifdef __cplusplus
}
#endif
