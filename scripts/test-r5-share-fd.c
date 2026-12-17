/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the stand-in fds of the R5 DRM library (#5642): a stand-in
 * is the read end of a pipe of its own, and its row is found by the pipe's
 * (st_dev, st_ino), not by the fd number. Built by test-r5-share-fd.sh
 * with R5_HOST_TEST; includes r5_translate.c to reach the table.
 */

#include "r5_translate.c"

#include <poll.h>
#include <sys/resource.h>


static int gChecks;
static int gFailed;

#define CHECK(x) do { \
	gChecks++; \
	if (!(x)) { \
		fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
		gFailed++; \
	} \
} while (0)


/* The fake kernel: a buffer export, a query of syncobj kSyncobj and a
 * buffer free; every other call is ENOSYS (r5_device_key() is then 0). */
enum { kSyncobj = 5, kExportBytes = 65536 };
static int gExports;

int
r5_host_ioctl(int fd, unsigned long op, void *buf, size_t bytes)
{
	(void)fd;
	(void)bytes;
	switch (op) {
		case R5_GPU_BO_EXPORT: {
			r5_gpu_bo_export *call = buf;
			call->bytes = kExportBytes;
			memset(call->token, 0x40 + ++gExports, sizeof(call->token));
			return 0;
		}
		case R5_GPU_SYNCOBJ_QUERY: {
			r5_gpu_syncobj *call = buf;
			if (call->handle != kSyncobj)
				return -EINVAL;
			call->point = 0;
			return 0;
		}
		case R5_GPU_BO_FREE:
			return 0;
	}
	return -ENOSYS;
}


/* A stand-in with an import row, as app_server makes one. No device call. */
static int
stand_in(uint32_t *id)
{
	uint8_t token[R5_GPU_SHARE_TOKEN_BYTES];
	int fd = -1;
	memset(token, 0x5a, sizeof(token));
	if (r5_drm_token_to_fd(-1, token, 1, &fd, id) != 0)
		return -1;
	return fd;
}


/* The id of fd's row, 0 for none. */
static uint32_t
row_id(int fd)
{
	r5_share_fd *row;
	uint32_t id = 0;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(fd);
	if (row != NULL)
		id = row->id;
	pthread_mutex_unlock(&sShareLock);
	return id;
}


/* 1 when fd is a stand-in with a row (export rows have no id). */
static int
has_fd_row(int fd)
{
	int found;
	pthread_mutex_lock(&sShareLock);
	found = r5_share_fd_find(fd) != NULL;
	pthread_mutex_unlock(&sShareLock);
	return found;
}


static int
has_row(uint32_t id)
{
	int found = 0;
	int i;
	pthread_mutex_lock(&sShareLock);
	for (i = 0; i < R5_SHARE_FDS; i++) {
		if (sShareFds[i].state != R5_FD_FREE && sShareFds[i].id == id)
			found = 1;
	}
	pthread_mutex_unlock(&sShareLock);
	return found;
}


static int
used_rows(void)
{
	int used = 0;
	int i;
	pthread_mutex_lock(&sShareLock);
	for (i = 0; i < R5_SHARE_FDS; i++)
		used += sShareFds[i].state != R5_FD_FREE;
	pthread_mutex_unlock(&sShareLock);
	return used;
}


static void
sweep(void)
{
	pthread_mutex_lock(&sShareLock);
	r5_share_sweep();
	pthread_mutex_unlock(&sShareLock);
}


static int
open_fds(void)
{
	int count = 0;
	int fd;
	for (fd = 0; fd < 1024; fd++)
		count += fcntl(fd, F_GETFD) != -1;
	return count;
}


/* The app closes a stand-in and gets the number back for /dev/null. */
static void
test_reopen_dev_null(void)
{
	uint32_t id;
	int fd = stand_in(&id);
	int null;
	CHECK(fd >= 0 && row_id(fd) == id);
	close(fd);
	null = open("/dev/null", O_RDONLY);
	CHECK(null >= 0);
	if (null != fd) {
		CHECK(dup2(null, fd) == fd);
		close(null);
	}
	CHECK(row_id(fd) == 0);
	close(fd);
	/* So is a pipe of the program's own on that number. */
	{
		int ends[2];
		CHECK(pipe(ends) == 0);
		CHECK(dup2(ends[0], fd) == fd);
		CHECK(row_id(fd) == 0);
		close(fd);
		close(ends[0]);
		close(ends[1]);
	}
	sweep();
	CHECK(!has_row(id));
	printf("ok reopen /dev/null\n");
}


/* dup() of one stand-in onto the number of another that was closed: the
 * lookup finds the row of the one it is a copy of. A plain dup() finds its
 * row too. */
static void
test_dup(void)
{
	uint32_t idA;
	uint32_t idB;
	int a = stand_in(&idA);
	int b = stand_in(&idB);
	int c;
	CHECK(a >= 0 && b >= 0 && idA != idB);
	close(a);
	CHECK(dup2(b, a) == a);
	CHECK(row_id(a) == idB);
	c = dup(b);
	CHECK(c >= 0 && row_id(c) == idB);
	/* Mesa's os_dupfd_cloexec(). */
	{
		int d = fcntl(b, F_DUPFD_CLOEXEC, 0);
		CHECK(d >= 0 && row_id(d) == idB);
		close(d);
	}
	/* A's row is gone once nothing holds its pipe. */
	sweep();
	CHECK(!has_row(idA) && has_row(idB));
	close(a);
	close(b);
	close(c);
	printf("ok dup\n");
}


/* The row lives while any read end is open, and goes with the last one,
 * write end and all. */
static void
test_last_close(void)
{
	uint32_t id;
	int before;
	int fd;
	int copy;
	int writer = -1;
	int i;
	/* Rows of the tests above whose stand-ins are closed still hold their
	 * write ends. */
	sweep();
	before = open_fds();
	fd = stand_in(&id);
	copy = dup(fd);
	CHECK(fd >= 0 && copy >= 0);
	pthread_mutex_lock(&sShareLock);
	for (i = 0; i < R5_SHARE_FDS; i++) {
		if (sShareFds[i].state != R5_FD_FREE && sShareFds[i].id == id)
			writer = sShareFds[i].writer;
	}
	pthread_mutex_unlock(&sShareLock);
	CHECK(writer >= 0 && fcntl(writer, F_GETFD) == FD_CLOEXEC);
	/* The write end stands for nothing. */
	CHECK(row_id(writer) == 0);
	close(fd);
	sweep();
	CHECK(has_row(id) && row_id(copy) == id);
	close(copy);
	sweep();
	CHECK(!has_row(id));
	CHECK(fcntl(writer, F_GETFD) == -1 && errno == EBADF);
	CHECK(open_fds() == before);
	printf("ok last close\n");
}


/* poll() on a stand-in is ready at once, as on /dev/null, and stays so once
 * the library has freed its row. */
static void
test_poll(void)
{
	uint32_t id;
	int fd = stand_in(&id);
	struct pollfd p;
	p.fd = fd;
	p.events = POLLIN;
	p.revents = 0;
	CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLIN) != 0);
	/* A sync file, which Mesa polls. */
	{
		int32_t sync = -1;
		CHECK(r5_drm_sync_file_new(-1, 0, &sync) == 0 && sync >= 0);
		CHECK(r5_drm_sync_file_check(sync) == 0);
		p.fd = sync;
		p.revents = 0;
		CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLIN) != 0);
		/* The library drops its copy; a dup() the app kept finds nothing. */
		{
			int kept = dup(sync);
			r5_drm_sync_file_drop(sync);
			CHECK(r5_drm_sync_file_check(kept) != 0 && errno == EINVAL);
			p.fd = kept;
			p.revents = 0;
			CHECK(poll(&p, 1, 0) == 1);
			close(kept);
		}
	}
	close(fd);
	printf("ok poll\n");
}


/* A full table refuses a new stand-in without leaking an fd, and closed
 * stand-ins make room again. */
static void
test_full(void)
{
	int fds[R5_SHARE_FDS];
	uint32_t id;
	int before;
	int i;
	sweep();
	CHECK(used_rows() == 0);
	before = open_fds();
	for (i = 0; i < R5_SHARE_FDS; i++) {
		fds[i] = stand_in(&id);
		CHECK(fds[i] >= 0);
	}
	{
		uint8_t token[R5_GPU_SHARE_TOKEN_BYTES] = { 0 };
		int fd = -1;
		CHECK(r5_drm_token_to_fd(-1, token, 1, &fd, &id) == r5_neg(ENOMEM));
	}
	CHECK(open_fds() == before + 2 * R5_SHARE_FDS);
	close(fds[7]);
	CHECK((fds[7] = stand_in(&id)) >= 0 && row_id(fds[7]) == id);
	for (i = 0; i < R5_SHARE_FDS; i++)
		close(fds[i]);
	sweep();
	CHECK(used_rows() == 0 && open_fds() == before);
	printf("ok full table\n");
}


/* The read end is close-on-exec only when the caller asks (DRM_CLOEXEC);
 * the library's write end always is. */
static void
test_cloexec(void)
{
	r5_stand_in in;
	CHECK(r5_share_local_fd(DRM_CLOEXEC, &in) == 0);
	CHECK(fcntl(in.fd, F_GETFD) == FD_CLOEXEC);
	CHECK(fcntl(in.writer, F_GETFD) == FD_CLOEXEC);
	r5_share_local_close(&in);
	CHECK(r5_share_local_fd(0, &in) == 0);
	CHECK(fcntl(in.fd, F_GETFD) == 0);
	CHECK(fcntl(in.writer, F_GETFD) == FD_CLOEXEC);
	r5_share_local_close(&in);
	printf("ok close-on-exec\n");
}


/* PRIME_HANDLE_TO_FD: a stand-in for the export, found by a dup() of it;
 * the token is taken once. GEM_CLOSE of the handle ends a second export. */
static void
test_prime_export(void)
{
	struct drm_prime_handle prime;
	struct drm_gem_close gem;
	uint8_t token[R5_GPU_SHARE_TOKEN_BYTES];
	uint8_t expect[R5_GPU_SHARE_TOKEN_BYTES];
	uint32_t id = 0;
	int copy;
	memset(&prime, 0, sizeof(prime));
	prime.handle = 3;
	prime.flags = 0;
	CHECK(r5_prime_export(9, &prime) == 0 && prime.fd >= 0);
	CHECK(fcntl(prime.fd, F_GETFD) == 0);
	copy = dup(prime.fd);
	close(prime.fd);
	memset(expect, 0x40 + gExports, sizeof(expect));
	CHECK(r5_drm_fd_to_token(copy, token, &id) == 0 && id != 0);
	CHECK(memcmp(token, expect, sizeof(token)) == 0);
	/* One use. */
	CHECK(r5_drm_fd_to_token(copy, token, &id) == r5_neg(EINVAL));
	close(copy);

	prime.flags = DRM_CLOEXEC;
	CHECK(r5_prime_export(9, &prime) == 0 && prime.fd >= 0);
	CHECK(fcntl(prime.fd, F_GETFD) == FD_CLOEXEC);
	CHECK(has_fd_row(prime.fd) && used_rows() == 1);
	memset(&gem, 0, sizeof(gem));
	gem.handle = 3;
	CHECK(r5_gem_close(9, &gem) == 0);
	CHECK(r5_drm_fd_to_token(prime.fd, token, &id) == r5_neg(EINVAL));
	CHECK(used_rows() == 0);
	close(prime.fd);
	printf("ok prime export\n");
}


/* An opaque syncobj fd comes back as its handle on the same file, also
 * through a dup(); an unknown handle makes no stand-in and leaks no fd. */
static void
test_opaque_syncobj(void)
{
	int32_t out = -1;
	uint32_t handle = 0;
	int before;
	int copy;
	sweep();
	before = open_fds();
	CHECK(r5_sync_export_opaque(9, kSyncobj, &out) == 0 && out >= 0);
	copy = dup(out);
	close(out);
	CHECK(r5_sync_import_opaque(9, copy, &handle) == 0 && handle == kSyncobj);
	/* Another file is no match. */
	CHECK(r5_sync_import_opaque(8, copy, &handle) != 0 && errno == EINVAL);
	close(copy);
	CHECK(r5_sync_export_opaque(9, 900, &out) != 0 && errno == EINVAL);
	sweep();
	CHECK(open_fds() == before);
	printf("ok opaque syncobj\n");
}


/* At the fd limit a new stand-in first frees the closed ones, whose write
 * ends still hold numbers, and tries again. */
static void
test_emfile(void)
{
	struct rlimit old;
	struct rlimit low;
	int fillers[64];
	int filled = 0;
	int fds[4];
	int top = 0;
	uint32_t id;
	int fd;
	int i;
	sweep();
	for (i = 0; i < 4; i++)
		CHECK((fds[i] = stand_in(&id)) >= 0);
	for (fd = 0; fd < 1024; fd++) {
		if (fcntl(fd, F_GETFD) != -1)
			top = fd;
	}
	for (i = 0; i < 4; i++)
		close(fds[i]);
	CHECK(used_rows() == 4);
	CHECK(getrlimit(RLIMIT_NOFILE, &old) == 0);
	low = old;
	low.rlim_cur = (rlim_t)top + 1;
	CHECK(setrlimit(RLIMIT_NOFILE, &low) == 0);
	/* Every free number under the limit taken. */
	while (filled < 64 && (fd = open("/dev/null", O_RDONLY)) >= 0)
		fillers[filled++] = fd;
	CHECK(errno == EMFILE);
	/* Without the sweep there is no room for a pipe. */
	{
		int ends[2];
		CHECK(pipe2(ends, O_CLOEXEC) != 0 && errno == EMFILE);
	}
	CHECK((fd = stand_in(&id)) >= 0 && row_id(fd) == id);
	CHECK(used_rows() == 1);
	close(fd);
	for (i = 0; i < filled; i++)
		close(fillers[i]);
	CHECK(setrlimit(RLIMIT_NOFILE, &old) == 0);
	sweep();
	printf("ok fd limit\n");
}


int
main(void)
{
	test_reopen_dev_null();
	test_dup();
	test_last_close();
	test_poll();
	test_full();
	test_cloexec();
	test_prime_export();
	test_opaque_syncobj();
	test_emfile();
	if (gFailed != 0) {
		printf("FAIL %d of %d checks\n", gFailed, gChecks);
		return 1;
	}
	printf("PASS %d checks\n", gChecks);
	return 0;
}
