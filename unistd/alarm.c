/*
 * Phoenix-RTOS
 *
 * libphoenix
 *
 * unistd: alarm()
 *
 * Copyright 2018 Phoenix Systems
 * Author: Jan Sikorski, Michal Miroslaw
 *
 * This file is part of Phoenix-RTOS.
 *
 * %LICENSE%
 */

#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/threads.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <pthread.h>
#include <sys/debug.h>

#include "../sys/sync.h"


static struct {
	char stack[1024] __attribute__((aligned(8)));
	handle_t cond, lock;
	time_t wakeup;
	handle_t tid;
	pthread_once_t once_control;
} alarm_common = {
	.once_control = PTHREAD_ONCE_INIT
};


__attribute__((noreturn))
static void alarm_thread(void *arg)
{
	time_t now;
	long long int sleep;

	mutexLock(alarm_common.lock);

	for (;;) {
		gettime(&now, NULL);
		sleep = alarm_common.wakeup - now;

		if (!alarm_common.wakeup) {
			condWait(alarm_common.cond, alarm_common.lock, 0);
		}
		else if (sleep > 0) {
			condWait(alarm_common.cond, alarm_common.lock, sleep);
		}
		else {
			kill(getpid(), SIGALRM);
			alarm_common.wakeup = 0;
		}
	}
}


static void alarm_initThread(void)
{
	sigset_t mask, orgMask;
	alarm_common.wakeup = 0;

	/* ensure alarm thread will inherit sigmask with all signals blocked */
	sigfillset(&mask);
	pthread_sigmask(SIG_BLOCK, &mask, &orgMask);
	beginthreadex(alarm_thread, getPriority(), alarm_common.stack, sizeof(alarm_common.stack), NULL, &alarm_common.tid);
	pthread_sigmask(SIG_SETMASK, &orgMask, NULL);
}


static void alarm_init_once(void)
{
	/* FIXME: handle errors from mutexCreate, condCreate and beginthreadex */
	__mutexCreatePlain(&alarm_common.lock);
	condCreate(&alarm_common.cond);
	alarm_initThread();
	/* There is no need to handle the mutex state during fork(), as Phoenix's mutexes are freed in a child process and no races can happen here */
	pthread_atfork(NULL, NULL, alarm_initThread);
}


unsigned int alarm(unsigned int seconds)
{
	time_t now, previous;
	pthread_once(&alarm_common.once_control, alarm_init_once);

	mutexLock(alarm_common.lock);
	previous = alarm_common.wakeup;
	gettime(&now, NULL);
	if (seconds)
		alarm_common.wakeup = now + 1000LL * 1000LL * seconds;
	else
		alarm_common.wakeup = 0;
	mutexUnlock(alarm_common.lock);
	condSignal(alarm_common.cond);

	return (previous && previous > now) ? (previous - now + (1000 * 1000 - 1)) / (1000 * 1000) : 0;
}
