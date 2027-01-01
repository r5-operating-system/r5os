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


/*	From FreeBSD's drm-kmod, linuxkpi/bsd/include/linux/dma-buf.h. Without the
	calls that Linux 7.3 no longer has, and with the names it has now. */

#ifndef _LINUX_DMA_BUF_H_
#define _LINUX_DMA_BUF_H_

#include <linux/dma-resv.h>

struct device;
struct dma_buf;
struct dma_buf_attachment;

struct dma_buf_export_info {
	const char *exp_name;
	struct module *owner;
	const struct dma_buf_ops *ops;
	size_t size;
	int flags;
	struct dma_resv *resv;
	void *priv;
};

#define DEFINE_DMA_BUF_EXPORT_INFO(a)	\
	struct dma_buf_export_info a = { .exp_name = KBUILD_MODNAME, \
					 .owner = THIS_MODULE }

struct dma_buf_ops {
	int (*attach)(struct dma_buf *, struct dma_buf_attachment *);

	void (*detach)(struct dma_buf *, struct dma_buf_attachment *);

	int (*pin)(struct dma_buf_attachment *attach);

	void (*unpin)(struct dma_buf_attachment *attach);

	struct sg_table * (*map_dma_buf)(struct dma_buf_attachment *,
						enum dma_data_direction);
	void (*unmap_dma_buf)(struct dma_buf_attachment *,
						struct sg_table *,
						enum dma_data_direction);
	void (*release)(struct dma_buf *);

	int (*begin_cpu_access)(struct dma_buf *, enum dma_data_direction);
	int (*end_cpu_access)(struct dma_buf *, enum dma_data_direction);

	int (*mmap)(struct dma_buf *, struct vm_area_struct *vma);

	int (*vmap)(struct dma_buf *dmabuf, struct iosys_map *map);
	void (*vunmap)(struct dma_buf *dmabuf, struct iosys_map *map);
};

struct dma_buf {
	size_t size;
	struct file *file;
	/* protected by the lock of resv, as are the mappings below */
	struct list_head attachments;
	const struct dma_buf_ops *ops;
	int lx_map_users;
	struct iosys_map lx_map;	/* the CPU's mapping, while it has users */
	const char *exp_name;
	struct module *owner;
	void *priv;
	struct dma_resv *resv;
	struct dma_resv own_resv;	/* used when the exporter has none */
};

struct dma_buf_attachment {
	struct dma_buf *dmabuf;
	struct device *dev;
	struct list_head node;
	bool peer2peer;
	const struct dma_buf_attach_ops *importer_ops;
	void *importer_priv;
	void *priv;
};

struct dma_buf_attach_ops {
	bool allow_peer2peer;
	void (*invalidate_mappings)(struct dma_buf_attachment *attach);
};

static inline void
get_dma_buf(struct dma_buf *dmabuf)
{
	get_file(dmabuf->file);
}

static inline bool
dma_buf_is_dynamic(struct dma_buf *dmabuf)
{
	return (!!dmabuf->ops->pin);
}

/* the importer is told when the buffer moves, so it need not stay in place */
static inline bool
dma_buf_attachment_is_dynamic(struct dma_buf_attachment *dba)
{
	return (dba->importer_ops != NULL);
}

struct dma_buf_attachment *dma_buf_attach(struct dma_buf *db,
    struct device *dev);
struct dma_buf_attachment *dma_buf_dynamic_attach(struct dma_buf *db,
    struct device *dev, const struct dma_buf_attach_ops *ops, void *priv);
void dma_buf_detach(struct dma_buf *db, struct dma_buf_attachment *dba);
int dma_buf_pin(struct dma_buf_attachment *dba);
void dma_buf_unpin(struct dma_buf_attachment *dba);
struct sg_table *dma_buf_map_attachment(struct dma_buf_attachment *dba,
    enum dma_data_direction dir);
struct sg_table *
dma_buf_map_attachment_unlocked(struct dma_buf_attachment *dba,
  enum dma_data_direction dir);
void dma_buf_unmap_attachment(struct dma_buf_attachment *dba,
    struct sg_table *sg, enum dma_data_direction dir);
void dma_buf_unmap_attachment_unlocked(struct dma_buf_attachment *dba,
  struct sg_table *sgt, enum dma_data_direction dir);
void dma_buf_invalidate_mappings(struct dma_buf *db);
int dma_buf_begin_cpu_access(struct dma_buf *db, enum dma_data_direction dir);
int dma_buf_end_cpu_access(struct dma_buf *db, enum dma_data_direction dir);
int dma_buf_vmap(struct dma_buf *db, struct iosys_map *map);
void dma_buf_vunmap(struct dma_buf *db, struct iosys_map *map);
int dma_buf_vmap_unlocked(struct dma_buf *db, struct iosys_map *map);
void dma_buf_vunmap_unlocked(struct dma_buf *db, struct iosys_map *map);
int dma_buf_fd(struct dma_buf *db, int flags);
#define dma_buf_fd_install(db, fd)	fd_install(fd, (db)->file)
struct dma_buf *dma_buf_get(int fd);
void dma_buf_put(struct dma_buf *db);
struct dma_buf *dma_buf_export(const struct dma_buf_export_info *exp_info);

#endif /* _LINUX_DMA_BUF_H_ */
