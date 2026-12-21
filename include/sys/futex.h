/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * sys/futex.h
 *
 * Copyright 2026 Phoenix Systems
 * Author: Adam Greloch
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef _LIBPHOENIX_SYS_FUTEX_H_
#define _LIBPHOENIX_SYS_FUTEX_H_

#include <stdint.h>
#include <sys/types.h>
#include <phoenix/futex.h>
#include <phoenix/threads.h>


#ifdef __cplusplus
extern "C" {
#endif


/* Sleeps while *uaddr == val, timeout == 0 waits forever */
int phFutexWait(uint32_t *uaddr, uint32_t val, time_t timeout, int clock);


/* Returns the number of threads woken */
int phFutexWake(uint32_t *uaddr, int n);


/*
 * Contended path of a lock futex, see <phoenix/futex.h> for the word layout.
 * attr holds a struct lockAttr, of which the type is ignored.
 */
int phFutexLock(uint32_t *uaddr, uint32_t attr, time_t timeout, int clock);


int phFutexUnlock(uint32_t *uaddr);


int phFutexCtl(uint32_t *uaddr, int op);


#ifdef __cplusplus
}
#endif


#endif
