/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A driver of R5 whose drawing side is a core from the maker of the card
 * (docs/design/GPU-LINUX-CORE.md, section 3). Driver.cpp has what is the same
 * for every maker, and another file the card.
 */
#ifndef GPU_DRIVER_H
#define GPU_DRIVER_H


#include <OS.h>

#include "r5_core.h"


struct gpu_driver_card {
	uint16		vendor;
	uint16		device;
};


/*	What the file of a maker gives. Take() and GiveBack() are about the driver
	that has the screen of the card, and run where the kernel loads or unloads
	this driver. Start() and Stop() are about the core, and run in a thread of
	their own.
*/
struct gpu_driver_maker {
	// The driver of the screen: its settings, and its name in the paths and in
	// the log. A person sees one driver for the card.
	const char*			name;
	const char*			gpu_node;
	const char*			sensor_node;
	// the folder with the maker's firmware, in data/firmware
	const char*			firmware;
	const r5_core_ops*	ops;

	status_t			(*take)(gpu_driver_card* _card);
	void				(*give_back)();
	// R5_CORE_*. With "video" also the engines for video, where the card has them.
	int					(*start)(bool video, r5_core_card** _core);
	void				(*stop)(r5_core_card* core);
	// The computer restarts or goes off, and nothing else stops the card. Or
	// NULL: the driver of the screen does it.
	void				(*rest)(r5_core_card* core);

	// Around sleep, in a thread of the kernel; R5_CORE_*. After sleep() did not
	// work the core goes on. All three are NULL for a card that cannot sleep.
	int					(*sleep)(r5_core_card* core);
	int					(*wake)(r5_core_card* core);
	// Who calls the driver around sleep. NULL: nobody any more, also not a call
	// that began before.
	status_t			(*set_power_hook)(status_t (*hook)(void* cookie,
							bool resume));
};

extern const gpu_driver_maker kMaker;


#endif	// GPU_DRIVER_H
