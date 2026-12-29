# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The pipes between a host test and a file system shell (bfs_shell, ext2)."""
from __future__ import annotations

import fcntl
import os


def shell_pipe() -> tuple[int, int]:
    """A pipe whose ends are not 3 or 4: bash gives those numbers to the shell
    one after the other. While tests in other threads open and close files, the
    end for 4 could be 3, and was replaced before it was used."""
    ends = os.pipe()
    high = [fcntl.fcntl(end, fcntl.F_DUPFD_CLOEXEC, 10) for end in ends]
    for end in ends:
        os.close(end)
    return high[0], high[1]
