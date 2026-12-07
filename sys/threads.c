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
#include <arch.h>


__EXPORT_INLINE int beginthread(void (*start)(void *), int priority, void *stack, unsigned int stacksz, void *arg);
__EXPORT_INLINE int threadsinfo(int n, unsigned int flags, threadinfo_t *info);
__EXPORT_INLINE int threadinfo(int tid, unsigned int flags, threadinfo_t *info);
__EXPORT_INLINE int threadcount(void);
__EXPORT_INLINE int mutexCreateWithAttr(handle_t *h, const struct lockAttr *attr);
__EXPORT_INLINE int condCreateWithAttr(handle_t *h, const struct condAttr *attr);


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


int mutexCreate(handle_t *h)
{
	static const struct lockAttr defaultAttr = { .type = PH_LOCK_NORMAL, .protocol = PH_LOCK_PROTO_INHERIT, .robust = PH_LOCK_STALLED };

	return phMutexCreate(h, &defaultAttr);
}


int mutexLock(handle_t m)
{
	int err;

	do {
		err = phMutexLock(m, 0, PH_CLOCK_MONOTONIC);
	} while (err == -EINTR);

	return err;
}


int mutexLockClockWait(handle_t m, time_t timeout, int clock)
{
	int err;

	do {
		/* FIXME: for PH_CLOCK_RELATIVE the timeout should be recalculated on EINTR */
		err = phMutexLock(m, timeout, clock);
	} while (err == -EINTR);

	return err;
}


int mutexLockWait(handle_t m, time_t timeout)
{
	return mutexLockClockWait(m, timeout, PH_CLOCK_MONOTONIC);
}


int condCreate(handle_t *h)
{
	static const struct condAttr defaultAttr = { .clock = PH_CLOCK_RELATIVE, .type = PH_COND_NORMAL };

	return phCondCreate(h, &defaultAttr);
}


int condClockWait(handle_t h, handle_t m, time_t timeout, int clock)
{
	int err, mut_err;

	err = phCondWait(h, m, timeout, clock);

	while (err == -EINTR) {
		mut_err = mutexLock(m);
		if (mut_err != EOK) {
			return mut_err;
		}
		err = phCondWait(h, m, timeout, clock);
	}

	return err;
}


int condWait(handle_t h, handle_t m, time_t timeout)
{
	return condClockWait(h, m, timeout, -1);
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
