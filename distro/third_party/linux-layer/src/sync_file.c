/*-
 * Copyright (c) 2022 Beckhoff Automation GmbH & Co. KG
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*	From FreeBSD's drm-kmod, drivers/dma-buf/sync_file.c. Only what a driver
	calls: a program never has one of these files, so there is no poll and no
	ioctl. */

#include <linux/sync_file.h>

static int sync_file_release(struct inode *inode, struct file *file);

static const struct file_operations sync_file_fops = {
	.release = sync_file_release,
};

static int
sync_file_release(struct inode *inode, struct file *file)
{
	struct sync_file *sf;

	sf = file->private_data;
	dma_fence_put(sf->fence);
	kfree(sf);
	return (0);
}

/*
 * Create a sync_file for a given fence
 */
struct sync_file *
sync_file_create(struct dma_fence *fence)
{
	struct sync_file *sf;

	sf = kzalloc(sizeof(struct sync_file), GFP_KERNEL);
	if (sf == NULL)
		return (NULL);

	sf->file = anon_inode_getfile("sync_file", &sync_file_fops, sf, 0);
	if (IS_ERR(sf->file)) {
		kfree(sf);
		return (NULL);
	}
	sf->fence = dma_fence_get(fence);
	return (sf);
}

/*
 * Get a fence based on a sync_file fd
 */
struct dma_fence *
sync_file_get_fence(int fd)
{
	struct file *file;
	struct dma_fence *fence = NULL;

	if ((file = fget(fd)) == NULL)
		return (NULL);
	if (file->f_op == &sync_file_fops)
		fence = dma_fence_get(((struct sync_file *)file->private_data)->fence);
	fput(file);
	return (fence);
}
