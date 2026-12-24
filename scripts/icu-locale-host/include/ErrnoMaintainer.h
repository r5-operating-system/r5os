// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <errno.h>
namespace BPrivate {
struct ErrnoMaintainer {
	ErrnoMaintainer() : fErrno(errno) {}
	~ErrnoMaintainer() { errno = fErrno; }
	int fErrno;
};
}
