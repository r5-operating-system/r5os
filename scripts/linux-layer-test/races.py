#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Reads what the thread sanitizer said while i915 ran: races.py <output>

i915 often reads a word without the lock that its writer has, and marks only the
reading (READ_ONCE()). The sanitizer calls that a race, because the writing is not
marked. A word is written in one piece here as on every processor of R5, so such a
pair passes: one side marked, and the other side a write of at most 8 bytes in a
file of i915 itself. KNOWN has the pairs of i915 where neither side is marked. A
program's look at its fence page passes too (scripts/test-linux-layer.sh).
Everything else is a fault, and ends with 1.
"""

import collections
import re
import sys

SIDE = re.compile(r"^\s*(?:Previous )?((?:atomic )?)(read|write) of size (\d+)",
	re.IGNORECASE)
# writer and reader
KNOWN = {
	# the brackets in the name of a context that closes, while a message prints it
	("set_closed_name", "vsnprintf"),
	# where the registers of a context are: the same address once more
	("lrc_pin", "lrc_get_runtime"),
	# how long a context was on an engine, for whoever wants to know; Linux reads it
	# without a lock for its statistics too. An old number is a second late at most
	("lrc_update_runtime", "intel_context_get_total_runtime_ns"),
	# the last sign of life of an engine: when a job is stopped at the moment that
	# this one is looked at, its memory can stay behind; so it is in Linux
	("heartbeat", "idle_pulse"),
	# the last job of an engine that goes to sleep comes into the list without the
	# lock of the list; switch_to_kernel_context() says why that is right
	("__r5_list_link_rcu", "retire_requests"),
	# and what is in that job, for the same reason
	("memset", "retire_requests"),
	("dma_fence_init", "__i915_request_is_complete"),
	# with the screens: a look at a cable that moved asks whether a test of the maker
	# runs, while a new look at the screen says that there is none
	("intel_dp_test_reset", "intel_dp_test_phy"),
	# and two such looks at once both say it, with the same zeros
	("intel_dp_test_reset", "intel_dp_test_reset"),
	# execlists_dequeue() lets go of its lock before it gives the jobs to the card,
	# and one of them may have run before already. When that one ends at this moment,
	# the next job of the program can prepare the same context meanwhile. Both write
	# where the registers are and how far the ring is filled
	("lrc_pin", "execlists_update_context"),
	("execlists_update_context", "lrc_pin"),
	("lrc_update_regs", "execlists_update_context"),
	("execlists_update_context", "lrc_update_regs"),
	("intel_ring_set_tail", "lrc_pin"),
	# the priority of the last sign of life, while it goes up: with the old number the
	# next look at the engine, which ends a job that hangs, comes a little earlier
	("__i915_schedule", "next_heartbeat"),
	("__i915_schedule", "heartbeat"),
	# the pulse that ends a program's job asks for the last sign of life without a
	# lock; issue #6430
	("heartbeat", "next_heartbeat"),
	("intel_engine_park_heartbeat", "next_heartbeat"),
	# whether a job has an error, asked just before it goes to the card: the answer is
	# the one of just before or just after. Seen once, on 30 Dec 2026
	("i915_request_set_error_once", "bad_request"),
	# reuse_idle_barrier() looks through the tree without its lock, and says so. It
	# may miss a node then, and makes a new one
	("change_child", "reuse_idle_barrier"),
	("rb_link_node", "reuse_idle_barrier"),
	# a pointer that moves copies the state of the screen, while the picture before it
	# still puts its list of registers away there. The copy forgets that list at once
	("intel_atomic_commit_tail", "intel_crtc_duplicate_state"),
	# and a look whether there is a list: then the pointer keeps a little further away
	# from the end of the picture
	("intel_atomic_commit_tail", "intel_color_uses_dsb"),
}
# goes by its own name when it calls memset()
CLEARS = "intel_dp_test_reset"
# the same for memcpy(), two calls up
COPIES = "intel_crtc_duplicate_state"
FRAME = re.compile(r"^\s+#\d+ (.+?) (\S+?):(\d+)")


def sides(report):
	"""[(marked, writes, bytes, function, file)] of the two sides"""
	found = []
	# a message of the driver can come between the lines of a report
	lines = [line for line in report.split("\n") if line[:1] in ("", " ")]
	for i, line in enumerate(lines):
		match = SIDE.match(line)
		if match is None:
			continue
		frame = FRAME.match(lines[i + 1]) if i + 1 < len(lines) else None
		if frame and frame[1] == "memset":
			for line in lines[i + 2:i + 4]:
				caller = FRAME.match(line)
				if caller and caller[1] == CLEARS:
					frame = caller
		if frame and frame[1] == "memcpy":
			for line in lines[i + 2:i + 5]:
				caller = FRAME.match(line)
				if caller and caller[1] == COPIES:
					frame = caller
		found.append((match[1] != "", match[2].lower() == "write",
			int(match[3]), frame[1] if frame else "?",
			frame[2] if frame else "?"))
	return found


def passes(pair):
	if len(pair) != 2:
		return False
	if any("page_point" in side[3] for side in pair):
		return True
	writer, reader = sorted(pair, key=lambda side: not side[1])
	if (writer[3], reader[3]) in KNOWN:
		return True
	plain = [side for side in pair if not side[0]]
	if len(plain) != 1:
		return False
	_, writes, size, _, file = plain[0]
	return writes and size <= 8 and "/drivers/gpu/drm/i915/" in file \
		and "/r5_i915" not in file


def main():
	with open(sys.argv[1], errors="replace") as file:
		text = file.read()
	reports = [part for part in re.split(r"^={18}$", text, flags=re.M)
		if "WARNING: ThreadSanitizer" in part]
	passed = collections.Counter()
	wrong = 0
	for report in reports:
		pair = sides(report)
		if "data race" in report.split("\n", 2)[1] and passes(pair):
			passed[" and ".join(sorted(side[3] for side in pair))] += 1
			continue
		wrong += 1
		print(report)
	print(f"{len(reports)} reports of the thread sanitizer, {wrong} not known; "
		f"{len(passed)} pairs of i915 with one side marked")
	return 1 if wrong else 0


if __name__ == "__main__":
	sys.exit(main())
