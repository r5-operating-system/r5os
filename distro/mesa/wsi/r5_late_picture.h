/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 *
 * The picture that a swapchain could not show because the window was busy
 * (#6316). wsi_common_haiku.cpp copies each picture into a bitmap and puts it
 * on the view under the window's lock. A present may not wait long for that
 * lock: the window's thread can be waiting for the thread that presents. So
 * the image stays here, and a thread of the swapchain shows it when the window
 * is free. A program that draws only once then has its picture on the screen.
 *
 * It has no Haiku and no Mesa calls, so scripts/test-r5-late-picture.cpp runs
 * it on the host.
 *
 * Order of the locks: the window, then the mutex of the swapchain.
 */
#ifndef R5_LATE_PICTURE_H
#define R5_LATE_PICTURE_H

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>

enum r5_late_window {
	R5_LATE_LOCKED,
	/* Not within the time that lock() waits. */
	R5_LATE_BUSY,
	/* The window or the view is not there any more. */
	R5_LATE_GONE
};

struct r5_late_ops {
	/* Waits at most about one refresh. Called without the mutex. */
	enum r5_late_window (*lock)(void *cookie);
	void (*unlock)(void *cookie);
	/* Puts the image on the view. The window is locked, the mutex is not. */
	void (*show)(void *cookie, uint32_t image);
	/* The image is free for the program again. The mutex is locked. */
	void (*release)(void *cookie, uint32_t image);
};

struct r5_late_picture {
	const struct r5_late_ops *ops;
	void *cookie;
	/* The swapchain's own, which guards everything below. */
	pthread_mutex_t *mutex;
	pthread_cond_t wake;
	pthread_t thread;
	bool started;
	bool stopped;
	/* The image that waits for the window, or -1. */
	int32_t waiting;
};

static inline void
r5_late_init(struct r5_late_picture *late, const struct r5_late_ops *ops,
	void *cookie, pthread_mutex_t *mutex)
{
	late->ops = ops;
	late->cookie = cookie;
	late->mutex = mutex;
	pthread_cond_init(&late->wake, NULL);
	late->started = false;
	late->stopped = false;
	late->waiting = -1;
}

/* The waiting image is the caller's now: an acquire that finds no free image,
 * because the program is about to draw a newer one, or a present that shows a
 * newer one and has the window locked. -1: there is none. The caller has the
 * mutex. */
static inline int32_t
r5_late_take(struct r5_late_picture *late)
{
	int32_t image = late->waiting;
	late->waiting = -1;
	return image;
}

static inline void *
r5_late_run(void *data)
{
	struct r5_late_picture *late = (struct r5_late_picture *)data;
	pthread_mutex_lock(late->mutex);
	while (!late->stopped) {
		if (late->waiting < 0) {
			pthread_cond_wait(&late->wake, late->mutex);
			continue;
		}
		pthread_mutex_unlock(late->mutex);
		enum r5_late_window window = late->ops->lock(late->cookie);
		pthread_mutex_lock(late->mutex);
		if (window == R5_LATE_BUSY)
			continue;

		/* Only now: a newer picture can have come, or the program can have
		 * taken this one back. */
		int32_t image = r5_late_take(late);
		bool show = image >= 0 && window == R5_LATE_LOCKED && !late->stopped;
		pthread_mutex_unlock(late->mutex);
		if (show)
			late->ops->show(late->cookie, (uint32_t)image);
		if (window == R5_LATE_LOCKED)
			late->ops->unlock(late->cookie);
		pthread_mutex_lock(late->mutex);
		if (image >= 0)
			late->ops->release(late->cookie, (uint32_t)image);
	}
	pthread_mutex_unlock(late->mutex);
	return NULL;
}

/* Keeps an image that the caller holds until the window is free, in place of
 * an older one. 0, or an error, and then the image is still the caller's:
 * ECANCELED after r5_late_stop(), or what pthread_create() said. Called
 * without the mutex. */
static inline int
r5_late_keep(struct r5_late_picture *late, uint32_t image)
{
	int error = 0;
	pthread_mutex_lock(late->mutex);
	if (late->stopped)
		error = ECANCELED;
	else if (!late->started) {
		/* The program's signals are not for this thread. */
		sigset_t all;
		sigset_t before;
		sigfillset(&all);
		pthread_sigmask(SIG_SETMASK, &all, &before);
		error = pthread_create(&late->thread, NULL, r5_late_run, late);
		pthread_sigmask(SIG_SETMASK, &before, NULL);
		late->started = error == 0;
	}
	if (error == 0) {
		int32_t older = r5_late_take(late);
		if (older >= 0)
			late->ops->release(late->cookie, (uint32_t)older);
		late->waiting = (int32_t)image;
		pthread_cond_signal(&late->wake);
	}
	pthread_mutex_unlock(late->mutex);
	return error;
}

/* Ends the thread; the picture that waits is not shown any more. The caller
 * may have the window locked: this waits as long as lock() at most. Called
 * without the mutex, and a second time does nothing. */
static inline void
r5_late_stop(struct r5_late_picture *late)
{
	pthread_mutex_lock(late->mutex);
	late->stopped = true;
	bool started = late->started;
	late->started = false;
	pthread_cond_signal(&late->wake);
	pthread_mutex_unlock(late->mutex);
	if (started)
		pthread_join(late->thread, NULL);

	pthread_mutex_lock(late->mutex);
	int32_t image = r5_late_take(late);
	if (image >= 0)
		late->ops->release(late->cookie, (uint32_t)image);
	pthread_mutex_unlock(late->mutex);
}

static inline void
r5_late_finish(struct r5_late_picture *late)
{
	r5_late_stop(late);
	pthread_cond_destroy(&late->wake);
}

#endif	/* R5_LATE_PICTURE_H */
