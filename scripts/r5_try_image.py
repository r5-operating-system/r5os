# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
"""Try R5 in a QEMU test's own copy of the raw image.

Since the installer audit H1 (8 Dec 2026) only the stick image
(@r5-anyboot) carries /boot/system/settings/r5-live-medium
(distro/image/r5_late_live_medium). The raw image starts like an installed
R5: the language screen once, then Sign in with a first password for the
administrator. The QEMU tests below sign in the way Try R5 does (Enter on
the welcome screen, no password), so each plants the marker in its own copy
of the image, never in the shared r5-os.image.
"""

import os

MARKER = "myfs/system/settings/r5-live-medium"


def plant(bfs, image, stage):
    """Puts the live-medium marker into the image copy "image" with the
    test's own bfs_shell function "bfs(image, commands)"; "stage" is the
    test's staging folder on the host. Returns bfs_shell's output."""
    os.makedirs(stage, exist_ok=True)
    path = os.path.join(stage, "r5-live-medium")
    with open(path, "w", newline="\n") as handle:
        handle.write("This R5 runs from its install medium (Try R5).\n"
                     "Planted by a QEMU test (scripts/r5_try_image.py).\n")
    return bfs(image, ["rm " + MARKER, "cp :%s %s" % (path, MARKER),
                       "chmod 644 " + MARKER])
