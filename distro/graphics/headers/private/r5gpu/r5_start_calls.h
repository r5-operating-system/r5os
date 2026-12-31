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
};


#ifndef _KERNEL_MODE

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "r5_gpu_node.h"


static inline void
r5_start_tell(uint32_t what, uint32_t value)
{
	char path[256];
	struct r5_start_news news = { what, value };
	int fd;

	if (r5_gpu_render_node(path, sizeof(path), NULL, 0) != 0)
		return;
	fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return;
	ioctl(fd, R5_START_TELL, &news, sizeof(news));
	close(fd);
}


#endif	/* _KERNEL_MODE */


#endif	/* R5_START_CALLS_H */
