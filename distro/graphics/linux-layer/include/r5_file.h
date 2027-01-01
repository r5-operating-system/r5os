/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Files as driver files know them (linux/fs.h, file.h, anon_inodes.h, poll.h,
 * seq_file.h, shmem_fs.h, folio_batch.h, uio.h, firmware.h, eventfd.h).
 *
 * To these drivers a "file" is an object with a count and a release function,
 * and a "shmem" file is memory in pages. None of it is a file of Haiku: no
 * program gets one, and the numbers below mean nothing outside the driver.
 */
#ifndef R5_FILE_H
#define R5_FILE_H


struct inode;
struct file;
struct vm_area_struct;
struct module;
struct kiocb;
struct iov_iter;
struct seq_file;

typedef unsigned int fmode_t;
typedef unsigned int __poll_t;

#define FMODE_READ	0x1u
#define FMODE_WRITE	0x2u

#define O_RDONLY	0x0u
#define O_WRONLY	0x1u
#define O_RDWR		0x2u
#define O_ACCMODE	0x3u
#define O_EXCL		0x80u
#define O_NONBLOCK	0x800u
#define O_LARGEFILE	0x8000u
#define O_CLOEXEC	0x80000u
#define force_o_largefile()	false

#define SEEK_SET	0
#define SEEK_CUR	1
#define SEEK_END	2

#define MAX_LFS_FILESIZE	((loff_t)LLONG_MAX)
#define MAX_RW_COUNT		(INT_MAX & PAGE_MASK)

/* the pages of a file */
struct address_space {
	struct inode* host;
	gfp_t lx_gfp;
	struct mutex lx_lock;		/* only for a page that is not there yet */
	struct xarray lx_pages;
	/* where programs see it; r5_mmap.c */
	struct rw_semaphore lx_areas_lock;
	struct rb_root_cached lx_areas;
};

struct inode {
	/* which device a file of it opens; R5's shell sets it */
	dev_t i_rdev;
	loff_t i_size;
	struct address_space* i_mapping;
	void* i_private;
	struct address_space i_data;
	atomic_t i_count;
};

struct poll_table_struct;
typedef struct poll_table_struct poll_table;

typedef void* fl_owner_t;
#define default_llseek	NULL

struct file_operations {
	struct module* owner;
	unsigned int fop_flags;
	loff_t (*llseek)(struct file* file, loff_t offset, int from);
	ssize_t (*read)(struct file* file, char __user* to, size_t size,
		loff_t* position);
	ssize_t (*write)(struct file* file, const char __user* from, size_t size,
		loff_t* position);
	ssize_t (*write_iter)(struct kiocb* call, struct iov_iter* from);
	__poll_t (*poll)(struct file* file, poll_table* table);
	long (*unlocked_ioctl)(struct file* file, unsigned int op,
		unsigned long data);
	long (*compat_ioctl)(struct file* file, unsigned int op,
		unsigned long data);
	int (*mmap)(struct file* file, struct vm_area_struct* area);
	unsigned long (*get_unmapped_area)(struct file* file, unsigned long address,
		unsigned long size, unsigned long offset, unsigned long flags);
	int (*open)(struct inode* inode, struct file* file);
	int (*flush)(struct file* file, void* owner);
	int (*release)(struct inode* inode, struct file* file);
	void (*show_fdinfo)(struct seq_file* text, struct file* file);
};

struct file {
	const struct file_operations* f_op;
	void* private_data;
	struct inode* f_inode;
	/* also its own one, until the driver gives it another */
	struct address_space* f_mapping;
	unsigned int f_flags;
	fmode_t f_mode;
	loff_t f_pos;
	atomic_long_t f_count;
	struct inode lx_inode;
	union {
		struct work_struct lx_work;
		struct rcu_head lx_rcu;
	};
};

#define MINORBITS	20
#define iminor(inode)		((unsigned int)(inode)->i_rdev & (BIT(MINORBITS) - 1))
#define old_encode_dev(device)	(device)
/* a driver stays loaded while it has files, so nobody counts its table */
#define fops_get(operations)	(operations)
#define replace_fops(file, operations) \
	((void)((file)->f_op = (operations)))
#define FOP_UNSIGNED_OFFSET	0x1u
/* the shell opens a device through its driver, not by a number */
#undef register_chrdev
#define register_chrdev(number, name, operations)	((void)(operations), 0)

int lx_files_init(void);
void lx_files_exit(void);

/* its release runs once, on another thread, after the last fput() */
struct file* anon_inode_getfile(const char* name,
	const struct file_operations* operations, void* data, int flags);
void fput(struct file* file);
/* waits until every file that was let go of is gone */
void flush_delayed_fput(void);
/* the file that "place" points to, or NULL when it is on its way out */
struct file* get_file_active(struct file** place);

/* the same with a number for it, or the error */
int anon_inode_getfd(const char* name, const struct file_operations* operations,
	void* data, int flags);

#define file_inode(file)	((file)->f_inode)
#define file_count(file)	atomic_long_read(&(file)->f_count)
#define i_size_read(inode)	READ_ONCE((inode)->i_size)
#define i_size_write(inode, size)	WRITE_ONCE((inode)->i_size, size)


static inline struct file*
get_file(struct file* file)
{
	atomic_long_inc(&file->f_count);
	return file;
}


/* #pragma mark - the one inode that a device has */

struct super_block {
	int lx_unused;
};

struct vfsmount {
	struct super_block* mnt_sb;
};

struct fs_context;

struct file_system_type {
	const char* name;
	struct module* owner;
	int (*init_fs_context)(struct fs_context* context);
	void (*kill_sb)(struct super_block* super);
};

struct inode* alloc_anon_inode(struct super_block* super);
void iput(struct inode* inode);
int simple_pin_fs(struct file_system_type* type, struct vfsmount** mount,
	int* count);
void simple_release_fs(struct vfsmount** mount, int* count);
#define init_pseudo(context, magic)	((void*)(context))
#define kill_anon_super			NULL


/* #pragma mark - numbers for files */

/*	R5 gives a program a token, never a number of these. The numbers exist so
	that the driver's own calls work: R5's shell calls the driver, takes the
	file from the number, and gives a token for it. They belong to a team. */

int get_unused_fd_flags(unsigned int flags);
void put_unused_fd(unsigned int number);
/* the number now has the caller's reference */
void fd_install(unsigned int number, struct file* file);
struct file* fget(unsigned int number);
/*	Haiku's kernel has a close_fd() too, and an add-on gets the kernel's. */
#define close_fd	lx_close_fd
int close_fd(unsigned int number);
/* the team is gone, and so are its numbers */
void lx_files_team_gone(int team);

struct fd {
	struct file* lx_file;
};

#define fd_file(f)	((f).lx_file)
#define fd_empty(f)	((f).lx_file == NULL)
#define fdget(number)	((struct fd) { fget(number) })


static inline void
fdput(struct fd f)
{
	if (f.lx_file != NULL)
		fput(f.lx_file);
}


DEFINE_CLASS(fd, struct fd, fdput(_T), fdget(number), int number)

/* a program that wants to be told has R5's own ways */
struct eventfd_ctx;
#define eventfd_ctx_fdget(number)	((struct eventfd_ctx*)ERR_PTR(-EBADF))
#define eventfd_ctx_put(context)	((void)(context))
#define eventfd_signal(context)		((void)(context))


/* #pragma mark - waiting for a file */

#define EPOLLIN		0x001u
#define EPOLLPRI	0x002u
#define EPOLLOUT	0x004u
#define EPOLLERR	0x008u
#define EPOLLHUP	0x010u
#define EPOLLRDNORM	0x040u
#define EPOLLWRNORM	0x100u

struct poll_table_struct {
	void (*_qproc)(struct file* file, wait_queue_head_t* queue,
		poll_table* table);
	__poll_t _key;
};


static inline void
poll_wait(struct file* file, wait_queue_head_t* queue, poll_table* table)
{
	if (table != NULL && table->_qproc != NULL)
		table->_qproc(file, queue, table);
}


/* #pragma mark - text */

/* a buffer of the caller; count == size when it did not fit */
struct seq_file {
	char* buf;
	size_t size;
	size_t count;
	void* private;
};

void seq_printf(struct seq_file* file, const char* format, ...) __printf(2, 3);
void seq_vprintf(struct seq_file* file, const char* format, va_list args);
int seq_write(struct seq_file* file, const void* data, size_t size);
#define seq_puts(file, text)	((void)seq_write(file, text, strlen(text)))
#define seq_putc(file, c) \
	((void)seq_write(file, &(const char) { (c) }, 1))
#define seq_has_overflowed(file)	((file)->count == (file)->size)

/* the position means nothing to the files of a driver */
static inline loff_t
noop_llseek(struct file* file, loff_t offset, int from)
{
	return file->f_pos;
}


ssize_t simple_read_from_buffer(void __user* to, size_t size, loff_t* position,
	const void* from, size_t available);


/* #pragma mark - pages of a file */

/*	Memory in pages that come, zeroed, when they are first asked for. They stay
	until shmem_truncate_range() or the end of the file; there is no swap. */

typedef struct { unsigned long lx_flags; } vma_flags_t;
#define mk_vma_flags(...)	((vma_flags_t) { 0 })
#define EMPTY_VMA_FLAGS		((vma_flags_t) { 0 })

struct file* shmem_file_setup(const char* name, loff_t size, vma_flags_t flags);
#define shmem_file_setup_with_mnt(mount, name, size, flags) \
	((void)(mount), shmem_file_setup(name, size, flags))
bool shmem_file(struct file* file);
/* with a reference for the caller */
struct folio* shmem_read_folio_gfp(struct address_space* mapping,
	unsigned long index, gfp_t flags);
/* "end" is the last byte; -1 is all there is */
void shmem_truncate_range(struct inode* inode, loff_t start, loff_t end);
ssize_t kernel_write(struct file* file, const void* from, size_t size,
	loff_t* position);

#define shmem_read_folio(mapping, index) \
	shmem_read_folio_gfp(mapping, index, mapping_gfp_mask(mapping))
#define shmem_read_mapping_page(mapping, index) \
	shmem_read_mapping_page_gfp(mapping, index, mapping_gfp_mask(mapping))


static inline struct page*
shmem_read_mapping_page_gfp(struct address_space* mapping, unsigned long index,
	gfp_t flags)
{
	struct folio* folio = shmem_read_folio_gfp(mapping, index, flags);
	return IS_ERR(folio) ? (struct page*)folio : &folio->page;
}


#define mapping_gfp_mask(mapping)	((mapping)->lx_gfp)
#define mapping_set_gfp_mask(mapping, flags)	((mapping)->lx_gfp = (flags))
#define mapping_gfp_constraint(mapping, flags)	((mapping)->lx_gfp & (flags))

/* what tells Linux which pages to write to disk first */
#define mapping_set_unevictable(mapping)	((void)(mapping))
#define mapping_clear_unevictable(mapping)	((void)(mapping))
#define set_page_dirty(page)		((void)(page))
#define mark_page_accessed(page)	((void)(page))
#define folio_mark_dirty(folio)		((void)(folio))
#define folio_mark_accessed(folio)	((void)(folio))
#define folio_mapped(folio)		((void)(folio), false)
#define folio_lock(folio)		((void)(folio))
#define folio_unlock(folio)		((void)(folio))
/* nothing is ever written to a disk */
#define folio_clear_dirty_for_io(folio)	((void)(folio), false)
#define folio_test_writeback(folio)	((void)(folio), false)
#define folio_set_reclaim(folio)	((void)(folio))
#define folio_clear_reclaim(folio)	((void)(folio))
#define folio_next_index(folio) \
	((folio)->page.index + folio_nr_pages(folio))
#define AOP_WRITEPAGE_ACTIVATE		0x80000

#define WB_SYNC_NONE		0
#define SWAP_CLUSTER_MAX	32
struct writeback_control {
	int sync_mode;
	long nr_to_write;
	loff_t range_start;
	loff_t range_end;
};
#define writeback_iter(mapping, control, folio, error) \
	((void)(mapping), (void)(control), (void)(folio), (void)(error), \
		(struct folio*)NULL)
#define folio_redirty_for_writepage(control, folio) \
	((void)(control), (void)(folio))
#define shmem_write_folio(folio)	((void)(folio), 0)

#define PAGEVEC_SIZE	31
struct folio_batch {
	unsigned char nr;
	struct folio* folios[PAGEVEC_SIZE];
};
#define folio_batch_init(batch)		((void)((batch)->nr = 0))
#define folio_batch_count(batch)	((unsigned int)(batch)->nr)
#define check_move_unevictable_folios(batch)	((void)(batch))
#define folio_file_page(folio, index) \
	folio_page(folio, (index) & (folio_nr_pages(folio) - 1))


/* how many more there is room for */
static inline unsigned int
folio_batch_add(struct folio_batch* batch, struct folio* folio)
{
	batch->folios[batch->nr++] = folio;
	return PAGEVEC_SIZE - batch->nr;
}


static inline void
__folio_batch_release(struct folio_batch* batch)
{
	while (batch->nr > 0)
		folio_put(batch->folios[--batch->nr]);
}


#define folio_batch_release(batch)	__folio_batch_release(batch)


/* #pragma mark - writing to one */

struct kiocb {
	struct file* ki_filp;
	loff_t ki_pos;
};

/* one piece of a program's memory, or of the kernel's */
struct iov_iter {
	const void __user* lx_user;
	const void* lx_kernel;
	size_t count;
};

#define ITER_SOURCE	1
#define EIOCBQUEUED	529
#define init_sync_kiocb(call, file) \
	((void)(*(call) = (struct kiocb) { .ki_filp = (file) }))
#define iov_iter_ubuf(iter, direction, pointer, size) \
	((void)(*(iter) = (struct iov_iter) { .lx_user = (pointer), \
		.count = (size) }))


/* #pragma mark - firmware */

struct firmware {
	size_t size;
	const u8* data;
};

struct device;
/* from data/firmware of the system, what a person put there first */
int request_firmware(const struct firmware** _firmware, const char* name,
	struct device* device);
void release_firmware(const struct firmware* firmware);
/* says nothing when it is not there */
int firmware_request_nowarn(const struct firmware** _firmware,
	const char* name, struct device* device);
#define request_firmware_direct(firmware, name, device) \
	firmware_request_nowarn(firmware, name, device)


#endif	/* R5_FILE_H */
