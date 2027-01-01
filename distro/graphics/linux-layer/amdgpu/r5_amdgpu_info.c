/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * amdgpu's amdgpu_kms.c as it is, but its answers about the card go to the
 * kernel's memory and not to that of a program. R5's programs ask the shell, and
 * no call of theirs ends up in here.
 */


#include <linux/uaccess.h>


#undef copy_to_user
#define copy_to_user(to, from, size) \
	({ memcpy((void*)(uintptr_t)(to), from, size); 0ul; })

#include "amdgpu_kms.c"

#include "r5_amdgpu_card.h"


int
r5_amdgpu_info(struct r5_core_card* card, struct drm_amdgpu_info* question,
	void* answer, u32 size)
{
	question->return_pointer = (uintptr_t)answer;
	question->return_size = size;
	return amdgpu_info_ioctl(adev_to_drm(card->amd), question,
		card->viewer->private_data);
}
