/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * types.h
 *
 * Copyright 2018, 2019, 2024 Phoenix Systems
 * Author: Jan Sikorski, Marcin Baran, Lukasz Leczkowski
 *
 * This file is part of Phoenix-RTOS.
 *
 * %LICENSE%
 */

#ifndef _SYS_TYPES_H
#define _SYS_TYPES_H

#include <arch.h>
#include <stddef.h>
#include <stdint.h>

#include <phoenix/types.h>
#include <phoenix/threads.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int clock_t;
typedef int clockid_t;

typedef char *caddr_t;

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;

typedef struct pthread_attr_t {
	void *stackaddr;
	int schedpolicy;
	int priority;
	int detachstate;
	int inheritsched;
	size_t stacksize;
	size_t guardsize;
	/* scope is always PTHREAD_SCOPE_SYSTEM */
} pthread_attr_t;

typedef uintptr_t pthread_t;

/* All-zero is an unlocked mutex with the default attributes */
typedef struct {
	uint32_t futex;
	uint32_t count;
	struct lockAttr attr;
} pthread_mutex_t;

typedef struct {
	int locked;
} pthread_spinlock_t;

/* All-zero is a cond without waiters using the default clock */
typedef struct {
	uint32_t seq;
	uint32_t seen;
	uint32_t waiters;
	int clock;
} pthread_cond_t;

typedef struct {
	pthread_mutex_t lock;
	pthread_cond_t readCond;
	pthread_cond_t writeCond;
	size_t readActive;
	size_t writeActive;
	size_t writeWaiting;
} pthread_rwlock_t;

typedef struct {
	int pshared;
} pthread_rwlockattr_t;


typedef struct lockAttr pthread_mutexattr_t;


typedef struct pthread_condattr_t {
	int pshared;
	clockid_t clock_id;
} pthread_condattr_t;

typedef struct __pthread_key_t *pthread_key_t;

typedef uint32_t pthread_once_t;

/* BSD legacy types permitted by POSIX */
typedef uint8_t   u_int8_t;
typedef uint16_t  u_int16_t;
typedef uint32_t  u_int32_t;
typedef uint64_t  u_int64_t;
typedef int register_t;

#ifdef __cplusplus
}
#endif

#endif
