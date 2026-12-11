/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * sys/coredump - interface of the coredump server to the kernel
 *
 * Copyright 2026 Phoenix Systems
 * Author: Jakub Klimek
 *
 * %LICENSE%
 */

#ifndef _LIBPHOENIX_SYS_COREDUMP_H_
#define _LIBPHOENIX_SYS_COREDUMP_H_

#include <stddef.h>
#include <phoenix/coredump.h>

#ifdef __cplusplus
extern "C" {
#endif


int coredumpWait(coredump_general_t *info);


int coredumpInfo(int type, int id, void *buf, size_t size);


int coredumpMap(const void *addr, size_t len, const void **ptr);


int coredumpDone(void);


#ifdef __cplusplus
}
#endif


#endif
