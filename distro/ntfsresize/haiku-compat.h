/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Forced into every NTFS-3G source file of the ntfsresize build
 * (build-ntfsresize.sh, -include). Haiku has no <sys/sysmacros.h>; NTFS-3G
 * uses major(), minor() and makedev() for device files stored on NTFS,
 * which ntfsresize never creates. The same three macros as Haiku's own
 * NTFS add-on (libntfs/config.h, "Haiku-specific stuff"). No NTFS-3G code.
 */
#ifndef R5_NTFSRESIZE_HAIKU_COMPAT_H
#define R5_NTFSRESIZE_HAIKU_COMPAT_H

#ifdef __HAIKU__
#ifndef major
#define major(x) ((int)(0x00ff & ((x) >> 8)))
#endif
#ifndef minor
#define minor(x) ((int)(0xffff00ff & (x)))
#endif
#ifndef makedev
#define makedev(maj, min) ((0xff00 & ((maj) << 8)) | (0xffff00ff & (min)))
#endif

// Haiku's <stdlib.h> declares atoul(); NTFS-3G's acls.c defines a static
// atoul() of its own. <stdlib.h> comes first, so its declaration keeps its
// name, and NTFS-3G's function gets another one. Only for the sources
// (HAVE_CONFIG_H): configure's own tests must see the plain compiler.
#ifdef HAVE_CONFIG_H
#include <stdlib.h>
#define atoul r5_ntfs3g_atoul
#endif
#endif

#endif	/* R5_NTFSRESIZE_HAIKU_COMPAT_H */
