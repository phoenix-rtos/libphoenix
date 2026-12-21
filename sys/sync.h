/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * Futex based mutexes and condition variables (internal)
 *
 * Copyright 2026 Phoenix Systems
 * Author: Adam Greloch
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef _LIBPHOENIX_SYS_SYNC_H_
#define _LIBPHOENIX_SYS_SYNC_H_

#include <sys/types.h>


/* All return 0 or a negative errno */


int __mutexInit(pthread_mutex_t *m, const struct lockAttr *attr);


/* timeout == 0 waits forever */
int __mutexLock(pthread_mutex_t *m, time_t timeout, int clock);


int __mutexTry(pthread_mutex_t *m);


int __mutexUnlock(pthread_mutex_t *m);


int __mutexDestroy(pthread_mutex_t *m);


int __mutexConsistent(pthread_mutex_t *m);


/* m == NULL waits without a mutex, for a single waiter only */
int __condWait(pthread_cond_t *c, pthread_mutex_t *m, time_t timeout, int clock);


int __condSignal(pthread_cond_t *c);


int __condBroadcast(pthread_cond_t *c);


/* Mutex without priority inheritance, for internal locks where inversion doesn't matter */
int __mutexCreatePlain(handle_t *h);


/* Cond of a handle from condCreate(), NULL if invalid */
pthread_cond_t *__handleCond(handle_t h);


#endif
