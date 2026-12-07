/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * sys/interrupt
 *
 * Copyright 2026 Phoenix Systems
 * Author: Lukasz Leczkowski
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>
#include <stdint.h>
#include <sys/interrupt.h>
#include <sys/threads.h>

#include "sync.h"


extern int sys_interrupt(unsigned int n, int (*f)(unsigned int, void *), void *arg, uint32_t *futex, handle_t *handle);


/* The kernel increments and wakes the futex of the cond after each handled interrupt */
int interrupt(unsigned int n, int (*f)(unsigned int, void *), void *arg, handle_t cond, handle_t *handle)
{
	pthread_cond_t *c = NULL;

	if (cond > 0) {
		c = __handleCond(cond);
		if (c == NULL) {
			return -EINVAL;
		}
	}

	return sys_interrupt(n, f, arg, (c != NULL) ? &c->seq : NULL, handle);
}


int interrupt_queueCreate(handle_t *queue, int clock)
{
	const struct condAttr attr = { .clock = clock, .type = PH_COND_UNLOCKED };

	return condCreateWithAttr(queue, &attr);
}


int interrupt_queueCreateLocked(handle_t *queue, int clock)
{
	const struct condAttr attr = { .clock = clock, .type = PH_COND_NORMAL };

	return condCreateWithAttr(queue, &attr);
}


int interrupt_queueWait(handle_t queue, time_t timeout)
{
	return condClockWait(queue, (handle_t)-1, timeout, -1);
}


int interrupt_queueWaitLocked(handle_t queue, handle_t lock, time_t timeout)
{
	return condWait(queue, lock, timeout);
}


int interrupt_queueSignal(handle_t queue)
{
	return condSignal(queue);
}


int interrupt_queueBroadcast(handle_t queue)
{
	return condBroadcast(queue);
}
