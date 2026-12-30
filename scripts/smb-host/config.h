/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* libsmb2 on the computer that builds R5: its own config.h, without what a
 * socket address has in R5 and not in Linux.
 */
#ifndef R5_SMB_HOST_CONFIG_H
#define R5_SMB_HOST_CONFIG_H

#include <errno.h>
#include <stddef.h>
#include "../../distro/smb/src/libs/libsmb2/config.h"

#undef HAVE_SOCKADDR_LEN
#undef HAVE_SOCKADDR_SA_LEN
#undef HAVE_SOCK_SIN_LEN
#undef SOL_TCP

#endif
