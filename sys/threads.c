/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * sys/threads
 *
 * Copyright 2018 Phoenix Systems
 * Author: Jan Sikorski
 *
 * This file is part of Phoenix-RTOS.
 *
 * %LICENSE%
 */

#include <sys/threads.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <arch.h>

#include "sync.h"


__EXPORT_INLINE int beginthread(void (*start)(void *), int priority, void *stack, unsigned int stacksz, void *arg);
__EXPORT_INLINE int threadsinfo(int n, unsigned int flags, threadinfo_t *info);
__EXPORT_INLINE int threadinfo(int tid, unsigned int flags, threadinfo_t *info);
__EXPORT_INLINE int threadcount(void);


extern int sys_gettid(void);


#ifdef __LIBPHOENIX_ARCH_TLS_SUPPORTED

/*
 * WARN: vfork child shares this block with its parent, so callers of vfork()
 * must reset the cache in both branches.
 */
static __thread int gettid_cache = -1;


int gettid(void)
{
	if (gettid_cache < 0) {
		gettid_cache = sys_gettid();
	}

	return gettid_cache;
}


void _gettid_reset(void)
{
	gettid_cache = -1;
}

#else

int gettid(void)
{
	return sys_gettid();
}


void _gettid_reset(void)
{
}

#endif


/*
 * Handles of mutexes and conds index a table of futex objects. Lookups don't lock:
 * chunks are never freed and an object is published by a release store of its kind.
 * The range keeps them apart from kernel resources, now only interrupt handlers.
 */
#define HANDLE_BASE 0x40000000U

/* Each chunk doubles, so a short static array covers many handles */
#define HANDLE_FIRST  32U
#define HANDLE_CHUNKS 10U
#define HANDLE_MAX    (HANDLE_FIRST * ((1U << HANDLE_CHUNKS) - 1U))

#define HANDLE_FREE  0U
#define HANDLE_MUTEX 1U
#define HANDLE_COND  2U


typedef struct {
	union {
		pthread_mutex_t mutex;
		pthread_cond_t cond;
	};
	uint32_t kind;
	uint32_t nextFree;
} handle_obj_t;


static struct {
	handle_obj_t *chunks[HANDLE_CHUNKS];
	pthread_mutex_t lock;
	uint32_t freeList; /* index + 1, 0 if empty */
	uint32_t count;
} handle_common = {
	.lock = { .attr = { .type = PH_LOCK_NORMAL, .protocol = PH_LOCK_PROTO_NOINHERIT, .robust = PH_LOCK_STALLED } },
};


extern int sys_resourceDestroy(handle_t h);


static uint32_t handle_chunk(uint32_t idx, uint32_t *slot)
{
	uint32_t n = idx + HANDLE_FIRST;
	uint32_t k = (uint32_t)(__builtin_clz(HANDLE_FIRST) - __builtin_clz(n));

	*slot = n - (HANDLE_FIRST << k);

	return k;
}


static handle_obj_t *handle_obj(uint32_t idx)
{
	uint32_t slot, k = handle_chunk(idx, &slot);

	return &handle_common.chunks[k][slot];
}


static int handle_index(handle_t h, uint32_t *idx)
{
	*idx = (uint32_t)h - HANDLE_BASE;

	return (((uint32_t)h >= HANDLE_BASE) && (*idx < HANDLE_MAX)) ? 1 : 0;
}


static handle_obj_t *handle_get(handle_t h, uint32_t kind)
{
	handle_obj_t *chunk, *o;
	uint32_t idx, slot, k;

	if (handle_index(h, &idx) == 0) {
		return NULL;
	}

	k = handle_chunk(idx, &slot);
	chunk = __atomic_load_n(&handle_common.chunks[k], __ATOMIC_ACQUIRE);
	if (chunk == NULL) {
		return NULL;
	}

	o = &chunk[slot];
	return (__atomic_load_n(&o->kind, __ATOMIC_ACQUIRE) == kind) ? o : NULL;
}


static int handle_alloc(handle_t *h, handle_obj_t **res)
{
	handle_obj_t *chunk;
	uint32_t idx = 0, slot, k;
	int err = EOK;

	(void)__mutexLock(&handle_common.lock, 0, PH_CLOCK_MONOTONIC);

	if (handle_common.freeList != 0U) {
		idx = handle_common.freeList - 1U;
		handle_common.freeList = handle_obj(idx)->nextFree;
	}
	else if (handle_common.count < HANDLE_MAX) {
		idx = handle_common.count;
		k = handle_chunk(idx, &slot);
		if (slot == 0U) {
			chunk = calloc(HANDLE_FIRST << k, sizeof(handle_obj_t));
			if (chunk == NULL) {
				err = -ENOMEM;
			}
			else {
				__atomic_store_n(&handle_common.chunks[k], chunk, __ATOMIC_RELEASE);
			}
		}
		if (err == EOK) {
			handle_common.count++;
		}
	}
	else {
		err = -ENOMEM;
	}

	(void)__mutexUnlock(&handle_common.lock);

	if (err == EOK) {
		*res = handle_obj(idx);
		*h = (handle_t)(HANDLE_BASE + idx);
	}

	return err;
}


static int handle_free(handle_t h)
{
	handle_obj_t *o;
	uint32_t idx;
	int err = EOK;

	(void)handle_index(h, &idx);

	(void)__mutexLock(&handle_common.lock, 0, PH_CLOCK_MONOTONIC);

	o = handle_get(h, HANDLE_MUTEX);
	if (o != NULL) {
		(void)__mutexDestroy(&o->mutex);
	}
	else {
		o = handle_get(h, HANDLE_COND);
	}

	if (o != NULL) {
		__atomic_store_n(&o->kind, HANDLE_FREE, __ATOMIC_RELAXED);
		o->nextFree = handle_common.freeList;
		handle_common.freeList = idx + 1U;
	}
	else {
		err = -EINVAL;
	}

	(void)__mutexUnlock(&handle_common.lock);

	return err;
}


/* Taken across fork() so the child gets a consistent table, before the malloc() lock */
void _handles_forkPrepare(void)
{
	(void)__mutexLock(&handle_common.lock, 0, PH_CLOCK_MONOTONIC);
}


void _handles_forkParent(void)
{
	(void)__mutexUnlock(&handle_common.lock);
}


void _handles_forkChild(void)
{
	handle_obj_t *o;
	uint32_t idx;

	handle_common.lock.futex = 0;

	for (idx = 0; idx < handle_common.count; idx++) {
		o = handle_obj(idx);
		if (o->kind == HANDLE_MUTEX) {
			o->mutex.futex = 0;
			o->mutex.count = 0;
		}
		else if (o->kind == HANDLE_COND) {
			o->cond.waiters = 0;
		}
		else {
			/* No action required */
		}
	}
}


static pthread_mutex_t *handle_mutex(handle_t h)
{
	handle_obj_t *o = handle_get(h, HANDLE_MUTEX);

	return (o != NULL) ? &o->mutex : NULL;
}


pthread_cond_t *__handleCond(handle_t h)
{
	handle_obj_t *o = handle_get(h, HANDLE_COND);

	return (o != NULL) ? &o->cond : NULL;
}


int mutexCreateWithAttr(handle_t *h, const struct lockAttr *attr)
{
	pthread_mutex_t m;
	handle_obj_t *o;
	int err;

	err = __mutexInit(&m, attr);
	if (err == EOK) {
		err = handle_alloc(h, &o);
	}
	if (err == EOK) {
		o->mutex = m;
		__atomic_store_n(&o->kind, HANDLE_MUTEX, __ATOMIC_RELEASE);
	}

	return err;
}


int mutexCreate(handle_t *h)
{
	return mutexCreateWithAttr(h, NULL);
}


int __mutexCreatePlain(handle_t *h)
{
	static const struct lockAttr attr = {
		.type = PH_LOCK_NORMAL,
		.protocol = PH_LOCK_PROTO_NOINHERIT,
		.robust = PH_LOCK_STALLED,
	};

	return mutexCreateWithAttr(h, &attr);
}


int mutexLockClockWait(handle_t m, time_t timeout, int clock)
{
	pthread_mutex_t *mutex = handle_mutex(m);

	return (mutex != NULL) ? __mutexLock(mutex, timeout, clock) : -EINVAL;
}


int mutexLock(handle_t m)
{
	return mutexLockClockWait(m, 0, PH_CLOCK_MONOTONIC);
}


int mutexLockWait(handle_t m, time_t timeout)
{
	return mutexLockClockWait(m, timeout, PH_CLOCK_MONOTONIC);
}


int mutexTry(handle_t m)
{
	pthread_mutex_t *mutex = handle_mutex(m);

	return (mutex != NULL) ? __mutexTry(mutex) : -EINVAL;
}


int mutexUnlock(handle_t m)
{
	pthread_mutex_t *mutex = handle_mutex(m);

	return (mutex != NULL) ? __mutexUnlock(mutex) : -EINVAL;
}


int condCreateWithAttr(handle_t *h, const struct condAttr *attr)
{
	handle_obj_t *o;
	int err;

	if (((attr->clock != PH_CLOCK_RELATIVE) && (attr->clock != PH_CLOCK_REALTIME) && (attr->clock != PH_CLOCK_MONOTONIC)) ||
			((attr->type != PH_COND_NORMAL) && (attr->type != PH_COND_UNLOCKED))) {
		return -EINVAL;
	}

	err = handle_alloc(h, &o);
	if (err == EOK) {
		memset(&o->cond, 0, sizeof(o->cond));
		o->cond.clock = attr->clock;
		__atomic_store_n(&o->kind, HANDLE_COND, __ATOMIC_RELEASE);
	}

	return err;
}


int condCreate(handle_t *h)
{
	static const struct condAttr defaultAttr = { .clock = PH_CLOCK_RELATIVE, .type = PH_COND_NORMAL };

	return condCreateWithAttr(h, &defaultAttr);
}


/* m == -1 waits without a mutex, as on a PH_COND_UNLOCKED kernel cond */
int condClockWait(handle_t h, handle_t m, time_t timeout, int clock)
{
	pthread_cond_t *cond = __handleCond(h);
	pthread_mutex_t *mutex = NULL;

	if (cond == NULL) {
		return -EINVAL;
	}

	if (m != (handle_t)-1) {
		mutex = handle_mutex(m);
		if (mutex == NULL) {
			return -EINVAL;
		}
	}

	return __condWait(cond, mutex, timeout, (clock == -1) ? cond->clock : clock);
}


int condWait(handle_t h, handle_t m, time_t timeout)
{
	return condClockWait(h, m, timeout, -1);
}


int condSignal(handle_t h)
{
	pthread_cond_t *cond = __handleCond(h);

	return (cond != NULL) ? __condSignal(cond) : -EINVAL;
}


int condBroadcast(handle_t h)
{
	pthread_cond_t *cond = __handleCond(h);

	return (cond != NULL) ? __condBroadcast(cond) : -EINVAL;
}


int resourceDestroy(handle_t h)
{
	uint32_t idx;

	if (handle_index(h, &idx) == 0) {
		return sys_resourceDestroy(h);
	}

	return handle_free(h);
}


/* WARN: does not support robust locks (TODO?) */
int mutexLock2(handle_t m1, handle_t m2)
{
	int err;
	int tmp;

	if ((err = mutexLock(m1)) < 0)
		return err;

	while (mutexTry(m2) < 0) {
		mutexUnlock(m1);
		if ((err = mutexLock(m2)) < 0)
			return err;

		tmp = m1;
		m1 = m2;
		m2 = tmp;
	}

	return EOK;
}


int priority(int priority)
{
	return sys_priority(priority, NULL);
}


int setPriority(int priority)
{
	return sys_priority(priority, NULL);
}


int getPriority(void)
{
	int prio = PH_PRIO_DEFAULT;
	(void)sys_priority(PH_GET_PRIO, &prio);
	return prio;
}
