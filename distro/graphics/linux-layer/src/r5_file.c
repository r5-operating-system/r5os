/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The files of r5_file.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

/* a number that is taken, and maybe its file */
struct number {
	struct file* file;
	int team;
};

static DEFINE_XARRAY_ALLOC1(sNumbers);
/* files whose release did not run yet */
static atomic_t sLeaving = ATOMIC_INIT(0);
static DECLARE_WAIT_QUEUE_HEAD(sLeft);
static struct workqueue_struct* sReleaseQueue;

static const struct file_operations kMemoryFile;


/* #pragma mark - pages */


static void
inode_init(struct inode* inode, loff_t size)
{
	struct address_space* mapping = &inode->i_data;

	inode->i_size = size;
	inode->i_mapping = mapping;
	atomic_set(&inode->i_count, 1);
	mapping->host = inode;
	mapping->lx_gfp = GFP_KERNEL;
	mutex_init(&mapping->lx_lock);
	xa_init(&mapping->lx_pages);
	init_rwsem(&mapping->lx_areas_lock);
	mapping->lx_areas = RB_ROOT_CACHED;
}


static void
drop_pages(struct address_space* mapping, unsigned long first,
	unsigned long last)
{
	struct page* page;
	unsigned long index;

	/*	Nobody who finds a page here may be about to take a reference: that
		happens with the lock held. */
	xa_for_each_range(&mapping->lx_pages, index, page, first, last) {
		xa_erase(&mapping->lx_pages, index);
		page->mapping = NULL;
		put_page(page);
	}
}


static void
inode_uninit(struct inode* inode)
{
	WARN_ON(!RB_EMPTY_ROOT(&inode->i_data.lx_areas.rb_root));
	drop_pages(&inode->i_data, 0, ULONG_MAX);
	xa_destroy(&inode->i_data.lx_pages);
	mutex_destroy(&inode->i_data.lx_lock);
}


struct folio*
shmem_read_folio_gfp(struct address_space* mapping, unsigned long index,
	gfp_t flags)
{
	struct page* page;
	void* old;

	if (index >= DIV_ROUND_UP((u64)i_size_read(mapping->host), PAGE_SIZE))
		return ERR_PTR(-EINVAL);

	mutex_lock(&mapping->lx_lock);
	page = xa_load(&mapping->lx_pages, index);
	if (page != NULL)
		get_page(page);
	mutex_unlock(&mapping->lx_lock);
	if (page != NULL)
		return page_folio(page);

	/*	Without the lock: an allocation may ask a driver to give memory back,
		and the driver then empties a file, maybe this one. */
	page = alloc_pages(flags | __GFP_ZERO, 0);
	if (page == NULL)
		return ERR_PTR(-ENOMEM);
	page->mapping = mapping;
	page->index = index;
	/* one reference for the file, one for the caller */
	get_page(page);

	mutex_lock(&mapping->lx_lock);
	old = xa_cmpxchg(&mapping->lx_pages, index, NULL, page,
		flags & ~__GFP_DIRECT_RECLAIM);
	if (old != NULL && !xa_is_err(old))
		get_page(old);
	mutex_unlock(&mapping->lx_lock);
	if (old == NULL)
		return page_folio(page);

	page->mapping = NULL;
	put_page(page);
	put_page(page);
	return xa_is_err(old) ? ERR_PTR(xa_err(old)) : page_folio(old);
}


static void
clear_part(struct address_space* mapping, unsigned long index, size_t from,
	size_t to)
{
	struct page* page = xa_load(&mapping->lx_pages, index);
	if (page != NULL && from < to)
		memset((char*)page_address(page) + from, 0, to - from);
}


void
shmem_truncate_range(struct inode* inode, loff_t start, loff_t end)
{
	struct address_space* mapping = inode->i_mapping;
	/* the byte after the last one */
	u64 stop = end < 0 ? (u64)LLONG_MAX + 1 : (u64)end + 1;
	unsigned long first = DIV_ROUND_UP((u64)start, PAGE_SIZE);
	unsigned long last = stop >> PAGE_SHIFT;

	if (WARN_ON(start < 0) || (u64)start >= stop)
		return;

	mutex_lock(&mapping->lx_lock);
	if (first > last) {
		/* a part of one page */
		clear_part(mapping, last, offset_in_page(start), offset_in_page(stop));
	} else {
		if (offset_in_page(start) != 0)
			clear_part(mapping, first - 1, offset_in_page(start), PAGE_SIZE);
		clear_part(mapping, last, 0, offset_in_page(stop));
		if (first < last)
			drop_pages(mapping, first, last - 1);
	}
	mutex_unlock(&mapping->lx_lock);
}


static ssize_t
memory_write(struct kiocb* call, struct iov_iter* from)
{
	struct address_space* mapping = call->ki_filp->f_mapping;
	loff_t size = i_size_read(mapping->host);
	size_t left = min_t(u64, from->count, MAX_RW_COUNT);
	size_t done = 0;
	int error = 0;

	if (call->ki_pos < 0)
		return -EINVAL;
	/* a file does not grow */
	if (call->ki_pos >= size)
		return left == 0 ? 0 : -EFBIG;
	left = min_t(u64, left, size - call->ki_pos);

	while (left > 0) {
		size_t offset = offset_in_page(call->ki_pos);
		size_t part = min_t(size_t, PAGE_SIZE - offset, left);
		struct folio* folio = shmem_read_folio(mapping,
			call->ki_pos >> PAGE_SHIFT);
		char* to;

		if (IS_ERR(folio)) {
			error = PTR_ERR(folio);
			break;
		}
		to = (char*)page_address(&folio->page) + offset;
		if (from->lx_kernel != NULL)
			memcpy(to, (const char*)from->lx_kernel + done, part);
		else if (!lx_copy_from_user_or_keep(to,
				(const char __user*)from->lx_user + done, part)) {
			error = -EFAULT;
		}
		folio_put(folio);
		if (error != 0)
			break;
		call->ki_pos += part;
		done += part;
		left -= part;
	}
	from->count -= done;
	if (from->lx_kernel != NULL)
		from->lx_kernel = (const char*)from->lx_kernel + done;
	else
		from->lx_user = (const char __user*)from->lx_user + done;
	return done > 0 ? (ssize_t)done : error;
}


ssize_t
kernel_write(struct file* file, const void* from, size_t size, loff_t* position)
{
	struct kiocb call = { .ki_filp = file, .ki_pos = *position };
	struct iov_iter iter = { .lx_kernel = from, .count = size };
	ssize_t written;

	if (file->f_op->write_iter == NULL || (file->f_mode & FMODE_WRITE) == 0)
		return -EINVAL;
	written = file->f_op->write_iter(&call, &iter);
	if (written > 0)
		*position += written;
	return written;
}


/* #pragma mark - files */


static struct file*
file_create(const struct file_operations* operations, void* data,
	loff_t size, unsigned int flags)
{
	/* what FMODE_READ and FMODE_WRITE are for O_RDONLY, O_WRONLY and O_RDWR */
	fmode_t mode = (flags & O_ACCMODE) + 1;
	struct file* file = kzalloc(sizeof(struct file), GFP_KERNEL);

	if (file == NULL)
		return ERR_PTR(-ENOMEM);
	file->f_op = operations;
	file->private_data = data;
	file->f_flags = flags;
	file->f_mode = mode;
	atomic_long_set(&file->f_count, 1);
	inode_init(&file->lx_inode, size);
	file->f_inode = &file->lx_inode;
	file->f_mapping = file->lx_inode.i_mapping;
	return file;
}


struct file*
anon_inode_getfile(const char* name, const struct file_operations* operations,
	void* data, int flags)
{
	return file_create(operations, data, 0, flags);
}


int
anon_inode_getfd(const char* name, const struct file_operations* operations,
	void* data, int flags)
{
	struct file* file;
	int number = get_unused_fd_flags(flags);

	if (number < 0)
		return number;
	file = anon_inode_getfile(name, operations, data, flags);
	if (IS_ERR(file)) {
		put_unused_fd(number);
		return PTR_ERR(file);
	}
	fd_install(number, file);
	return number;
}


static const struct file_operations kMemoryFile = {
	.write_iter = memory_write,
};


struct file*
shmem_file_setup(const char* name, loff_t size, vma_flags_t flags)
{
	if (size < 0)
		return ERR_PTR(-EINVAL);
	return file_create(&kMemoryFile, NULL, size, O_RDWR);
}


bool
shmem_file(struct file* file)
{
	return file->f_op == &kMemoryFile;
}


static void
file_free(struct file* file)
{
	inode_uninit(&file->lx_inode);
	/* get_file_active() may still look at the count */
	kfree_rcu(file, lx_rcu);
}


static void
file_release(struct work_struct* work)
{
	struct file* file = container_of(work, struct file, lx_work);

	if (file->f_op->release != NULL)
		file->f_op->release(file->f_inode, file);
	file_free(file);
	if (atomic_dec_and_test(&sLeaving))
		wake_up_all(&sLeft);
}


void
fput(struct file* file)
{
	if (WARN_ON(file_count(file) <= 0)
			|| !atomic_long_dec_and_test(&file->f_count)) {
		return;
	}
	if (shmem_file(file)) {
		/* takes no lock of the driver, and the memory is wanted back */
		file_free(file);
		return;
	}

	/*	Linux never runs a release inside fput(), so the drivers let go of a
		file with locks held that its release takes. */
	atomic_inc(&sLeaving);
	INIT_WORK(&file->lx_work, file_release);
	queue_work(sReleaseQueue, &file->lx_work);
}


void
flush_delayed_fput(void)
{
	/* and sees what the releases did */
	wait_event(sLeft, atomic_read_acquire(&sLeaving) == 0);
}


struct file*
get_file_active(struct file** place)
{
	struct file* file;

	rcu_read_lock();
	file = READ_ONCE(*place);
	if (file != NULL && !atomic_long_inc_not_zero(&file->f_count))
		file = NULL;
	rcu_read_unlock();
	return file;
}


/* #pragma mark - inodes */


struct inode*
alloc_anon_inode(struct super_block* super)
{
	struct inode* inode = kzalloc(sizeof(struct inode), GFP_KERNEL);

	if (inode == NULL)
		return ERR_PTR(-ENOMEM);
	inode_init(inode, 0);
	return inode;
}


void
iput(struct inode* inode)
{
	if (inode == NULL || !atomic_dec_and_test(&inode->i_count))
		return;
	inode_uninit(inode);
	kfree(inode);
}


int
simple_pin_fs(struct file_system_type* type, struct vfsmount** mount,
	int* count)
{
	static struct super_block sSuper;
	static struct vfsmount sMount = { .mnt_sb = &sSuper };

	*mount = &sMount;
	(*count)++;
	return 0;
}


void
simple_release_fs(struct vfsmount** mount, int* count)
{
	if (--(*count) == 0)
		*mount = NULL;
}


/* #pragma mark - numbers */


int
get_unused_fd_flags(unsigned int flags)
{
	struct number* entry = kzalloc(sizeof(struct number), GFP_KERNEL);
	u32 number;
	int error;

	if (entry == NULL)
		return -ENOMEM;
	entry->team = current->tgid;
	error = xa_alloc(&sNumbers, &number, entry, xa_limit_31b, GFP_KERNEL);
	if (error != 0) {
		kfree(entry);
		return error;
	}
	return number;
}


/*	The entry, when it is this team's. With the lock of the table held. */
static struct number*
find_number(unsigned int number, int team)
{
	struct number* entry = xa_load(&sNumbers, number);
	return entry != NULL && entry->team == team ? entry : NULL;
}


void
fd_install(unsigned int number, struct file* file)
{
	struct number* entry;
	bool installed = false;

	xa_lock(&sNumbers);
	entry = find_number(number, current->tgid);
	if (entry != NULL && entry->file == NULL) {
		entry->file = file;
		installed = true;
	}
	xa_unlock(&sNumbers);
	if (WARN_ON(!installed))
		fput(file);
}


struct file*
fget(unsigned int number)
{
	struct number* entry;
	struct file* file = NULL;

	xa_lock(&sNumbers);
	entry = find_number(number, current->tgid);
	if (entry != NULL && entry->file != NULL)
		file = get_file(entry->file);
	xa_unlock(&sNumbers);
	return file;
}


int
close_fd(unsigned int number)
{
	struct number* entry;

	xa_lock(&sNumbers);
	entry = find_number(number, current->tgid);
	if (entry != NULL)
		__xa_erase(&sNumbers, number);
	xa_unlock(&sNumbers);
	if (entry == NULL)
		return -EBADF;
	if (entry->file != NULL)
		fput(entry->file);
	kfree(entry);
	return 0;
}


void
put_unused_fd(unsigned int number)
{
	WARN_ON(close_fd(number) != 0);
}


void
lx_files_team_gone(int team)
{
	struct number* entry;
	unsigned long number;

	xa_for_each(&sNumbers, number, entry) {
		/*	Nobody else removes it: the calls above are for the threads of
			the team, and it has none left. */
		// cppcheck-suppress uninitvar ; xa_for_each() sets "entry"
		if (entry->team != team)
			continue;
		xa_erase(&sNumbers, number);
		if (entry->file != NULL)
			fput(entry->file);
		kfree(entry);
	}
}


/* #pragma mark - text */


int
seq_write(struct seq_file* file, const void* data, size_t size)
{
	if (size >= file->size - file->count) {
		file->count = file->size;
		return -1;
	}
	memcpy(file->buf + file->count, data, size);
	file->count += size;
	return 0;
}


void
seq_vprintf(struct seq_file* file, const char* format, va_list args)
{
	size_t left = file->size - file->count;
	int length;

	if (left == 0)
		return;
	length = vsnprintf(file->buf + file->count, left, format, args);
	file->count += min_t(size_t, length, left);
}


void
seq_printf(struct seq_file* file, const char* format, ...)
{
	va_list args;

	va_start(args, format);
	seq_vprintf(file, format, args);
	va_end(args);
}


ssize_t
simple_read_from_buffer(void __user* to, size_t size, loff_t* position,
	const void* from, size_t available)
{
	loff_t start = *position;

	if (start < 0)
		return -EINVAL;
	if ((u64)start >= available || size == 0)
		return 0;
	size = min_t(size_t, size, available - start);
	if (copy_to_user(to, (const char*)from + start, size) != 0)
		return -EFAULT;
	*position = start + size;
	return size;
}


/* #pragma mark - firmware */


int
firmware_request_nowarn(const struct firmware** _firmware, const char* name,
	struct device* device)
{
	static const char* const kFolders[] = {
		"/boot/system/non-packaged/data/firmware/",
		"/boot/system/data/firmware/"
	};
	struct firmware* firmware;
	int error = -ENOENT;
	int i;

	*_firmware = NULL;
	if (name == NULL || name[0] == '\0' || strstr(name, "..") != NULL)
		return -EINVAL;
	firmware = kzalloc(sizeof(struct firmware), GFP_KERNEL);
	if (firmware == NULL)
		return -ENOMEM;
	for (i = 0; i < ARRAY_SIZE(kFolders); i++) {
		char* path = kasprintf(GFP_KERNEL, "%s%s", kFolders[i], name);
		void* data = NULL;

		if (path == NULL) {
			error = -ENOMEM;
			break;
		}
		error = lx_haiku_read_file(path, &data, &firmware->size);
		kfree(path);
		if (error == 0 && firmware->size > 0) {
			firmware->data = data;
			*_firmware = firmware;
			return 0;
		}
		if (error == 0) {
			lx_haiku_free(data);
			error = -EINVAL;
			break;
		}
		if (error != -ENOENT)
			break;
	}
	kfree(firmware);
	return error;
}


int
request_firmware(const struct firmware** _firmware, const char* name,
	struct device* device)
{
	int error = firmware_request_nowarn(_firmware, name, device);
	if (error != 0)
		dev_err(device, "firmware %s: error %d\n", name, error);
	return error;
}


void
release_firmware(const struct firmware* firmware)
{
	if (firmware == NULL)
		return;
	lx_haiku_free((void*)firmware->data);
	kfree(firmware);
}


/* #pragma mark - the layer */


int
lx_files_init(void)
{
	sReleaseQueue = alloc_workqueue("file release", WQ_UNBOUND, 0);
	return sReleaseQueue != NULL ? 0 : -ENOMEM;
}


void
lx_files_exit(void)
{
	struct number* entry;
	unsigned long number;

	/* what programs still see holds its file */
	lx_haiku_unmap_files();
	xa_for_each(&sNumbers, number, entry) {
		pr_warn("team %d left a file\n", entry->team);
		lx_files_team_gone(entry->team);
	}
	flush_delayed_fput();
	destroy_workqueue(sReleaseQueue);
	sReleaseQueue = NULL;
	rcu_barrier();
	xa_destroy(&sNumbers);
}
