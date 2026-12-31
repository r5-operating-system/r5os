/**
 * Copyright (c) 2005-2007 Yura Pakhuchiy
 * Copyright (c) 2005 Yuval Fledel
 * Copyright (c) 2006-2009 Szabolcs Szakacsits
 * Copyright (c) 2007-2021 Jean-Pierre Andre
 * Copyright (c) 2009 Erik Larsson
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program (in the main directory of the NTFS-3G
 * distribution in the file COPYING); if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */
#include "lowntfs.h"

#include <stdlib.h>
#include <errno.h>

#include "libntfs/dir.h"
#include "libntfs/reparse.h"
#include "libntfs/misc.h"


#define DISABLE_PLUGINS
#define KERNELPERMS 1
#define INODE(ino) ino
#define ntfs_allowed_dir_access(...) (1) /* permissions checks done elsewhere */

#define set_archive(ni) (ni)->flags |= FILE_ATTR_ARCHIVE


static const char ntfs_bad_reparse[] = "unsupported reparse tag 0x%08lx";
	 /* exact length of target text, without the terminator */
#define ntfs_bad_reparse_lth (sizeof(ntfs_bad_reparse) + 2)

static const char ghostformat[] = ".ghost-ntfs-3g-%020llu";
#define GHOSTLTH 40 /* max length of a ghost file name - see ghostformat */


static void
set_fuse_error(int *err)
{
	if (!*err)
		*err = errno;
}

static void
ntfs_fuse_update_times(ntfs_inode *ni, ntfs_time_update_flags mask)
{
#ifdef __HAIKU__
	mask &= ~NTFS_UPDATE_ATIME;
#else
	if (ctx->atime == ATIME_DISABLED)
		mask &= ~NTFS_UPDATE_ATIME;
	else if (ctx->atime == ATIME_RELATIVE && mask == NTFS_UPDATE_ATIME &&
			(sle64_to_cpu(ni->last_access_time)
				>= sle64_to_cpu(ni->last_data_change_time)) &&
			(sle64_to_cpu(ni->last_access_time)
				>= sle64_to_cpu(ni->last_mft_change_time)))
		return;
#endif
	ntfs_inode_update_times(ni, mask);
}


static BOOL ntfs_fuse_fill_security_context(struct lowntfs_context *ctx,
			struct SECURITY_CONTEXT *scx)
{
	const struct fuse_ctx *fusecontext;

	scx->vol = ctx->vol;
	scx->mapping[MAPUSERS] = NULL;
	scx->mapping[MAPGROUPS] = NULL;
	scx->pseccache = NULL;
	scx->uid = 0;
	scx->gid = 0;
	scx->tid = 0;
	scx->umask = 0;
	return (scx->mapping[MAPUSERS] != (struct MAPPING*)NULL);
}


u64
ntfs_fuse_inode_lookup(struct lowntfs_context *ctx, u64 parent, const char *name)
{
	u64 ino = (u64)-1;
	u64 inum;
	ntfs_inode *dir_ni;

	/* Open target directory. */
	dir_ni = ntfs_inode_open(ctx->vol, INODE(parent));
	if (dir_ni) {
		/* Lookup file */
		inum = ntfs_inode_lookup_by_mbsname(dir_ni, name);
			/* never return inodes 0 and 1 */
		if (MREF(inum) <= 1) {
			inum = (u64)-1;
			errno = ENOENT;
		}
		if (ntfs_inode_close(dir_ni)
			|| (inum == (u64)-1))
			ino = (u64)-1;
		else
			ino = MREF(inum);
	}
	return (ino);
}


int
ntfs_fuse_getstat(struct lowntfs_context *ctx, struct SECURITY_CONTEXT *scx,
	ntfs_inode *ni, struct stat *stbuf)
{
	int res = 0;
	ntfs_attr *na;
	BOOL withusermapping;

	memset(stbuf, 0, sizeof(struct stat));
	withusermapping = scx && (scx->mapping[MAPUSERS] != (struct MAPPING*)NULL);
	stbuf->st_nlink = le16_to_cpu(ni->mrec->link_count);
	if (ctx->posix_nlink
		&& !(ni->flags & FILE_ATTR_REPARSE_POINT))
		stbuf->st_nlink = ntfs_dir_link_cnt(ni);
	if ((ni->mrec->flags & MFT_RECORD_IS_DIRECTORY)
		|| (ni->flags & FILE_ATTR_REPARSE_POINT)) {
		if (ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
			const plugin_operations_t *ops;
			REPARSE_POINT *reparse;

			res = CALL_REPARSE_PLUGIN(ni, getattr, stbuf);
			if (!res) {
				apply_umask(stbuf);
			} else {
				stbuf->st_size = ntfs_bad_reparse_lth;
				stbuf->st_blocks =
					(ni->allocated_size + 511) >> 9;
				stbuf->st_mode = S_IFLNK;
				res = 0;
			}
			goto ok;
#else /* DISABLE_PLUGINS */
			char *target;

			errno = 0;
			target = ntfs_make_symlink(ni, ctx->abs_mnt_point);
				/*
				 * If the reparse point is not a valid
				 * directory junction, and there is no error
				 * we still display as a symlink
				 */
			if (target || (errno == EOPNOTSUPP)) {
				if (target)
					stbuf->st_size = strlen(target);
				else
					stbuf->st_size = ntfs_bad_reparse_lth;
				stbuf->st_blocks =
					(ni->allocated_size + 511) >> 9;
				stbuf->st_nlink =
					le16_to_cpu(ni->mrec->link_count);
				stbuf->st_mode = S_IFLNK;
				free(target);
			} else {
				res = -errno;
				goto exit;
			}
#endif /* DISABLE_PLUGINS */
		} else {
			/* Directory. */
			stbuf->st_mode = S_IFDIR | (0777 & ~ctx->dmask);
			/* get index size, if not known */
			if (!test_nino_flag(ni, KnownSize)) {
				na = ntfs_attr_open(ni, AT_INDEX_ALLOCATION,
						NTFS_INDEX_I30, 4);
				if (na) {
					ni->data_size = na->data_size;
					ni->allocated_size = na->allocated_size;
					set_nino_flag(ni, KnownSize);
					ntfs_attr_close(na);
				}
			}
			stbuf->st_size = ni->data_size;
			stbuf->st_blocks = ni->allocated_size >> 9;
			if (!ctx->posix_nlink)
				stbuf->st_nlink = 1;	/* Make find(1) work */
		}
	} else {
		/* Regular or Interix (INTX) file. */
		stbuf->st_mode = S_IFREG;
		stbuf->st_size = ni->data_size;
#ifdef HAVE_SETXATTR	/* extended attributes interface required */
		/*
		 * return data size rounded to next 512 byte boundary for
		 * encrypted files to include padding required for decryption
		 * also include 2 bytes for padding info
		*/
		if (ctx->efs_raw
			&& (ni->flags & FILE_ATTR_ENCRYPTED)
			&& ni->data_size)
			stbuf->st_size = ((ni->data_size + 511) & ~511) + 2;
#endif /* HAVE_SETXATTR */
		/*
		 * Temporary fix to make ActiveSync work via Samba 3.0.
		 * See more on the ntfs-3g-devel list.
		 */
		stbuf->st_blocks = (ni->allocated_size + 511) >> 9;
		if (ni->flags & FILE_ATTR_SYSTEM) {
			na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
			if (!na) {
				stbuf->st_ino = ni->mft_no;
				goto nodata;
			}
			/* Check whether it's Interix FIFO or socket. */
			if (!(ni->flags & FILE_ATTR_HIDDEN)) {
				/* FIFO. */
				if (na->data_size == 0)
					stbuf->st_mode = S_IFIFO;
				/* Socket link. */
				if (na->data_size == 1)
					stbuf->st_mode = S_IFSOCK;
			}
			/*
			 * Check whether it's Interix symbolic link, block or
			 * character device.
			 */
			if ((u64)na->data_size <= sizeof(INTX_FILE_TYPES)
					+ sizeof(ntfschar) * PATH_MAX
				&& (u64)na->data_size >
					sizeof(INTX_FILE_TYPES)) {
				INTX_FILE *intx_file;

				intx_file =
					(INTX_FILE*)ntfs_malloc(na->data_size);
				if (!intx_file) {
					res = -errno;
					ntfs_attr_close(na);
					goto exit;
				}
				if (ntfs_attr_pread(na, 0, na->data_size,
						intx_file) != na->data_size) {
					res = -errno;
					free(intx_file);
					ntfs_attr_close(na);
					goto exit;
				}
				if (intx_file->magic == INTX_BLOCK_DEVICE &&
						na->data_size == (s64)offsetof(
						INTX_FILE, device_end)) {
					stbuf->st_mode = S_IFBLK;
					stbuf->st_rdev = makedev(le64_to_cpu(
							intx_file->major),
							le64_to_cpu(
							intx_file->minor));
				}
				if (intx_file->magic == INTX_CHARACTER_DEVICE &&
						na->data_size == (s64)offsetof(
						INTX_FILE, device_end)) {
					stbuf->st_mode = S_IFCHR;
					stbuf->st_rdev = makedev(le64_to_cpu(
							intx_file->major),
							le64_to_cpu(
							intx_file->minor));
				}
				if (intx_file->magic == INTX_SYMBOLIC_LINK) {
					char *target = NULL;
					int len;

					/* st_size should be set to length of
					 * symlink target as multibyte string */
					len = ntfs_ucstombs(
							intx_file->target,
							(na->data_size -
								offsetof(INTX_FILE,
									 target)) /
								   sizeof(ntfschar),
								 &target, 0);
					if (len < 0) {
						res = -errno;
						free(intx_file);
						ntfs_attr_close(na);
						goto exit;
					}
					free(target);
					stbuf->st_mode = S_IFLNK;
					stbuf->st_size = len;
				}
				free(intx_file);
			}
			ntfs_attr_close(na);
		}
		stbuf->st_mode |= (0777 & ~ctx->fmask);
	}
#ifndef DISABLE_PLUGINS
ok:
#endif /* DISABLE_PLUGINS */
	if (withusermapping) {
		ntfs_get_owner_mode(scx,ni,stbuf);
	} else {
#ifndef __HAIKU__
		stbuf->st_uid = ctx->uid;
		stbuf->st_gid = ctx->gid;
#endif
	}
	if (S_ISLNK(stbuf->st_mode))
		stbuf->st_mode |= 0777;
nodata :
	stbuf->st_ino = ni->mft_no;
#ifdef HAVE_STRUCT_STAT_ST_ATIMESPEC
	stbuf->st_atimespec = ntfs2timespec(ni->last_access_time);
	stbuf->st_ctimespec = ntfs2timespec(ni->last_mft_change_time);
	stbuf->st_mtimespec = ntfs2timespec(ni->last_data_change_time);
#elif defined(HAVE_STRUCT_STAT_ST_ATIM)
	stbuf->st_atim = ntfs2timespec(ni->last_access_time);
	stbuf->st_ctim = ntfs2timespec(ni->last_mft_change_time);
	stbuf->st_mtim = ntfs2timespec(ni->last_data_change_time);
#elif defined(HAVE_STRUCT_STAT_ST_ATIMENSEC)
	{
	struct timespec ts;

	ts = ntfs2timespec(ni->last_access_time);
	stbuf->st_atime = ts.tv_sec;
	stbuf->st_atimensec = ts.tv_nsec;
	ts = ntfs2timespec(ni->last_mft_change_time);
	stbuf->st_ctime = ts.tv_sec;
	stbuf->st_ctimensec = ts.tv_nsec;
	ts = ntfs2timespec(ni->last_data_change_time);
	stbuf->st_mtime = ts.tv_sec;
	stbuf->st_mtimensec = ts.tv_nsec;
	}
#else
#warning "No known way to set nanoseconds in struct stat !"
	{
	struct timespec ts;

	ts = ntfs2timespec(ni->last_access_time);
	stbuf->st_atime = ts.tv_sec;
	ts = ntfs2timespec(ni->last_mft_change_time);
	stbuf->st_ctime = ts.tv_sec;
	ts = ntfs2timespec(ni->last_data_change_time);
	stbuf->st_mtime = ts.tv_sec;
	}
#endif
#ifdef __HAIKU__
	stbuf->st_crtim = ntfs2timespec(ni->creation_time);
#endif
exit:
	return (res);
}


int
ntfs_fuse_readlink(struct lowntfs_context* ctx, u64 ino, void* buffer, size_t* bufferSize)
{
	ntfs_inode *ni = NULL;
	ntfs_attr *na = NULL;
	INTX_FILE *intx_file = NULL;
	char *buf = (char*)NULL;
	int res = 0;

	/* Get inode. */
	ni = ntfs_inode_open(ctx->vol, INODE(ino));
	if (!ni) {
		res = -errno;
		goto exit;
	}
		/*
		 * Reparse point : analyze as a junction point
		 */
	if (ni->flags & FILE_ATTR_REPARSE_POINT) {
		REPARSE_POINT *reparse;
		le32 tag;
		int lth;
#ifndef DISABLE_PLUGINS
		const plugin_operations_t *ops;

		res = CALL_REPARSE_PLUGIN(ni, readlink, &buf);
			/* plugin missing or reparse tag failing the check */
		if (res && ((errno == ELIBACC) || (errno == EINVAL)))
			errno = EOPNOTSUPP;
#else /* DISABLE_PLUGINS */
		errno = 0;
		res = 0;
		buf = ntfs_make_symlink(ni, ctx->abs_mnt_point);
#endif /* DISABLE_PLUGINS */
		if (!buf && (errno == EOPNOTSUPP)) {
			buf = (char*)malloc(ntfs_bad_reparse_lth + 1);
			if (buf) {
				reparse = ntfs_get_reparse_point(ni);
				if (reparse) {
					tag = reparse->reparse_tag;
					free(reparse);
				} else
					tag = const_cpu_to_le32(0);
				lth = snprintf(buf, ntfs_bad_reparse_lth + 1,
						ntfs_bad_reparse,
						(long)le32_to_cpu(tag));
				res = 0;
				if (lth != ntfs_bad_reparse_lth) {
					free(buf);
					buf = (char*)NULL;
				}
			}
		}
		if (!buf)
			res = -errno;
		goto exit;
	}
	/* Sanity checks. */
	if (!(ni->flags & FILE_ATTR_SYSTEM)) {
		res = -EINVAL;
		goto exit;
	}
	na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
	if (!na) {
		res = -errno;
		goto exit;
	}
	if ((size_t)na->data_size <= sizeof(INTX_FILE_TYPES)) {
		res = -EINVAL;
		goto exit;
	}
	if ((size_t)na->data_size > sizeof(INTX_FILE_TYPES) +
			sizeof(ntfschar) * PATH_MAX) {
		res = -ENAMETOOLONG;
		goto exit;
	}
	/* Receive file content. */
	intx_file = (INTX_FILE*)ntfs_malloc(na->data_size);
	if (!intx_file) {
		res = -errno;
		goto exit;
	}
	if (ntfs_attr_pread(na, 0, na->data_size, intx_file) != na->data_size) {
		res = -errno;
		goto exit;
	}
	/* Sanity check. */
	if (intx_file->magic != INTX_SYMBOLIC_LINK) {
		res = -EINVAL;
		goto exit;
	}
	/* Convert link from unicode to local encoding. */
	if (ntfs_ucstombs(intx_file->target, (na->data_size -
			offsetof(INTX_FILE, target)) / sizeof(ntfschar),
			&buf, 0) < 0) {
		res = -errno;
		goto exit;
	}
exit:
	if (intx_file)
		free(intx_file);
	if (na)
		ntfs_attr_close(na);
	ntfs_inode_close(ni);

#ifdef __HAIKU__
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/* There is no target, and errno did not say why. */
	if (!buf && !res)
		res = -EIO;
	// SPDX-SnippetEnd
	if (buf && !res) {
		strlcpy(buffer, buf, *bufferSize);
		*bufferSize = strlen(buf);
			// Indicate the actual length of the link.
	}
#endif

	free(buf);
	return res;
}


int
ntfs_fuse_read(ntfs_inode* ni, off_t offset, char* buf, size_t size)
{
	ntfs_attr *na = NULL;
	int res;
	s64 total = 0;
	s64 max_read;

	if (!size) {
		res = 0;
		goto exit;
	}

	if (ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
		const plugin_operations_t *ops;
		REPARSE_POINT *reparse;
		struct open_file *of;

		of = (struct open_file*)(long)fi->fh;
		res = CALL_REPARSE_PLUGIN(ni, read, buf, size, offset, &of->fi);
		if (res >= 0) {
			goto stamps;
		}
#else /* DISABLE_PLUGINS */
		errno = EOPNOTSUPP;
		res = errno;
#endif /* DISABLE_PLUGINS */
		goto exit;
	}
	na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
	if (!na) {
		res = errno;
		goto exit;
	}
	max_read = na->data_size;
#ifdef HAVE_SETXATTR	/* extended attributes interface required */
	/* limit reads at next 512 byte boundary for encrypted attributes */
	if (ctx->efs_raw
		&& max_read
		&& (na->data_flags & ATTR_IS_ENCRYPTED)
		&& NAttrNonResident(na)) {
		max_read = ((na->data_size+511) & ~511) + 2;
	}
#endif /* HAVE_SETXATTR */
	if (offset + (off_t)size > max_read) {
		if (max_read < offset)
			goto ok;
		size = max_read - offset;
	}
	while (size > 0) {
		s64 ret = ntfs_attr_pread(na, offset, size, buf + total);
		if (ret != (s64)size)
			ntfs_log_perror("ntfs_attr_pread error reading inode %lld at "
				"offset %lld: %lld <> %lld", (long long)ni->mft_no,
				(long long)offset, (long long)size, (long long)ret);
		if (ret <= 0 || ret > (s64)size) {
			res = (ret < 0) ? errno : EIO;
			goto exit;
		}
		size -= ret;
		offset += ret;
		total += ret;
	}
ok:
	res = total;
#ifndef DISABLE_PLUGINS
stamps :
#endif /* DISABLE_PLUGINS */
	ntfs_fuse_update_times(ni, NTFS_UPDATE_ATIME);
exit:
	if (na)
		ntfs_attr_close(na);
	return res;
}

int
ntfs_fuse_write(struct lowntfs_context* ctx, ntfs_inode* ni, const char *buf,
	size_t size, off_t offset)
{
	ntfs_attr *na = NULL;
	int res, total = 0;

	if (ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
		const plugin_operations_t *ops;
		REPARSE_POINT *reparse;
		struct open_file *of;

		of = (struct open_file*)(long)fi->fh;
		res = CALL_REPARSE_PLUGIN(ni, write, buf, size, offset,
								&of->fi);
		if (res >= 0) {
			goto stamps;
		}
#else /* DISABLE_PLUGINS */
		res = EOPNOTSUPP;
		errno = EOPNOTSUPP;
#endif /* DISABLE_PLUGINS */
		goto exit;
	}
	na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
	if (!na) {
		res = errno;
		goto exit;
	}
	while (size) {
		s64 ret = ntfs_attr_pwrite(na, offset, size, buf + total);
		if (ret <= 0) {
			res = errno;
			goto exit;
		}
		size   -= ret;
		offset += ret;
		total  += ret;
	}
	res = total;
#ifndef DISABLE_PLUGINS
stamps :
#endif /* DISABLE_PLUGINS */
	if ((res > 0)
		&& (!ctx->dmtime
		|| (sle64_to_cpu(ntfs_current_time())
			 - sle64_to_cpu(ni->last_data_change_time)) > ctx->dmtime))
		ntfs_fuse_update_times(ni, NTFS_UPDATE_MCTIME);
exit:
	if (na)
		ntfs_attr_close(na);
	if (res > 0)
		set_archive(ni);
	return res;
}

int
ntfs_fuse_create(struct lowntfs_context *ctx, ino_t parent, const char *name,
	mode_t typemode, dev_t dev, const char *target, ino_t* ino)
{
	ntfschar *uname = NULL, *utarget = NULL;
	ntfs_inode *dir_ni = NULL, *ni;
	struct open_file *of;
	int state = 0;
	le32 securid;
	gid_t gid;
	mode_t dsetgid;
	mode_t type = typemode & ~07777;
	mode_t perm;
	struct SECURITY_CONTEXT security;
	int res = 0, uname_len, utarget_len;
	const int fi = 1;

	/* Generate unicode filename. */
	uname_len = ntfs_mbstoucs(name, &uname);
	if ((uname_len < 0)
		|| (ctx->windows_names
		&& ntfs_forbidden_names(ctx->vol,uname,uname_len,TRUE))) {
		res = -errno;
		goto exit;
	}
	/* Deny creating into $Extend */
	if (parent == FILE_Extend) {
		errno = EPERM;
		res = -errno;
		goto exit;
	}
	/* Open parent directory. */
	dir_ni = ntfs_inode_open(ctx->vol, INODE(parent));
	if (!dir_ni) {
		res = -errno;
		goto exit;
	}
#if !KERNELPERMS | (POSIXACLS & !KERNELACLS)
		/* make sure parent directory is writeable and executable */
	if (!ntfs_fuse_fill_security_context(ctx, &security)
		   || ntfs_allowed_create(&security,
				dir_ni, &gid, &dsetgid)) {
#else
		ntfs_fuse_fill_security_context(ctx, &security);
		ntfs_allowed_create(&security, dir_ni, &gid, &dsetgid);
#endif
		if (S_ISDIR(type))
			perm = (typemode & ~ctx->dmask & 0777)
				| (dsetgid & S_ISGID);
		else
			if ((ctx->special_files == NTFS_FILES_WSL)
				&& S_ISLNK(type))
				perm = typemode | 0777;
			else
				perm = typemode & ~ctx->fmask & 0777;
			/*
			 * Try to get a security id available for
			 * file creation (from inheritance or argument).
			 * This is not possible for NTFS 1.x, and we will
			 * have to build a security attribute later.
			 */
		if (!security.mapping[MAPUSERS])
			securid = const_cpu_to_le32(0);
		else
			if (ctx->inherit)
				securid = ntfs_inherited_id(&security,
					dir_ni, S_ISDIR(type));
			else
#if POSIXACLS
				securid = ntfs_alloc_securid(&security,
					security.uid, gid,
					dir_ni, perm, S_ISDIR(type));
#else
				securid = ntfs_alloc_securid(&security,
					security.uid, gid,
					perm & ~security.umask, S_ISDIR(type));
#endif
		/* Create object specified in @type. */
		if (dir_ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
			const plugin_operations_t *ops;
			REPARSE_POINT *reparse;

			reparse = (REPARSE_POINT*)NULL;
			ops = select_reparse_plugin(ctx, dir_ni, &reparse);
			if (ops && ops->create) {
				ni = (*ops->create)(dir_ni, reparse,
					securid, uname, uname_len, type);
			} else {
				ni = (ntfs_inode*)NULL;
				errno = EOPNOTSUPP;
			}
			free(reparse);
#else /* DISABLE_PLUGINS */
			ni = (ntfs_inode*)NULL;
			errno = EOPNOTSUPP;
			res = -errno;
#endif /* DISABLE_PLUGINS */
		} else {
			switch (type) {
				case S_IFCHR:
				case S_IFBLK:
					ni = ntfs_create_device(dir_ni, securid,
							uname, uname_len,
							type, dev);
					break;
				case S_IFLNK:
					utarget_len = ntfs_mbstoucs(target,
							&utarget);
					if (utarget_len < 0) {
						res = -errno;
						goto exit;
					}
					ni = ntfs_create_symlink(dir_ni,
							securid,
							uname, uname_len,
							utarget, utarget_len);
					break;
				default:
					ni = ntfs_create(dir_ni, securid, uname,
							uname_len, type);
					break;
			}
		}
		if (ni) {
				/*
				 * set the security attribute if a security id
				 * could not be allocated (eg NTFS 1.x)
				 */
			if (security.mapping[MAPUSERS]) {
#if POSIXACLS
				if (!securid
				   && ntfs_set_inherited_posix(&security, ni,
					security.uid, gid,
					dir_ni, perm) < 0)
					set_fuse_error(&res);
#else
				if (!securid
				   && ntfs_set_owner_mode(&security, ni,
					security.uid, gid,
					perm & ~security.umask) < 0)
					set_fuse_error(&res);
#endif
			}
			set_archive(ni);
			/* mark a need to compress the end of file */
			if (fi && (ni->flags & FILE_ATTR_COMPRESSED)) {
				state |= CLOSE_COMPRESSED;
			}
#ifdef HAVE_SETXATTR	/* extended attributes interface required */
			/* mark a future need to fixup encrypted inode */
			if (fi
				&& ctx->efs_raw
				&& (ni->flags & FILE_ATTR_ENCRYPTED))
				state |= CLOSE_ENCRYPTED;
#endif /* HAVE_SETXATTR */
			if (fi && ctx->dmtime)
				state |= CLOSE_DMTIME;
			ntfs_inode_update_mbsname(dir_ni, name, ni->mft_no);
			NInoSetDirty(ni);
			*ino = ni->mft_no;
#ifndef __HAIKU__
			e->ino = ni->mft_no;
			e->generation = 1;
			e->attr_timeout = ATTR_TIMEOUT;
			e->entry_timeout = ENTRY_TIMEOUT;
			res = ntfs_fuse_getstat(&security, ni, &e->attr);
#endif
			/*
			 * closing ni requires access to dir_ni to
			 * synchronize the index, avoid double opening.
			 */
			if (ntfs_inode_close_in_dir(ni, dir_ni))
				set_fuse_error(&res);
			ntfs_fuse_update_times(dir_ni, NTFS_UPDATE_MCTIME);
		} else
			res = -errno;
#if !KERNELPERMS | (POSIXACLS & !KERNELACLS)
	} else
		res = -errno;
#endif

exit:
	free(uname);
	if (ntfs_inode_close(dir_ni))
		set_fuse_error(&res);
	if (utarget)
		free(utarget);
#ifndef __HAIKU__
	if ((res >= 0) && fi) {
		of = (struct open_file*)malloc(sizeof(struct open_file));
		if (of) {
			of->parent = 0;
			of->ino = e->ino;
			of->state = state;
			of->next = ctx->open_files;
			of->previous = (struct open_file*)NULL;
			if (ctx->open_files)
				ctx->open_files->previous = of;
			ctx->open_files = of;
			fi->fh = (long)of;
		}
	}
#else
	// FIXME: store "state" somewhere
#endif
	return res;
}

static int ntfs_fuse_newlink(struct lowntfs_context *ctx,
		ino_t ino, ino_t newparent,
		const char *newname, struct fuse_entry_param *e)
{
	ntfschar *uname = NULL;
	ntfs_inode *dir_ni = NULL, *ni;
	int res = 0, uname_len;
	struct SECURITY_CONTEXT security;

	/* Open file for which create hard link. */
	ni = ntfs_inode_open(ctx->vol, INODE(ino));
	if (!ni) {
		res = -errno;
		goto exit;
	}

	/* Do not accept linking to a directory (except for renaming) */
	if (e && (ni->mrec->flags & MFT_RECORD_IS_DIRECTORY)) {
		errno = EPERM;
		res = -errno;
		goto exit;
	}
	/* Generate unicode filename. */
	uname_len = ntfs_mbstoucs(newname, &uname);
	if ((uname_len < 0)
			|| (ctx->windows_names
				&& ntfs_forbidden_names(ctx->vol,uname,uname_len,TRUE))) {
		res = -errno;
		goto exit;
	}
	/* Open parent directory. */
	dir_ni = ntfs_inode_open(ctx->vol, INODE(newparent));
	if (!dir_ni) {
		res = -errno;
		goto exit;
	}

#if !KERNELPERMS | (POSIXACLS & !KERNELACLS)
		/* make sure the target parent directory is writeable */
	if (ntfs_fuse_fill_security_context(ctx, &security)
		&& !ntfs_allowed_access(&security,dir_ni,S_IWRITE + S_IEXEC))
		res = -EACCES;
	else
#else
	ntfs_fuse_fill_security_context(ctx, &security);
#endif
		{
		if (dir_ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
			const plugin_operations_t *ops;
			REPARSE_POINT *reparse;

			res = CALL_REPARSE_PLUGIN(dir_ni, link,
					ni, uname, uname_len);
			if (res < 0)
				goto exit;
#else /* DISABLE_PLUGINS */
			res = -EOPNOTSUPP;
			goto exit;
#endif /* DISABLE_PLUGINS */
		} else {
			if (ntfs_link(ni, dir_ni, uname, uname_len)) {
				res = -errno;
				goto exit;
			}
		}
		ntfs_inode_update_mbsname(dir_ni, newname, ni->mft_no);
#ifndef __HAIKU__
		if (e) {
			e->ino = ni->mft_no;
			e->generation = 1;
			e->attr_timeout = ATTR_TIMEOUT;
			e->entry_timeout = ENTRY_TIMEOUT;
			res = ntfs_fuse_getstat(&security, ni, &e->attr);
		}
#endif
		set_archive(ni);
		ntfs_fuse_update_times(ni, NTFS_UPDATE_CTIME);
		ntfs_fuse_update_times(dir_ni, NTFS_UPDATE_MCTIME);
	}
exit:
	/*
	 * Must close dir_ni first otherwise ntfs_inode_sync_file_name(ni)
	 * may fail because ni may not be in parent's index on the disk yet.
	 */
	if (ntfs_inode_close(dir_ni))
		set_fuse_error(&res);
	if (ntfs_inode_close(ni))
		set_fuse_error(&res);
	free(uname);
	return (res);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* Counts the names of a file, or returns -1. A short (DOS) name does not count:
   it belongs to a long one, and goes with it. */
static int
count_names(ntfs_inode *ni)
{
	int count = 0;
	ntfs_attr_search_ctx *actx = ntfs_attr_get_search_ctx(ni, NULL);
	if (!actx)
		return -1;

	while (!ntfs_attr_lookup(AT_FILE_NAME, AT_UNNAMED, 0, CASE_SENSITIVE, 0,
			NULL, 0, actx)) {
		const FILE_NAME_ATTR *fn = (const FILE_NAME_ATTR*)((u8*)actx->attr
			+ le16_to_cpu(actx->attr->value_offset));
		if (fn->file_name_type != FILE_NAME_DOS)
			count++;
	}
	if (errno != ENOENT)
		count = -1;
	ntfs_attr_put_search_ctx(actx);
	return count;
}


/* Whether the directory has this name for the file: 1, 0, or -1 when that cannot be
   found out. It asks the directory itself: the cache for lookups may be behind.
   Neither of the two may be open. */
static int
has_name(struct lowntfs_context *ctx, ino_t parent, const char *name, ino_t ino)
{
	int found = -1;
	ntfschar *uname = NULL;
	ntfs_inode *dir_ni;
	const int uname_len = ntfs_mbstoucs(name, &uname);
	if (uname_len < 0)
		return -1;

	dir_ni = ntfs_inode_open(ctx->vol, INODE(parent));
	if (dir_ni) {
		const u64 iref = ntfs_inode_lookup_by_name(dir_ni, uname, uname_len);
		if (iref != (u64)-1)
			found = MREF(iref) == (u64)ino;
		else if (errno == ENOENT)
			found = 0;
		ntfs_inode_close(dir_ni);
	}
	free(uname);
	return found;
}


/* Whether a file is gone after a removal that failed: ntfs_delete() can free it and
   still return an error. The name alone does not tell: a short name goes first, and
   the file can still have the long one. Neither of the two may be open. */
static BOOL
is_gone(struct lowntfs_context *ctx, ino_t parent, const char *name, ino_t ino)
{
	BOOL gone;
	ntfs_inode *ni;
	if (has_name(ctx, parent, name, ino) != 0)
		return FALSE;

	ni = ntfs_inode_open(ctx->vol, INODE(ino));
	if (!ni)
		return errno == ENOENT;
	gone = ni->mrec->link_count == const_cpu_to_le16(0);
	ntfs_inode_close(ni);
	return gone;
}


/* Whether this is the name of a ghost, and which one. (u64)-1 is none: it stands for
   "no ghost". */
static BOOL
is_ghost_name(const char *name, u64 *ghost)
{
	static const size_t prefix = sizeof(".ghost-ntfs-3g-") - 1;
	char ghostname[GHOSTLTH];
	u64 number;

	if (strlen(name) != prefix + 20 || strncmp(name, ghostformat, prefix) != 0)
		return FALSE;
	number = strtoull(name + prefix, NULL, 10);
	sprintf(ghostname, ghostformat, number);
	if (number == (u64)-1 || strcmp(name, ghostname) != 0)
		return FALSE;
	*ghost = number;
	return TRUE;
}


/* A ghost that does not exist yet in the directory. After a crash there may be old
   ones, and one can even be the file to be removed. */
static u64
new_ghost(struct lowntfs_context *ctx, ntfs_inode *dir_ni, char *ghostname)
{
	do {
		sprintf(ghostname, ghostformat, ++ctx->latest_ghost);
	} while (ntfs_inode_lookup_by_mbsname(dir_ni, ghostname) != (u64)-1);
	return ctx->latest_ghost;
}
// SPDX-SnippetEnd


int
ntfs_fuse_rm(struct lowntfs_context *ctx, ino_t parent, const char *name,
	enum RM_TYPES rm_type)
{
	ntfschar *uname = NULL;
	ntfs_inode *dir_ni = NULL, *ni = NULL;
	int res = 0, uname_len;
	u64 iref;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	ino_t ino = 0;
#ifdef __HAIKU__
	int* close_state = NULL;
	BOOL is_directory = FALSE;
	BOOL last_name = FALSE;
	BOOL ghost_made = FALSE;
	u64 ghost = (u64)-1;
#endif
// SPDX-SnippetEnd
	char ghostname[GHOSTLTH];
#if !KERNELPERMS | (POSIXACLS & !KERNELACLS)
	struct SECURITY_CONTEXT security;
#endif
#if defined(__sun) && defined (__SVR4)
	int isdir;
#endif /* defined(__sun) && defined (__SVR4) */
	int no_check_open = (rm_type & RM_NO_CHECK_OPEN) != 0;
	rm_type &= ~RM_NO_CHECK_OPEN;

	/* Deny removing from $Extend */
	if (parent == FILE_Extend) {
		res = -EPERM;
		goto exit;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef __HAIKU__
	if (!no_check_open) {
		/* If the vnode isn't in memory, this loads it, which opens the file and
		   the directories above it. An inode must not be opened twice, so this
		   has to be done before they are opened here. */
		u64 target = ntfs_fuse_inode_lookup(ctx, parent, name);
		if (target == (u64)-1) {
			res = -errno;
			goto exit;
		}
		if (target >= FILE_first_user) {
			close_state = ntfs_haiku_get_close_state(ctx, target);
			if (close_state == NULL) {
				res = -errno;
				goto exit;
			}
		}
	}
#endif
	// SPDX-SnippetEnd
	/* Open parent directory. */
	dir_ni = ntfs_inode_open(ctx->vol, INODE(parent));
	if (!dir_ni) {
		res = -errno;
		goto exit;
	}
	/* Generate unicode filename. */
	uname_len = ntfs_mbstoucs(name, &uname);
	if (uname_len < 0) {
		res = -errno;
		goto exit;
	}
	/* Open object for delete. */
	iref = ntfs_inode_lookup_by_mbsname(dir_ni, name);
	if (iref == (u64)-1) {
		res = -errno;
		goto exit;
	}
	ino = (ino_t)MREF(iref);
	/* deny unlinking metadata files */
	if (ino < FILE_first_user) {
		errno = EPERM;
		res = -errno;
		goto exit;
	}

	ni = ntfs_inode_open(ctx->vol, ino);
	if (!ni) {
		res = -errno;
		goto exit;
	}

#if defined(__sun) && defined (__SVR4)
	/* on Solaris : deny unlinking directories */
	isdir = ni->mrec->flags & MFT_RECORD_IS_DIRECTORY;
#ifndef DISABLE_PLUGINS
		/* get emulated type from plugin if available */
	if (ni->flags & FILE_ATTR_REPARSE_POINT) {
		struct stat st;
		const plugin_operations_t *ops;
		REPARSE_POINT *reparse;

			/* Avoid double opening of parent directory */
		res = ntfs_inode_close(dir_ni);
		if (res)
			goto exit;
		dir_ni = (ntfs_inode*)NULL;
		res = CALL_REPARSE_PLUGIN(ni, getattr, &st);
		if (res)
			goto exit;
		isdir = S_ISDIR(st.st_mode);
		dir_ni = ntfs_inode_open(ctx->vol, INODE(parent));
		if (!dir_ni) {
			res = -errno;
			goto exit;
		}
	}
#endif /* DISABLE_PLUGINS */
	if (rm_type == (isdir ? RM_LINK : RM_DIR)) {
		errno = (isdir ? EISDIR : ENOTDIR);
		res = -errno;
		goto exit;
	}
#endif /* defined(__sun) && defined (__SVR4) */

#if !KERNELPERMS | (POSIXACLS & !KERNELACLS)
	/* JPA deny unlinking if directory is not writable and executable */
	if (ntfs_fuse_fill_security_context(ctx, &security)
		&& !ntfs_allowed_dir_access(&security, dir_ni, ino, ni,
				   S_IEXEC + S_IWRITE + S_ISVTX)) {
		errno = EACCES;
		res = -errno;
		goto exit;
	}
#endif
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: GPL-2.0-or-later
	/* No close_state with RM_NO_CHECK_OPEN: the file has another name then, or
	   this is the ghost itself. */
	is_directory = (ni->mrec->flags & MFT_RECORD_IS_DIRECTORY) != 0;
	if (close_state) {
		const int names = count_names(ni);
		if (names < 0) {
			res = -errno;
			goto exit;
		}
		last_name = names <= 1;
	}
	/* With a ghost for its last name, the file is hidden already. */
	if (last_name && !is_directory && is_ghost_name(name, &ghost))
		goto exit;
	if (last_name && !is_directory) {
		/* A program can have the file open: it gets a hidden name, a ghost,
		   in the same directory, until nobody uses it any more. While it has
		   another name, nothing happens to its data, and it needs none.
		   Both have to be closed for that. */
		res = ntfs_inode_close(ni) ? -errno : 0;
		ni = NULL;
		if (res)
			goto exit;

		ghost = new_ghost(ctx, dir_ni, ghostname);

		res = ntfs_inode_close(dir_ni) ? -errno : 0;
		dir_ni = NULL;
		if (res)
			goto exit;

		ghost_made = TRUE;
		res = ntfs_fuse_newlink(ctx, ino, parent, ghostname, NULL);
		if (res == -ENOSPC && !ntfs_haiku_is_used(ctx)
			&& has_name(ctx, parent, ghostname, ino) == 0) {
			/* The disk is too full for another name. Nobody uses the data,
			   so it can go right now. */
			ghost_made = FALSE;
			ghost = (u64)-1;
			res = 0;
		}
		if (res)
			goto exit;

		dir_ni = ntfs_inode_open(ctx->vol, INODE(parent));
		if (!dir_ni) {
			res = -errno;
			goto exit;
		}
	}
	// SPDX-SnippetEnd
	if (!ni) {
		ni = ntfs_inode_open(ctx->vol, ino);
		if (!ni) {
			res = -errno;
			goto exit;
		}
	}
	if (dir_ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
		const plugin_operations_t *ops;
		REPARSE_POINT *reparse;

		res = CALL_REPARSE_PLUGIN(dir_ni, unlink, (char*)NULL,
				ni, uname, uname_len);
#else /* DISABLE_PLUGINS */
		errno = EOPNOTSUPP;
		res = -errno;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		/* nobody else closes them */
		goto exit;
		// SPDX-SnippetEnd
#endif /* DISABLE_PLUGINS */
	} else {
		if (ntfs_delete(ctx->vol, (char*)NULL, ni, dir_ni,
					 uname, uname_len))
			res = -errno;
		/* ntfs_delete() always closes ni and dir_ni */
	}
	ni = dir_ni = NULL;
exit:
	if (ntfs_inode_close(ni) && !res)
		res = -errno;
	if (ntfs_inode_close(dir_ni) && !res)
		res = -errno;
#ifdef __HAIKU__
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	/* When the name is still there, the ghost has to go. When it is not, the
	   ghost may be all that leads to the data: it stays. */
	if (ghost_made && res != 0 && has_name(ctx, parent, name, ino) == 1)
		ntfs_fuse_rm(ctx, parent, ghostname, RM_ANY | RM_NO_CHECK_OPEN);

	if (close_state) {
		/* Only now is it sure that the file has no name any more. This can
		   delete it, so nothing may be open here. Directories do not need a
		   ghost: there is no file data to preserve for an open file. */
		const BOOL removed = last_name && (res == 0
			|| (ghost == (u64)-1 && is_gone(ctx, parent, name, ino)));
		if (removed && ghost == (u64)-1) {
			/* nothing is left that has to be done at the release */
			*close_state = CLOSE_UNLINKED;
		} else if (removed)
			*close_state |= CLOSE_GHOST;
		ntfs_haiku_put_close_state(ctx, removed, parent, ghost);
	}
// SPDX-SnippetEnd
#endif
	free(uname);
	return res;
}

int ntfs_fuse_release(struct lowntfs_context *ctx, ino_t parent, ino_t ino, int state, u64 ghost)
{
	ntfs_inode *ni = NULL;
	ntfs_attr *na = NULL;
	char ghostname[GHOSTLTH];
	int res;

	/* Only for marked descriptors there is something to do */
	if (!(state & (CLOSE_COMPRESSED | CLOSE_ENCRYPTED
				| CLOSE_DMTIME | CLOSE_REPARSE))) {
		res = 0;
		goto out;
	}
	ni = ntfs_inode_open(ctx->vol, INODE(ino));
	if (!ni) {
		res = -errno;
		goto exit;
	}
	if (ni->flags & FILE_ATTR_REPARSE_POINT) {
#ifndef DISABLE_PLUGINS
		const plugin_operations_t *ops;
		REPARSE_POINT *reparse;

		res = CALL_REPARSE_PLUGIN(ni, release, &of->fi);
		if (!res) {
			goto stamps;
		}
#else /* DISABLE_PLUGINS */
			/* Assume release() was not needed */
		res = 0;
#endif /* DISABLE_PLUGINS */
		goto exit;
	}
	na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
	if (!na) {
		res = -errno;
		goto exit;
	}
	res = 0;
	if (state & CLOSE_COMPRESSED)
		res = ntfs_attr_pclose(na);
#ifdef HAVE_SETXATTR	/* extended attributes interface required */
	if (of->state & CLOSE_ENCRYPTED)
		res = ntfs_efs_fixup_attribute(NULL, na);
#endif /* HAVE_SETXATTR */
#ifndef DISABLE_PLUGINS
stamps :
#endif /* DISABLE_PLUGINS */
	if (state & CLOSE_DMTIME)
		ntfs_inode_update_times(ni,NTFS_UPDATE_MCTIME);
exit:
	if (na)
		ntfs_attr_close(na);
	if (ntfs_inode_close(ni))
		set_fuse_error(&res);
out:
		/* remove the associate ghost file (even if release failed) */
	if (1) {
		if (state & CLOSE_GHOST) {
			sprintf(ghostname,ghostformat,ghost);
			ntfs_fuse_rm(ctx, parent, ghostname, RM_ANY | RM_NO_CHECK_OPEN);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			/* a program can have looked it up meanwhile */
			ntfs_haiku_forget_name(ctx, parent, ghostname);
			// SPDX-SnippetEnd
		}
#ifndef __HAIKU__
			/* remove from open files list */
		if (of->next)
			of->next->previous = of->previous;
		if (of->previous)
			of->previous->next = of->next;
		else
			ctx->open_files = of->next;
		free(of);
#endif
	}
#ifndef __HAIKU__
	if (res)
		fuse_reply_err(req, -res);
	else
		fuse_reply_err(req, 0);
#endif
	return res;
}

static int ntfs_fuse_safe_rename(struct lowntfs_context *ctx, ino_t ino,
			ino_t parent, const char *name, ino_t xino,
			ino_t newparent, const char *newname,
			const char *tmp)
{
	int ret;

	ntfs_log_trace("Entering\n");

	ret = ntfs_fuse_newlink(ctx, xino, newparent, tmp,
				(struct fuse_entry_param*)NULL);
	if (ret)
		return ret;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/* The file still has the name tmp, so this deletes only a name. */
	ret = ntfs_fuse_rm(ctx, newparent, newname, RM_ANY | RM_NO_CHECK_OPEN);
	if (ret) {
		const int found = has_name(ctx, newparent, newname, xino);
		if (found == 0)
			goto restore;
		if (found < 0)
			goto err;
	}
	// SPDX-SnippetEnd
	if (!ret) {

		ret = ntfs_fuse_newlink(ctx, ino, newparent, newname,
					(struct fuse_entry_param*)NULL);
		if (ret)
			goto restore;

		ret = ntfs_fuse_rm(ctx, parent, name, RM_ANY | RM_NO_CHECK_OPEN);
		if (ret) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			/* the new name may be the only one now */
			const int found = has_name(ctx, parent, name, ino);
			if (found == 0)
				goto cleanup;
			if (found < 0)
				goto err;
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
			// SPDX-License-Identifier: GPL-2.0-or-later
			if (ntfs_fuse_rm(ctx, newparent, newname,
					RM_ANY | RM_NO_CHECK_OPEN))
				goto err;
			// SPDX-SnippetEnd
			goto restore;
		}
	}

	goto cleanup;
restore:
	if (ntfs_fuse_newlink(ctx, xino, newparent, newname,
				(struct fuse_entry_param*)NULL)) {
err:
		ntfs_log_perror("Rename failed. Existing file '%s' was renamed "
				"to '%s'", newname, tmp);
	} else {
cleanup:
		/*
		 * Condition for this unlink has already been checked in
		 * "ntfs_fuse_rename_existing_dest()", so it should never
		 * fail (unless concurrent access to directories when fuse
		 * is multithreaded)
		 */
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		/* If this is the last name, the file goes, and a program can have it
		   open. rename_locked() has the vnode, so it cannot be busy now. The
		   name is a ghost already, so this needs no space on the disk. */
		if (ntfs_fuse_rm(ctx, newparent, tmp, RM_ANY))
			ntfs_log_perror("Rename failed. Existing file '%s' still present "
				"as '%s'", newname, tmp);
		// SPDX-SnippetEnd
	}
	return	ret;
}

static int ntfs_fuse_rename_existing_dest(struct lowntfs_context *ctx, ino_t ino,
			ino_t parent, const char *name,
			ino_t xino, ino_t newparent,
			const char *newname)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/* The replaced file gets a ghost for its name. It can stay that way until
	   nobody uses the file. After a crash in between, the old file is only there
	   under that name. */
	char tmp[GHOSTLTH];
	ntfs_inode *newdir_ni;

	ntfs_log_trace("Entering\n");

	newdir_ni = ntfs_inode_open(ctx->vol, INODE(newparent));
	if (!newdir_ni)
		return -errno;
	new_ghost(ctx, newdir_ni, tmp);
	if (ntfs_inode_close(newdir_ni))
		return -errno;

	return ntfs_fuse_safe_rename(ctx, ino, parent, name, xino, newparent,
		newname, tmp);
	// SPDX-SnippetEnd
}


int ntfs_fuse_rename(struct lowntfs_context *ctx, ino_t parent,
			const char *name, ino_t newparent,
			const char *newname)
{
	int ret;
	ino_t ino;
	ino_t xino;
	ntfs_inode *ni;

	ntfs_log_debug("rename: old: '%s'  new: '%s'\n", name, newname);

	/*
	 *  FIXME: Rename should be atomic.
	 */

	ino = ntfs_fuse_inode_lookup(ctx, parent, name);
	if (ino == (ino_t)-1) {
		ret = -errno;
		goto out;
	}
	/* Check whether target is present */
	xino = ntfs_fuse_inode_lookup(ctx, newparent, newname);
	if (xino != (ino_t)-1) {
			/*
			 * Target exists : no need to check whether it
			 * designates the same inode, this has already
			 * been checked (by fuse ?)
			 */
		ni = ntfs_inode_open(ctx->vol, INODE(xino));
		if (!ni)
			ret = -errno;
		else {
			ret = ntfs_check_empty_dir(ni);
			if (ret < 0) {
				ret = -errno;
				ntfs_inode_close(ni);
				goto out;
			}

			if (ntfs_inode_close(ni)) {
				set_fuse_error(&ret);
				goto out;
			}
			ret = ntfs_fuse_rename_existing_dest(ctx, ino, parent,
						name, xino, newparent, newname);
		}
	} else {
			/* target does not exist */
		ret = ntfs_fuse_newlink(ctx, ino, newparent, newname,
					(struct fuse_entry_param*)NULL);
		if (ret)
			goto out;

		ret = ntfs_fuse_rm(ctx, parent, name, RM_ANY | RM_NO_CHECK_OPEN);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
		// SPDX-License-Identifier: GPL-2.0-or-later
		if (ret && has_name(ctx, parent, name, ino) == 1)
			ntfs_fuse_rm(ctx, newparent, newname, RM_ANY | RM_NO_CHECK_OPEN);
		// SPDX-SnippetEnd
	}
out:
#ifndef __HAIKU__
	if (ret)
		fuse_reply_err(req, -ret);
	else
		fuse_reply_err(req, 0);
#endif
	return ret;
}
