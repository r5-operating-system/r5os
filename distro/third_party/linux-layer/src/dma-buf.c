/*-
 * Copyright (c) 2016 Matt Macy (mmacy@nextbsd.org)
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice unmodified, this list of conditions, and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*	From FreeBSD's drm-kmod, drivers/dma-buf/dma-buf.c, for the files of
	r5_file.h: no calls for programs, no list of all buffers. Changed: an
	importer that is told when a buffer moves does not hold it in place, one
	that is not waits for the driver's own copies; a failed attach leaves
	nothing behind; the exporter's vmap runs with the lock it expects. */

#include <linux/dma-buf.h>

static int dma_buf_release(struct inode *inode, struct file *file);

static const struct file_operations dma_buf_fops = {
	.release = dma_buf_release,
};

static int
dma_buf_release(struct inode *inode, struct file *file)
{
	struct dma_buf *db = file->private_data;

	WARN_ON(!list_empty(&db->attachments));
	WARN_ON(db->lx_map_users != 0);

	/* release DMA buffer */
	db->ops->release(db);

	if (db->resv == &db->own_resv)
		dma_resv_fini(db->resv);
	kfree(db);
	return (0);
}

struct dma_buf *
dma_buf_export(const struct dma_buf_export_info *exp_info)
{
	const struct dma_buf_ops *ops = exp_info->ops;
	struct dma_buf *db;
	struct file *fp;

	if (WARN_ON(exp_info->priv == NULL || ops == NULL ||
	    ops->map_dma_buf == NULL || ops->unmap_dma_buf == NULL ||
	    ops->release == NULL || (ops->pin == NULL) != (ops->unpin == NULL)))
		return (ERR_PTR(-EINVAL));

	db = kzalloc(sizeof(struct dma_buf), GFP_KERNEL);
	if (db == NULL)
		return (ERR_PTR(-ENOMEM));

	db->priv = exp_info->priv;
	db->ops = ops;
	db->size = exp_info->size;
	db->exp_name = exp_info->exp_name;
	db->owner = exp_info->owner;
	INIT_LIST_HEAD(&db->attachments);

	fp = anon_inode_getfile("dmabuf", &dma_buf_fops, db, exp_info->flags);
	if (IS_ERR(fp)) {
		kfree(db);
		return (ERR_CAST(fp));
	}
	i_size_write(file_inode(fp), db->size);
	db->file = fp;

	db->resv = exp_info->resv;
	if (db->resv == NULL) {
		db->resv = &db->own_resv;
		dma_resv_init(db->resv);
	}
	return (db);
}

int
dma_buf_fd(struct dma_buf *db, int flags)
{
	int fd;

	if (db == NULL || db->file == NULL)
		return (-EINVAL);

	fd = get_unused_fd_flags(flags);
	if (fd >= 0)
		fd_install(fd, db->file);
	return (fd);
}

struct dma_buf *
dma_buf_get(int fd)
{
	struct file *fp;

	if ((fp = fget(fd)) == NULL)
		return (ERR_PTR(-EBADF));

	if (fp->f_op != &dma_buf_fops) {
		fput(fp);
		return (ERR_PTR(-EINVAL));
	}
	return (fp->private_data);
}

void
dma_buf_put(struct dma_buf *db)
{
	if (WARN_ON(db == NULL || db->file == NULL))
		return;

	fput(db->file);
}

struct dma_buf_attachment *
dma_buf_dynamic_attach(struct dma_buf *db, struct device *dev,
    const struct dma_buf_attach_ops *iops, void *ipriv)
{
	struct dma_buf_attachment *dba;
	int rc;

	if (WARN_ON(db == NULL || dev == NULL ||
	    (iops != NULL && iops->invalidate_mappings == NULL)))
		return (ERR_PTR(-EINVAL));

	if ((dba = kzalloc(sizeof(struct dma_buf_attachment), GFP_KERNEL)) == NULL)
		return (ERR_PTR(-ENOMEM));

	dba->dev = dev;
	dba->dmabuf = db;
	if (iops != NULL)
		dba->peer2peer = iops->allow_peer2peer;
	dba->importer_ops = iops;
	dba->importer_priv = ipriv;

	if (db->ops->attach) {
		if ((rc = db->ops->attach(db, dba)) != 0) {
			kfree(dba);
			return (ERR_PTR(rc));
		}
	}
	dma_resv_lock(db->resv, NULL);
	list_add(&dba->node, &db->attachments);
	dma_resv_unlock(db->resv);

	return (dba);
}

struct dma_buf_attachment *
dma_buf_attach(struct dma_buf *db, struct device *dev)
{
	return (dma_buf_dynamic_attach(db, dev, NULL, NULL));
}

void
dma_buf_detach(struct dma_buf *db, struct dma_buf_attachment *dba)
{
	if (WARN_ON(db == NULL || dba == NULL || dba->dmabuf != db))
		return;

	dma_resv_lock(db->resv, NULL);
	list_del(&dba->node);
	dma_resv_unlock(db->resv);
	if (db->ops->detach)
		db->ops->detach(db, dba);
	kfree(dba);
}

int
dma_buf_pin(struct dma_buf_attachment *dba)
{
	dma_resv_assert_held(dba->dmabuf->resv);
	return (dba->dmabuf->ops->pin != NULL ? dba->dmabuf->ops->pin(dba) : 0);
}

void
dma_buf_unpin(struct dma_buf_attachment *dba)
{
	dma_resv_assert_held(dba->dmabuf->resv);
	if (dba->dmabuf->ops->unpin != NULL)
		dba->dmabuf->ops->unpin(dba);
}

struct sg_table *
dma_buf_map_attachment(struct dma_buf_attachment *dba,
    enum dma_data_direction dir)
{
	struct dma_buf *db;
	struct sg_table *sgt;
	long rc;

	if (WARN_ON(dba == NULL || dba->dmabuf == NULL))
		return (ERR_PTR(-EINVAL));

	db = dba->dmabuf;
	dma_resv_assert_held(db->resv);

	if (!dma_buf_attachment_is_dynamic(dba)) {
		rc = dma_buf_pin(dba);
		if (rc != 0)
			return (ERR_PTR(rc));
	}

	sgt = db->ops->map_dma_buf(dba, dir);
	if (sgt == NULL)
		sgt = ERR_PTR(-ENOMEM);

	/* a dynamic importer waits itself, for its job instead of here */
	if (!IS_ERR(sgt) && !dma_buf_attachment_is_dynamic(dba)) {
		rc = dma_resv_wait_timeout(db->resv, DMA_RESV_USAGE_KERNEL, true,
		    MAX_SCHEDULE_TIMEOUT);
		if (rc < 0) {
			db->ops->unmap_dma_buf(dba, sgt, dir);
			sgt = ERR_PTR(rc);
		}
	}

	if (IS_ERR(sgt) && !dma_buf_attachment_is_dynamic(dba))
		dma_buf_unpin(dba);
	return (sgt);
}

struct sg_table *
dma_buf_map_attachment_unlocked(struct dma_buf_attachment *dba,
    enum dma_data_direction dir)
{
	struct sg_table *sgt;

	if (WARN_ON(dba == NULL || dba->dmabuf == NULL))
		return (ERR_PTR(-EINVAL));

	dma_resv_lock(dba->dmabuf->resv, NULL);
	sgt = dma_buf_map_attachment(dba, dir);
	dma_resv_unlock(dba->dmabuf->resv);

	return (sgt);
}

void
dma_buf_unmap_attachment(struct dma_buf_attachment *dba,
    struct sg_table *sg_table, enum dma_data_direction dir)
{
	if (WARN_ON(dba == NULL || dba->dmabuf == NULL || sg_table == NULL))
		return;

	dma_resv_assert_held(dba->dmabuf->resv);
	dba->dmabuf->ops->unmap_dma_buf(dba, sg_table, dir);
	if (!dma_buf_attachment_is_dynamic(dba))
		dma_buf_unpin(dba);
}

void
dma_buf_unmap_attachment_unlocked(struct dma_buf_attachment *dba,
    struct sg_table *sgt, enum dma_data_direction dir)
{
	if (WARN_ON(dba == NULL || dba->dmabuf == NULL || sgt == NULL))
		return;

	dma_resv_lock(dba->dmabuf->resv, NULL);
	dma_buf_unmap_attachment(dba, sgt, dir);
	dma_resv_unlock(dba->dmabuf->resv);
}

void
dma_buf_invalidate_mappings(struct dma_buf *db)
{
	struct dma_buf_attachment *dba;

	dma_resv_assert_held(db->resv);

	list_for_each_entry(dba, &db->attachments, node) {
		// cppcheck-suppress uninitvar ; the loop sets "dba"
		if (dba->importer_ops != NULL)
			dba->importer_ops->invalidate_mappings(dba);
	}
}

int
dma_buf_begin_cpu_access(struct dma_buf *db, enum dma_data_direction dir)
{
	int rc = 0;

	if (db->ops->begin_cpu_access)
		rc = db->ops->begin_cpu_access(db, dir);
	/* an exporter that only wrote back its cache did not wait for the card */
	if (rc == 0) {
		long left = dma_resv_wait_timeout(db->resv,
		    dma_resv_usage_rw(dir == DMA_BIDIRECTIONAL || dir == DMA_TO_DEVICE),
		    true, MAX_SCHEDULE_TIMEOUT);
		rc = left < 0 ? left : 0;
	}
	return (rc);
}

int
dma_buf_end_cpu_access(struct dma_buf *db, enum dma_data_direction dir)
{
	if (db->ops->end_cpu_access)
		return (db->ops->end_cpu_access(db, dir));
	return (0);
}

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/*	R5's own; FreeBSD's text of these two is not used. The CPU's mapping is
	made for the first who asks and goes with the last. */
int
dma_buf_vmap(struct dma_buf *db, struct iosys_map *map)
{
	int error = 0;

	dma_resv_assert_held(db->resv);
	if (db->lx_map_users == 0) {
		iosys_map_clear(&db->lx_map);
		error = db->ops->vmap != NULL ? db->ops->vmap(db, &db->lx_map) : -EINVAL;
	}
	if (error != 0) {
		iosys_map_clear(map);
		return error;
	}
	db->lx_map_users++;
	*map = db->lx_map;
	return 0;
}

void
dma_buf_vunmap(struct dma_buf *db, struct iosys_map *map)
{
	dma_resv_assert_held(db->resv);
	if (WARN_ON(db->lx_map_users <= 0))
		return;
	db->lx_map_users--;
	if (db->lx_map_users == 0 && db->ops->vunmap != NULL)
		db->ops->vunmap(db, &db->lx_map);
	iosys_map_clear(map);
}
/* SPDX-SnippetEnd */

int
dma_buf_vmap_unlocked(struct dma_buf *db, struct iosys_map *map)
{
	int ret;

	dma_resv_lock(db->resv, NULL);
	ret = dma_buf_vmap(db, map);
	dma_resv_unlock(db->resv);
	return (ret);
}

void
dma_buf_vunmap_unlocked(struct dma_buf *db, struct iosys_map *map)
{
	dma_resv_lock(db->resv, NULL);
	dma_buf_vunmap(db, map);
	dma_resv_unlock(db->resv);
}
