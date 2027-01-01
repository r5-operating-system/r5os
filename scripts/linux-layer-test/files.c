/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tests of files, of their pages and of a program's memory.
 */


#include <linux/sync_file.h>

#include "test.h"

#define USER(offset)	((void __user*)(TEST_USER_BASE + (offset)))
/* the last byte that can be read, and written */
#define END_OF_READ	(3 * PAGE_SIZE)
#define END_OF_WRITE	(2 * PAGE_SIZE)


/* #pragma mark - a program's memory */


void
test_user_memory(void)
{
	struct { u32 a; u32 b; u32 c; } known;
	char buffer[64];
	char* copy;
	u32 number;
	u64 big = 0;
	int i;

	for (i = 0; i < END_OF_READ; i++)
		*host_user(i) = 'a' + i % 26;

	CHECK(access_ok(USER(0), 100) && !access_ok(buffer, 1));
	CHECK(!access_ok(USER(0), ~0ul) && access_ok(USER(0), 0));

	CHECK(copy_from_user(buffer, USER(26), 26) == 0 && buffer[25] == 'z');
	/* nothing of what was in the buffer is left when it fails */
	memset(buffer, 'X', sizeof(buffer));
	CHECK(copy_from_user(buffer, USER(END_OF_READ - 10), 20) == 20);
	for (i = 0; i < 20; i++)
		CHECK(buffer[i] == 0);
	CHECK(buffer[20] == 'X');
	/* an address of the kernel is not a program's */
	CHECK(copy_from_user(buffer, &known, 4) == 4);
	CHECK(copy_to_user((void __user*)&known, buffer, 4) == 4);
	CHECK(put_user(5u, &known.a) == -EFAULT);
	CHECK(copy_to_user(USER(END_OF_WRITE), buffer, 1) == 1);
	host_expect_warnings(2);
	CHECK(copy_from_user(buffer, USER(0), 1ul << 32) == 1ul << 32);
	CHECK(copy_to_user(USER(0), buffer, 1ul << 32) == 1ul << 32);

	CHECK(put_user(0x11223344u, (u32 __user*)USER(8)) == 0);
	CHECK(get_user(number, (u32 __user*)USER(8)) == 0 && number == 0x11223344u);
	CHECK(get_user(big, (u8 __user*)USER(8)) == 0 && big == 0x44);
	CHECK(get_user(number, (u32 __user*)USER(END_OF_READ - 2)) == -EFAULT);
	CHECK(number == 0);
	CHECK(__copy_from_user_inatomic(buffer, USER(0), 8) == 8);

	*host_user(300) = 'x';
	*host_user(1000) = 'x';
	CHECK(clear_user(USER(301), 699) == 0);
	CHECK(*host_user(300) == 'x' && *host_user(1000) == 'x');
	CHECK(check_zeroed_user(USER(301), 699) == 1);
	CHECK(check_zeroed_user(USER(301), 700) == 0);
	CHECK(check_zeroed_user(USER(300), 10) == 0);
	CHECK(check_zeroed_user(USER(END_OF_READ), 1) == -EFAULT);
	CHECK(clear_user(USER(END_OF_WRITE), 4) == 4);

	/* text: with room, exactly full, and without its end */
	memcpy(host_user(100), "hello", 6);
	CHECK(strncpy_from_user(buffer, USER(100), 64) == 5);
	CHECK(strcmp(buffer, "hello") == 0);
	CHECK(strncpy_from_user(buffer, USER(100), 3) == 3);
	CHECK(strncpy_from_user(buffer, USER(END_OF_READ - 4), 8) == -EFAULT);
	copy = strndup_user(USER(100), 6);
	CHECK(!IS_ERR(copy) && strcmp(copy, "hello") == 0);
	kfree(copy);
	CHECK(strndup_user(USER(100), 5) == ERR_PTR(-EINVAL));
	CHECK(strndup_user(USER(100), 0) == ERR_PTR(-EINVAL));

	copy = memdup_user_nul(USER(100), 4);
	CHECK(!IS_ERR(copy) && strcmp(copy, "hell") == 0);
	kfree(copy);
	copy = memdup_user(USER(100), 5);
	CHECK(!IS_ERR(copy) && memcmp(copy, "hello", 5) == 0);
	kfree(copy);
	CHECK(memdup_user(USER(END_OF_READ - 1), 2) == ERR_PTR(-EFAULT));
	CHECK(memdup_user(buffer, 2) == ERR_PTR(-EFAULT));
	/* nothing, from nowhere: a program that passes an empty list */
	copy = memdup_user(NULL, 0);
	CHECK(!IS_ERR(copy));
	kfree(copy);
	/* the product does not fit in 64 bits */
	CHECK(memdup_array_user(USER(0), 1ul << 62, 8) == ERR_PTR(-ENOMEM));

	/* a program that is older, as old, and newer than the driver */
	for (i = 0; i < 4; i++)
		((u32*)host_user(200))[i] = i + 1;
	memset(&known, 0xff, sizeof(known));
	CHECK(copy_struct_from_user(&known, sizeof(known), USER(200), 8) == 0);
	CHECK(known.a == 1 && known.b == 2 && known.c == 0);
	CHECK(copy_struct_from_user(&known, sizeof(known), USER(200), 12) == 0);
	CHECK(known.c == 3);
	CHECK(copy_struct_from_user(&known, sizeof(known), USER(200), 16) == -E2BIG);
	((u32*)host_user(200))[3] = 0;
	CHECK(copy_struct_from_user(&known, sizeof(known), USER(200), 16) == 0);
}


/* #pragma mark - files */


static DEFINE_MUTEX(sHeld);
static int sReleased;
static void* sReleasedData;


static int
test_release(struct inode* inode, struct file* file)
{
	/* whoever let go of it may still hold this */
	mutex_lock(&sHeld);
	CHECK(inode == file_inode(file));
	sReleasedData = file->private_data;
	sReleased++;
	mutex_unlock(&sHeld);
	return 0;
}


static const struct file_operations kTestFile = {
	.release = test_release,
};
static const struct file_operations kPlainFile = {};

static struct file* sActive;
static int sGone;


static int
active_release(struct inode* inode, struct file* file)
{
	cmpxchg(&sActive, file, NULL);
	__atomic_add_fetch(&sGone, 1, __ATOMIC_SEQ_CST);
	return 0;
}


static const struct file_operations kActiveFile = {
	.release = active_release,
};


/* all threads use one file, made again whenever it has gone */
static int
active_thread(void* data)
{
	int made = 0;
	int i;

	for (i = 0; i < 3000; i++) {
		struct file* file = get_file_active(&sActive);
		struct file* old;

		if (file == NULL) {
			file = anon_inode_getfile("active", &kActiveFile, NULL, O_RDWR);
			if (IS_ERR(file))
				break;
			made++;
			old = cmpxchg(&sActive, NULL, file);
			if (old != NULL)
				cond_resched();
		}
		CHECK(file_count(file) > 0 && file->f_op == &kActiveFile);
		fput(file);
	}
	return made;
}


static wait_queue_head_t* sPolled;


static void
polled(struct file* file, wait_queue_head_t* queue, poll_table* table)
{
	sPolled = queue;
}


void
test_files(void)
{
	static DECLARE_WAIT_QUEUE_HEAD(sQueue);
	static struct file_system_type sType = { .name = "test" };
	poll_table table = { ._qproc = polled };
	struct vfsmount* mount = NULL;
	struct inode* inode;
	struct file* file;
	char text[16];
	struct seq_file seq = { .buf = text, .size = sizeof(text) };
	loff_t position = 0;
	int mounts = 0;
	int data, made;

	sReleased = 0;
	sGone = 0;
	sPolled = NULL;
	file = anon_inode_getfile("test", &kTestFile, &data, O_RDWR | O_CLOEXEC);
	CHECK(!IS_ERR(file) && file->private_data == &data);
	CHECK(file->f_mode == (FMODE_READ | FMODE_WRITE));
	CHECK(file->f_mapping == file_inode(file)->i_mapping);
	CHECK(file->f_mapping->host == file_inode(file));
	CHECK(get_file(file) == file && file_count(file) == 2);
	fput(file);
	CHECK(sReleased == 0);

	/* the release needs the lock, and does not run in fput() */
	mutex_lock(&sHeld);
	fput(file);
	msleep(20);
	CHECK(sReleased == 0);
	mutex_unlock(&sHeld);
	flush_delayed_fput();
	CHECK(sReleased == 1 && sReleasedData == &data);

	file = anon_inode_getfile("read", &kPlainFile, NULL, O_RDONLY);
	CHECK(!IS_ERR(file) && file->f_mode == FMODE_READ);
	fput(file);
	file = anon_inode_getfile("write", &kPlainFile, NULL, O_WRONLY);
	CHECK(!IS_ERR(file) && file->f_mode == FMODE_WRITE);
	CHECK(kernel_write(file, "a", 1, &position) == -EINVAL);

	poll_wait(file, &sQueue, NULL);
	CHECK(sPolled == NULL);
	poll_wait(file, &sQueue, &table);
	CHECK(sPolled == &sQueue);
	fput(file);

	made = run_threads(8, active_thread);
	flush_delayed_fput();
	CHECK(made > 0 && sGone == made && sActive == NULL);

	CHECK(simple_pin_fs(&sType, &mount, &mounts) == 0);
	inode = alloc_anon_inode(mount->mnt_sb);
	CHECK(!IS_ERR(inode) && inode->i_mapping->host == inode);
	iput(inode);
	iput(NULL);
	simple_release_fs(&mount, &mounts);
	CHECK(mount == NULL && mounts == 0);

	seq_printf(&seq, "%d,", 12);
	seq_puts(&seq, "abc");
	seq_putc(&seq, 'd');
	// cppcheck-suppress uninitvar ; "seq" writes in "text"
	CHECK(seq.count == 7 && memcmp(text, "12,abcd", 7) == 0);
	CHECK(!seq_has_overflowed(&seq));
	seq_printf(&seq, "%s", "too long for it");
	CHECK(seq_has_overflowed(&seq));
	seq_puts(&seq, "");
	seq_printf(&seq, "x");
	CHECK(seq_has_overflowed(&seq));

	memcpy(host_user(0), "??????????", 10);
	position = 2;
	CHECK(simple_read_from_buffer(USER(0), 3, &position, "abcdefg", 7) == 3);
	CHECK(position == 5 && memcmp(host_user(0), "cde?", 4) == 0);
	CHECK(simple_read_from_buffer(USER(0), 9, &position, "abcdefg", 7) == 2);
	CHECK(simple_read_from_buffer(USER(0), 9, &position, "abcdefg", 7) == 0);
	position = 0;
	CHECK(simple_read_from_buffer(USER(END_OF_WRITE), 1, &position, "a", 1)
		== -EFAULT);
	CHECK(position == 0);
	position = -1;
	CHECK(simple_read_from_buffer(USER(0), 1, &position, "a", 1) == -EINVAL);
}


/* #pragma mark - numbers */


static int sNumber;
static struct file* sFile;


static void
number_owner(void)
{
	int second;

	sNumber = get_unused_fd_flags(O_CLOEXEC);
	CHECK(sNumber > 0);
	/* taken, but without a file */
	CHECK(fget(sNumber) == NULL);
	fd_install(sNumber, sFile);
	CHECK(file_count(sFile) == 1);
	{
		CLASS(fd, f)(sNumber);
		CHECK(!fd_empty(f) && fd_file(f) == sFile && file_count(sFile) == 2);
	}
	CHECK(file_count(sFile) == 1);

	second = get_unused_fd_flags(0);
	CHECK(second > 0 && second != sNumber);
	put_unused_fd(second);
	CHECK(fget(second) == NULL && fget(0) == NULL && fget(~0u) == NULL);
	CHECK(close_fd(second) == -EBADF);
}


static void
number_stranger(void)
{
	CLASS(fd, f)(sNumber);
	CHECK(fd_empty(f) && close_fd(sNumber) == -EBADF);
}


static void
number_fence(void)
{
	struct dma_fence* fence = dma_fence_get_stub();
	struct sync_file* sync = sync_file_create(fence);
	struct dma_fence* found;
	int number = get_unused_fd_flags(O_CLOEXEC);

	CHECK(sync != NULL && number > 0);
	fd_install(number, sync->file);
	found = sync_file_get_fence(number);
	CHECK(found == fence);
	dma_fence_put(found);
	CHECK(close_fd(number) == 0 && sync_file_get_fence(number) == NULL);
	/* a file of another kind */
	CHECK(sync_file_get_fence(sNumber) == NULL);
	/* both at once */
	number = anon_inode_getfd("both", &kPlainFile, NULL, O_CLOEXEC);
	CHECK(number > 0 && number != sNumber);
	{
		CLASS(fd, f)(number);
		CHECK(!fd_empty(f) && fd_file(f)->f_op == &kPlainFile);
	}
	CHECK(close_fd(number) == 0);
	dma_fence_put(fence);
}


void
test_file_numbers(void)
{
	int released = sReleased;

	sFile = anon_inode_getfile("test", &kTestFile, NULL, 0);
	CHECK(!IS_ERR(sFile));
	host_in_team(100, number_owner);
	host_in_team(101, number_stranger);
	host_in_team(100, number_fence);
	lx_files_team_gone(101);
	flush_delayed_fput();
	CHECK(sReleased == released);
	/* the program ended without closing it */
	lx_files_team_gone(100);
	flush_delayed_fput();
	CHECK(sReleased == released + 1);
	host_in_team(100, number_stranger);
}


/* #pragma mark - pages of files */


static u8
byte_at(struct file* file, loff_t offset)
{
	struct page* page = shmem_read_mapping_page(file->f_mapping,
		offset >> PAGE_SHIFT);
	u8 value;

	if (IS_ERR(page)) {
		CHECK(!"a page");
		return 0;
	}
	value = ((u8*)page_address(page))[offset_in_page(offset)];
	put_page(page);
	return value;
}


void
test_file_pages(void)
{
	const loff_t size = 5 * PAGE_SIZE + 100;
	unsigned long before = host_frames_used();
	struct file* file = shmem_file_setup("test", size, mk_vma_flags(0));
	struct address_space* mapping = file->f_mapping;
	struct folio_batch batch;
	struct folio* folio;
	struct folio* same;
	struct kiocb call;
	struct iov_iter iter;
	char* data = kmalloc(2 * PAGE_SIZE, GFP_KERNEL);
	loff_t position;
	int i;

	CHECK(!IS_ERR(file) && shmem_file(file) && data != NULL);
	CHECK(i_size_read(file_inode(file)) == size);
	CHECK(shmem_file_setup("bad", -1, EMPTY_VMA_FLAGS) == ERR_PTR(-EINVAL));
	CHECK(host_frames_used() == before);

	/* a page comes when it is asked for, zeroed, and stays the same one */
	folio = shmem_read_folio(mapping, 5);
	CHECK(!IS_ERR(folio) && folio->page.index == 5);
	CHECK(folio->page.mapping == mapping);
	CHECK(host_frames_used() == before + 1 && byte_at(file, size - 1) == 0);
	same = shmem_read_folio(mapping, 5);
	CHECK(same == folio && page_count(&folio->page) == 3);
	folio_batch_init(&batch);
	CHECK(folio_batch_add(&batch, same) == PAGEVEC_SIZE - 1);
	CHECK(folio_batch_count(&batch) == 1);
	__folio_batch_release(&batch);
	CHECK(folio_batch_count(&batch) == 0 && page_count(&folio->page) == 2);
	CHECK(shmem_read_folio(mapping, 6) == ERR_PTR(-EINVAL));

	/* a page in use outlives the file's own use of it */
	((char*)page_address(&folio->page))[7] = 7;
	shmem_truncate_range(file_inode(file), 0, -1);
	CHECK(host_frames_used() == before + 1);
	CHECK(((char*)page_address(&folio->page))[7] == 7);
	CHECK(folio->page.mapping == NULL);
	folio_put(folio);
	CHECK(host_frames_used() == before);
	CHECK(byte_at(file, 5 * PAGE_SIZE + 7) == 0);

	/* over three pages, from the kernel */
	for (i = 0; i < 2 * PAGE_SIZE; i++)
		data[i] = 1 + i % 100;
	position = PAGE_SIZE - 10;
	CHECK(kernel_write(file, data, 2 * PAGE_SIZE, &position) == 2 * PAGE_SIZE);
	CHECK(position == 3 * PAGE_SIZE - 10);
	CHECK(byte_at(file, PAGE_SIZE - 11) == 0);
	for (i = 0; i < 2 * PAGE_SIZE; i += 9)
		CHECK(byte_at(file, PAGE_SIZE - 10 + i) == 1 + i % 100);
	CHECK(byte_at(file, position) == 0);
	/* it does not grow */
	position = size - 4;
	CHECK(kernel_write(file, data, 10, &position) == 4 && position == size);
	CHECK(kernel_write(file, data, 10, &position) == -EFBIG);
	position = -5;
	CHECK(kernel_write(file, data, 10, &position) == -EINVAL);

	/* from a program */
	memset(host_user(0), 'u', END_OF_READ);
	init_sync_kiocb(&call, file);
	call.ki_pos = 100;
	iov_iter_ubuf(&iter, ITER_SOURCE, USER(1), 5000);
	CHECK(file->f_op->write_iter(&call, &iter) == 5000);
	CHECK(call.ki_pos == 5100 && iter.count == 0);
	CHECK(byte_at(file, 99) == 0 && byte_at(file, 100) == 'u');
	CHECK(byte_at(file, 5099) == 'u' && byte_at(file, 5100) != 'u');
	/* its memory ends halfway; the whole pages before that are written */
	call.ki_pos = 0;
	iov_iter_ubuf(&iter, ITER_SOURCE, USER(END_OF_READ - PAGE_SIZE - 5), 9000);
	CHECK(file->f_op->write_iter(&call, &iter) == PAGE_SIZE);
	CHECK(file->f_op->write_iter(&call, &iter) == -EFAULT);
	iov_iter_ubuf(&iter, ITER_SOURCE, data, 5);
	CHECK(file->f_op->write_iter(&call, &iter) == -EFAULT);

	/* a part goes: from the middle of a page to the middle of another */
	memset(data, 'k', 2 * PAGE_SIZE);
	for (position = 0; position < 4 * PAGE_SIZE; )
		CHECK(kernel_write(file, data, PAGE_SIZE, &position) == PAGE_SIZE);
	i = host_frames_used();
	shmem_truncate_range(file_inode(file), 50, 2 * PAGE_SIZE + 9);
	CHECK(host_frames_used() == i - 1);
	CHECK(byte_at(file, 49) == 'k' && byte_at(file, 50) == 0);
	CHECK(byte_at(file, PAGE_SIZE - 1) == 0 && byte_at(file, PAGE_SIZE) == 0);
	CHECK(byte_at(file, 2 * PAGE_SIZE + 9) == 0);
	CHECK(byte_at(file, 2 * PAGE_SIZE + 10) == 'k');
	shmem_truncate_range(file_inode(file), 3 * PAGE_SIZE + 5,
		3 * PAGE_SIZE + 6);
	CHECK(byte_at(file, 3 * PAGE_SIZE + 4) == 'k');
	CHECK(byte_at(file, 3 * PAGE_SIZE + 5) == 0);
	CHECK(byte_at(file, 3 * PAGE_SIZE + 6) == 0);
	CHECK(byte_at(file, 3 * PAGE_SIZE + 7) == 'k');

	/* no memory left */
	shmem_truncate_range(file_inode(file), 0, -1);
	host_allow_frames(host_frames_used());
	folio = shmem_read_folio_gfp(mapping, 0,
		mapping_gfp_constraint(mapping, ~__GFP_RECLAIM) | __GFP_NOWARN);
	CHECK(folio == ERR_PTR(-ENOMEM));
	host_allow_frames(~0ul);

	kfree(data);
	fput(file);
	CHECK(host_frames_used() == before);
}


static struct file* sCrowdFile;


/* some fill the file, some empty it */
static int
pages_thread(void* data)
{
	long index = (long)data;
	int i;

	for (i = 0; i < 4000; i++) {
		struct folio* folio;
		u32* value;

		if (index == 0 && i % 8 == 0) {
			shmem_truncate_range(file_inode(sCrowdFile), 0, -1);
			continue;
		}
		folio = shmem_read_folio(sCrowdFile->f_mapping, i % 16);
		if (IS_ERR(folio)) {
			CHECK(!"a page");
			break;
		}
		/* never one that was given back: those are full of 0xdd */
		value = page_address(&folio->page);
		CHECK(atomic_inc_return((atomic_t*)value) > 0);
		folio_put(folio);
	}
	return 0;
}


static unsigned long
crowd_count(struct shrinker* shrinker, struct shrink_control* control)
{
	return 1;
}


static unsigned long
crowd_scan(struct shrinker* shrinker, struct shrink_control* control)
{
	shmem_truncate_range(file_inode(sCrowdFile), 0, -1);
	return 1;
}


void
test_file_pages_crowd(void)
{
	unsigned long before = host_frames_used();
	struct shrinker* shrinker = shrinker_alloc(0, "crowd");
	struct folio* folio;
	int i;

	sCrowdFile = shmem_file_setup("crowd", 64 * PAGE_SIZE, EMPTY_VMA_FLAGS);
	CHECK(!IS_ERR(sCrowdFile) && shrinker != NULL);
	run_threads(8, pages_thread);

	/* asking for a page empties the same file, when memory is short */
	shmem_truncate_range(file_inode(sCrowdFile), 0, -1);
	shrinker->count_objects = crowd_count;
	shrinker->scan_objects = crowd_scan;
	shrinker_register(shrinker);
	host_allow_frames(host_frames_used() + 4);
	for (i = 0; i < 64; i++) {
		folio = shmem_read_folio(sCrowdFile->f_mapping, i);
		CHECK(!IS_ERR(folio));
		if (!IS_ERR(folio))
			folio_put(folio);
	}
	host_allow_frames(~0ul);
	shrinker_free(shrinker);
	fput(sCrowdFile);
	CHECK(host_frames_used() == before);
}


/* #pragma mark - the rest */


void
test_firmware(void)
{
	const struct firmware* firmware;

	CHECK(request_firmware(&firmware, "i915/both.bin", NULL) == 0);
	CHECK(firmware->size == 3 && memcmp(firmware->data, "own", 3) == 0);
	release_firmware(firmware);
	CHECK(request_firmware(&firmware, "i915/one.bin", NULL) == 0);
	release_firmware(firmware);
	release_firmware(NULL);
	CHECK(firmware_request_nowarn(&firmware, "i915/none.bin", NULL) == -ENOENT);
	CHECK(firmware == NULL);
	CHECK(firmware_request_nowarn(&firmware, "i915/bad.bin", NULL) == -EIO);
	/* there, but not on the list; not the contents of the list; and the same in
	   the first folder only */
	CHECK(firmware_request_nowarn(&firmware, "i915/stranger.bin", NULL)
		== -ENOENT);
	CHECK(firmware_request_nowarn(&firmware, "i915/other.bin", NULL) == -EINVAL);
	CHECK(firmware == NULL);
	CHECK(request_firmware(&firmware, "i915/old.bin", NULL) == 0);
	CHECK(firmware->size == 3 && memcmp(firmware->data, "own", 3) == 0);
	release_firmware(firmware);
	CHECK(firmware_request_nowarn(&firmware, "i915/empty.bin", NULL) == -EINVAL);
	CHECK(firmware_request_nowarn(&firmware, "../secret", NULL) == -EINVAL);
	CHECK(firmware_request_nowarn(&firmware, "", NULL) == -EINVAL);
}


struct old {
	struct list_head link;
	int number;
};

struct walk {
	struct list_lru* lru;
	struct old* olds;
	struct list_head gone;
	int calls;
	int order[16];
};


static enum lru_status
walk_old(struct list_head* item, struct list_lru_one* list, void* data)
{
	struct old* old = container_of(item, struct old, link);
	struct walk* walk = data;

	walk->order[walk->calls++] = old->number;
	switch (old->number) {
		case 0:
			list_lru_isolate(list, item);
			return LRU_REMOVED;
		case 1:
			return LRU_ROTATE;
		case 2:
			list_lru_isolate_move(list, item, &walk->gone);
			spin_unlock(&walk->lru->lx_lock);
			/* meanwhile another thread uses the next one */
			list_lru_del(walk->lru, &walk->olds[3].link, 0, NULL);
			list_lru_add(walk->lru, &walk->olds[3].link, 0, NULL);
			return LRU_REMOVED_RETRY;
		case 4:
			return LRU_STOP;
	}
	return LRU_SKIP;
}


void
test_lru(void)
{
	struct list_lru lru;
	struct old olds[6];
	struct walk walk = { .lru = &lru, .olds = olds };
	unsigned long count = 4;
	int i;

	CHECK(list_lru_init(&lru) == 0);
	INIT_LIST_HEAD(&walk.gone);
	for (i = 0; i < 6; i++) {
		olds[i].number = i;
		INIT_LIST_HEAD(&olds[i].link);
		CHECK(list_lru_add(&lru, &olds[i].link, 0, NULL));
		CHECK(!list_lru_add(&lru, &olds[i].link, 0, NULL));
	}
	CHECK(list_lru_count(&lru) == 6);
	/* 0 and 2 go, 1 and 3 go to the end, and it stops at 4 */
	CHECK(list_lru_walk_node(&lru, 0, walk_old, &walk, &count) == 2);
	CHECK(count == 0 && walk.calls == 4 && list_lru_count(&lru) == 4);
	CHECK(walk.gone.next == &olds[2].link && walk.order[3] == 4);
	CHECK(list_lru_walk(&lru, walk_old, &walk, LONG_MAX) == 0);
	CHECK(walk.calls == 5 && walk.order[4] == 4);
	CHECK(list_lru_del(&lru, &olds[4].link, 0, NULL));
	CHECK(!list_lru_del(&lru, &olds[4].link, 0, NULL));
	/* 5 1 3, and 1 again as it is last once more */
	count = 4;
	CHECK(list_lru_walk_node(&lru, 0, walk_old, &walk, &count) == 0);
	CHECK(walk.order[5] == 5 && walk.order[6] == 1
		&& walk.order[7] == 3 && walk.order[8] == 1);
	list_lru_del(&lru, &olds[1].link, 0, NULL);
	list_lru_del(&lru, &olds[3].link, 0, NULL);
	list_lru_del(&lru, &olds[5].link, 0, NULL);
	CHECK(list_lru_count(&lru) == 0);
	list_lru_destroy(&lru);
}
