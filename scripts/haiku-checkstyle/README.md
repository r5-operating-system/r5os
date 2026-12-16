<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Haiku's checkstyle

`checkstyle.py` and `utils.py` are Haiku's own style checker,
`src/tools/checkstyle/` of Haiku at commit
`08065e7274cf8df4f54412143a7ff3e7991fc0ba` (upstream/master, 14 Dec 2026),
copied unchanged with their MIT header (copyright 2009 Alexandre Deckner).
They are here because the policy-checks workflow only checks out `scripts/`
and R5's `haiku/` checkout is sparse.

`scripts/check-pr-policy.py` (check `haiku-style`) imports the rules
(`cppRules`) from this copy and reports a match only on a line that a pull
request adds. Do not edit these two files; to update them, copy them again
from Haiku and change the commit above.
