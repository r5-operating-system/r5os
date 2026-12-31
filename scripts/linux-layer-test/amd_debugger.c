/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture that the kernel's debugger writes in, on amdgpu's own memory, and a
 * buffer that has to outlive a sleep. This one
 * looks inside amdgpu, so it is compiled as a file of amdgpu.
 */


#include "amdgpu.h"
#include "r5_amdgpu.h"
#include "r5_drm_core.h"
#include "r5_drm_screen.h"

#include "amd_program.h"
#include "test.h"


/* "Not a card for this driver" takes away the mark of a start without a picture, so it
 * must not come from a driver that had the card. */
static void
late_failure(struct pci_dev* taken)
{
	struct pci_dev* untouched = kzalloc_obj(*untouched);

	CHECK(r5_drm_start_failed(untouched, -ENODEV) == -ENODEV);
	CHECK(r5_drm_start_failed(taken, -ENODEV) == -EIO);
	CHECK(r5_drm_start_failed(taken, -EOPNOTSUPP) == -EIO);
	CHECK(r5_drm_start_failed(taken, -ENOMEM) == -ENOMEM);
	kfree(untouched);
}


/* What the kernel's debugger writes in stays in its place, also when no screen shows
 * it. */
void
amd_debugger(struct r5_core_card* card)
{
	struct drm_device* device = r5_amdgpu_screen_device(card);
	struct amdgpu_device* amd = drm_to_adev(device);
	struct r5_drm_screen* screen = NULL;
	struct r5_screen_buffer picture = { .width = 1920, .height = 1080 };
	u32 bytesPerRow = 0;
	u64 before, pinned;

	late_failure(amd->pdev);
	CHECK(r5_drm_screen_open(device, &screen) == R5_CORE_OK);
	if (screen == NULL)
		return;
	CHECK(r5_drm_screen_buffer_create(screen, &picture) == R5_CORE_OK);
	before = atomic64_read(&amd->vram_pin_size)
		+ atomic64_read(&amd->gart_pin_size);
	CHECK(r5_drm_screen_kernel_address(screen, picture.number, &bytesPerRow)
		!= NULL && bytesPerRow == picture.bytes_per_row);
	pinned = atomic64_read(&amd->vram_pin_size)
		+ atomic64_read(&amd->gart_pin_size);
	CHECK(pinned >= before + picture.bytes);
	r5_drm_screen_kernel_forget(screen, picture.number);
	CHECK(atomic64_read(&amd->vram_pin_size)
		+ atomic64_read(&amd->gart_pin_size) == before);
	host_area_gone((void*)(unsigned long)picture.address);
	CHECK(r5_drm_screen_buffer_delete(screen, picture.number) == R5_CORE_OK);
	r5_drm_screen_close(screen);
	printk("program: %llu KB stay in their place for the debugger\n",
		(pinned - before) >> 10);
}


#define KEPT		(256u << 10)

static struct amdgpu_bo* sKept;


void
amd_keep(struct r5_core_card* card)
{
	struct amdgpu_device* amd = drm_to_adev(r5_amdgpu_screen_device(card));
	u32* words = NULL;
	u32 i;

	/* pinned while it is made, and not after that */
	CHECK(amdgpu_bo_create_reserved(amd, KEPT, PAGE_SIZE, AMDGPU_GEM_DOMAIN_VRAM,
		&sKept, NULL, (void**)&words) == 0);
	if (words == NULL)
		return;
	for (i = 0; i < KEPT / 4; i++)
		words[i] = i * 2654435761u;
	amdgpu_bo_kunmap(sKept);
	amdgpu_bo_unpin(sKept);
	amdgpu_bo_unreserve(sKept);
}


void
amd_kept(struct r5_core_card* card)
{
	u32* words = NULL;
	u32 i, wrong = 0;

	if (sKept == NULL)
		return;
	CHECK(amdgpu_bo_reserve(sKept, true) == 0);
	CHECK(amdgpu_bo_kmap(sKept, (void**)&words) == 0);
	for (i = 0; words != NULL && i < KEPT / 4; i++)
		wrong += words[i] != i * 2654435761u;
	CHECK(wrong == 0);
	amdgpu_bo_kunmap(sKept);
	amdgpu_bo_unreserve(sKept);
	amdgpu_bo_unref(&sKept);
}
