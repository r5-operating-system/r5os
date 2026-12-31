/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What R5's own servers tell a driver with a maker's core about this start of the
 * computer (docs/design/gpu-linux-core/START-CHECKS.md). A private call on the node
 * for programs, only for root. It is not part of the R5 GPU interface and may change
 * with every build. Other drivers refuse it, and nobody has to care.
 */
#ifndef R5_START_CALLS_H
#define R5_START_CALLS_H


#include <stdint.h>


/* B_DEVICE_OP_CODES_END (9999) + 0x6800; r5_screen_calls.h has 0x6000 */
#define R5_START_TELL				36623u

enum {
	/* app_server asks the card for the test picture */
	R5_START_CHECK_BEGINS = 1,
	/* and what came of it */
	R5_START_CARD_RENDERS,
	R5_START_WRONG_PICTURE,
	R5_START_CARD_HANGS,
	R5_START_NOT_CHECKED,
	/* the first picture of a desktop; "value": whether the card renders it */
	R5_START_DESKTOP,
	/* a person signed in, and that desktop is on the screen */
	R5_START_PERSON,
	/* the power button turns the computer off, and nobody was asked */
	R5_START_POWER_BUTTON
};

struct r5_start_news {
	uint32_t	what;
	uint32_t	value;
	/* the card that it is about, PCI; 0: every card */
	uint32_t	vendor;
	uint32_t	device;
};


/* A computer can have two cards, and app_server renders with one of them. */
static inline int
r5_start_is_about(const struct r5_start_news* news, uint32_t vendor,
	uint32_t device)
{
	return news->vendor == 0
		|| (news->vendor == vendor && news->device == device);
}


#ifndef _KERNEL_MODE

#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "r5_gpu_node.h"


/* Tells every driver, and gives how many of them it was for. 0: the card has no
	driver with a maker's core, so nobody remembers what came of it. */
static inline int
r5_start_tell(uint32_t what, uint32_t value, uint32_t vendor, uint32_t device)
{
	struct r5_start_news news = { what, value, vendor, device };
	char driver[64];
	int taken = 0;
	int i;

	for (i = 0; r5_gpu_driver_at(i, driver, sizeof(driver)) == 0; i++) {
		char path[sizeof(R5_GPU_NODE_DIR) + sizeof(driver) + 3];
		int fd;

		snprintf(path, sizeof(path), "%s/%s/0", R5_GPU_NODE_DIR, driver);
		fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (ioctl(fd, R5_START_TELL, &news, sizeof(news)) == 0)
			taken++;
		close(fd);
	}
	return taken;
}


#endif	/* _KERNEL_MODE */


#endif	/* R5_START_CALLS_H */
