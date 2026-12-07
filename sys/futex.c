/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * Futex based mutexes and condition variables
 *
 * Copyright 2026 Phoenix Systems
 * Author: Adam Greloch
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/futex.h>
#include <sys/threads.h>

#include "sync.h"


static const struct lockAttr mutex_defaultAttr = {
	.type = PH_LOCK_NORMAL,
	.protocol = PH_LOCK_PROTO_INHERIT,
	.robust = PH_LOCK_STALLED,
};


/* Robust and priority ceiling mutexes are always locked by the kernel */
static int mutex_isPersistent(const pthread_mutex_t *m)
{
	return ((m->attr.protocol == PH_LOCK_PROTO_PRIOCEILING) || (m->attr.robust == PH_LOCK_ROBUST)) ? 1 : 0;
}


/* Without priority inheritance the kernel only queues waiters, holding no state */
static int mutex_isPlain(const pthread_mutex_t *m)
{
	return ((m->attr.protocol == PH_LOCK_PROTO_NOINHERIT) && (m->attr.robust == PH_LOCK_STALLED)) ? 1 : 0;
}


static uint32_t mutex_attr(const pthread_mutex_t *m)
{
	uint32_t packed;

	memcpy(&packed, &m->attr, sizeof(packed));
	return packed;
}


static uint32_t mutex_owner(const pthread_mutex_t *m)
{
	return __atomic_load_n(&m->futex, __ATOMIC_RELAXED) & PH_FUTEX_TID_MASK;
}


static int mutex_relock(pthread_mutex_t *m, int try)
{
	if (m->attr.type == PH_LOCK_RECURSIVE) {
		if (m->count == UINT32_MAX) {
			return -EAGAIN;
		}
		m->count++;
		return EOK;
	}

	return (try != 0) ? -EBUSY : -EDEADLK;
}


static int mutex_lockPlain(pthread_mutex_t *m, uint32_t tid, time_t timeout, int clock)
{
	uint32_t uval = __atomic_load_n(&m->futex, __ATOMIC_RELAXED);
	int err;

	for (;;) {
		if ((uval & PH_FUTEX_TID_MASK) == 0U) {
			/* Others may still sleep, so their wakeup is passed on */
			if (__atomic_compare_exchange_n(&m->futex, &uval, tid | PH_FUTEX_WAITERS, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
				return EOK;
			}
			continue;
		}

		if (((uval & PH_FUTEX_WAITERS) == 0U) &&
				!__atomic_compare_exchange_n(&m->futex, &uval, uval | PH_FUTEX_WAITERS, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
			continue;
		}

		/* FIXME: for PH_CLOCK_RELATIVE the timeout should be recalculated on wakeup */
		err = phFutexWait(&m->futex, uval | PH_FUTEX_WAITERS, timeout, clock);
		if ((err != EOK) && (err != -EAGAIN) && (err != -EINTR)) {
			return err;
		}
		uval = __atomic_load_n(&m->futex, __ATOMIC_RELAXED);
	}
}


int __mutexInit(pthread_mutex_t *m, const struct lockAttr *attr)
{
	if (attr == NULL) {
		attr = &mutex_defaultAttr;
	}

	if ((attr->type != PH_LOCK_NORMAL) && (attr->type != PH_LOCK_RECURSIVE) && (attr->type != PH_LOCK_ERRORCHECK)) {
		return -EINVAL;
	}

	if ((attr->protocol != PH_LOCK_PROTO_INHERIT) && (attr->protocol != PH_LOCK_PROTO_NOINHERIT) &&
			(attr->protocol != PH_LOCK_PROTO_PRIOCEILING)) {
		return -EINVAL;
	}

	/* The kernel validates the priority ceiling when it uses it */
	if ((attr->robust != PH_LOCK_STALLED) && (attr->robust != PH_LOCK_ROBUST)) {
		return -EINVAL;
	}

	m->futex = 0;
	m->count = 0;
	m->attr = *attr;

	return EOK;
}


int __mutexTry(pthread_mutex_t *m)
{
	uint32_t tid = (uint32_t)gettid(), expected = 0;

	if (mutex_owner(m) == tid) {
		return mutex_relock(m, 1);
	}

	if (mutex_isPersistent(m) != 0) {
		return phFutexLock(&m->futex, mutex_attr(m), PH_FUTEX_TRYLOCK, PH_CLOCK_MONOTONIC);
	}

	if (__atomic_compare_exchange_n(&m->futex, &expected, tid, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
		return EOK;
	}

	return -EBUSY;
}


int __mutexLock(pthread_mutex_t *m, time_t timeout, int clock)
{
	uint32_t tid = (uint32_t)gettid(), expected = 0;
	int err;

	if ((mutex_isPersistent(m) == 0) &&
			__atomic_compare_exchange_n(&m->futex, &expected, tid, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
		return EOK;
	}

	if (mutex_owner(m) == tid) {
		return mutex_relock(m, 0);
	}

	if (mutex_isPlain(m) != 0) {
		return mutex_lockPlain(m, tid, timeout, clock);
	}

	do {
		/* FIXME: for PH_CLOCK_RELATIVE the timeout should be recalculated on EINTR */
		err = phFutexLock(&m->futex, mutex_attr(m), timeout, clock);
	} while (err == -EINTR);

	return err;
}


int __mutexUnlock(pthread_mutex_t *m)
{
	uint32_t tid = (uint32_t)gettid();
	uint32_t uval = __atomic_load_n(&m->futex, __ATOMIC_RELAXED);
	uint32_t owner = uval & PH_FUTEX_TID_MASK;

	if (owner == 0U) {
		return -EPERM;
	}

	/*
	 * A normal mutex skips the owner check, as POSIX allows: the child of fork()
	 * has a new TID, but must be able to unlock what the pthread_atfork() prepare
	 * handlers locked.
	 */
	if ((owner != tid) && ((m->attr.type != PH_LOCK_NORMAL) || (mutex_isPersistent(m) != 0))) {
		return -EPERM;
	}

	if ((m->attr.type == PH_LOCK_RECURSIVE) && (m->count > 0U)) {
		m->count--;
		return EOK;
	}

	if (mutex_isPlain(m) != 0) {
		if ((__atomic_exchange_n(&m->futex, 0, __ATOMIC_RELEASE) & PH_FUTEX_WAITERS) != 0U) {
			(void)phFutexWake(&m->futex, 1);
		}
		return EOK;
	}

	if ((mutex_isPersistent(m) == 0) && ((uval & PH_FUTEX_WAITERS) == 0U) &&
			__atomic_compare_exchange_n(&m->futex, &uval, 0, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {
		return EOK;
	}

	return phFutexUnlock(&m->futex);
}


int __mutexDestroy(pthread_mutex_t *m)
{
	if (mutex_owner(m) != 0U) {
		return -EBUSY;
	}

	if (mutex_isPersistent(m) != 0) {
		/* Drops the kernel state of a robust mutex that is no longer recoverable */
		return phFutexCtl(&m->futex, PH_FUTEX_DESTROY);
	}

	return EOK;
}


int __mutexConsistent(pthread_mutex_t *m)
{
	if (m->attr.robust != PH_LOCK_ROBUST) {
		return -EINVAL;
	}

	return phFutexCtl(&m->futex, PH_FUTEX_CONSISTENT);
}


int __condWait(pthread_cond_t *c, pthread_mutex_t *m, time_t timeout, int clock)
{
	uint32_t seen = c->seen;
	int err, lockErr = EOK;

	(void)__atomic_add_fetch(&c->waiters, 1, __ATOMIC_SEQ_CST);

	/* Signalled since a waiter last looked, return as kernel conds did with a pending wakeup */
	if (__atomic_load_n(&c->seq, __ATOMIC_SEQ_CST) != seen) {
		(void)__atomic_sub_fetch(&c->waiters, 1, __ATOMIC_RELAXED);
		c->seen = __atomic_load_n(&c->seq, __ATOMIC_RELAXED);
		return EOK;
	}

	if (m != NULL) {
		err = __mutexUnlock(m);
		if (err != EOK) {
			(void)__atomic_sub_fetch(&c->waiters, 1, __ATOMIC_RELAXED);
			return err;
		}
	}

	err = phFutexWait(&c->seq, seen, timeout, clock);
	(void)__atomic_sub_fetch(&c->waiters, 1, __ATOMIC_RELAXED);

	if (m != NULL) {
		lockErr = __mutexLock(m, 0, PH_CLOCK_MONOTONIC);
	}
	c->seen = __atomic_load_n(&c->seq, __ATOMIC_RELAXED);

	if (lockErr != EOK) {
		return lockErr;
	}

	/* Errors other than -ETIME count as spurious wakeups */
	return (err == -ETIME) ? -ETIME : EOK;
}


int __condSignal(pthread_cond_t *c)
{
	(void)__atomic_add_fetch(&c->seq, 1, __ATOMIC_SEQ_CST);
	if (__atomic_load_n(&c->waiters, __ATOMIC_SEQ_CST) != 0U) {
		(void)phFutexWake(&c->seq, 1);
	}

	return EOK;
}


int __condBroadcast(pthread_cond_t *c)
{
	(void)__atomic_add_fetch(&c->seq, 1, __ATOMIC_SEQ_CST);
	if (__atomic_load_n(&c->waiters, __ATOMIC_SEQ_CST) != 0U) {
		(void)phFutexWake(&c->seq, PH_FUTEX_WAKE_ALL);
	}

	return EOK;
}
