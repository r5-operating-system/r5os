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
	# the same question a moment later. After "no" the job goes to the card, and who
	# gave it the error takes it off again: i915_request_cancel(), and end_job()
	("i915_request_set_error_once", "__i915_request_submit"),
	# reuse_idle_barrier() looks through the tree without its lock, and says so. It
	# may miss a node then, and makes a new one
	("change_child", "reuse_idle_barrier"),
	("rb_link_node", "reuse_idle_barrier"),
	# the card is given up, and what an engine does with its jobs becomes "nothing". That
	# is one word, changed while nobody may call it. Who looks at it only asks whether
	# there is one, and calls it later, after the lock and the look whether it may
	("execlists_reset_cancel", "__intel_engine_flush_submission"),
	# a look at the panel says that it cannot keep a picture, while a picture asks for
	# that. It is one byte, and the picture then asks under a lock whether that is on.
	# In R5 it is off
	("intel_dp_detect", "intel_encoder_can_psr"),
	# a pointer that moves copies the state of the screen, while the picture before it
	# still puts its list of registers away there. The copy forgets that list at once
	("intel_atomic_commit_tail", "intel_crtc_duplicate_state"),
	# and a look whether there is a list: then the pointer keeps a little further away
	# from the end of the picture
	("intel_atomic_commit_tail", "intel_color_uses_dsb"),
	# which engine has a job of a context that closes: looked up with RCU, and each job
	# is held before it is asked
	("__r5_list_unlink", "active_engine"),
	# with the small processor (GuC): whether its firmware runs, asked while the reset
	# of the card says that it does not
	("intel_uc_fw_change_status", "__intel_uc_fw_status"),
	# how many contexts have a number; with an old one a context keeps its place a
	# moment longer, or gives it back a moment earlier
	("new_guc_id", "guc_id_pressure"),
	("__release_guc_id", "guc_id_pressure"),
	# whether its interrupts are wanted: who says "no" waits for the one that runs
	("gen11_disable_guc_interrupts", "guc_irq_handler"),
	# the same word, asked by the work after that interrupt, when the driver stops
	("gen11_disable_guc_interrupts", "ct_try_receive_message"),
	# the mark that somebody was woken: must_wait_woken() looks at it again after it
	# slept, and r5_wait.c sets it in one piece
	("woken_wake_function", "must_wait_woken"),
	# the driver stops, and says that GuC may not be written to, while the last buffer
	# goes and the card has to forget its address. The stop resets the card, and that
	# forgets all of them. Neither side is marked in Linux. Seen once, on 31 Dec 2026
	("intel_guc_ct_sanitize", "intel_guc_ct_send"),
	# DRM looks at how many numbers a picture has before it takes the lock, only to
	# warn when that is 0. It looks again under the lock. Two pictures of a screen that
	# go at once do this; scripts/test-linux-screen.sh knows it too
	("drm_gem_object_handle_put_unlocked", "drm_gem_object_handle_put_unlocked"),
}
# i915 writes or reads a piece of memory at once, and the made-up card has it before or
# after that. A letter to the card says when, and the sanitizer does not know of that
CARD = {"intel_timeline_reset_seqno", "shmem_read_to_iosys_map"}
# the same for the test's program: it writes a word, and then gives the job that reads
# it. The count at the end of a chain is wrong when the card was early
PROGRAM = "use_word_as"
# and for the pages of a new buffer: they are emptied, a program gets them, and then the
# card reads there. Only in this order: a page that is emptied after the card looked at
# it may have been somebody else's
EMPTIED = "lx_haiku_pages_alloc"
STATE = re.compile(r"(set|clr|init|incr|decr)_(context|sched)_")
# who asks how far a context is with the small processor without the lock of that word,
# and what: read in intel_guc_submission.c of Linux 7.3.11. All other questions there
# have the lock, so a race of those is a fault
ASKED = {
	# a new job: does the processor have to hear of another way to share time
	("context_policy_required", "__guc_add_request"),
	# a context that closes: a new job waits until that is done, and looks again
	("context_close_done", "guc_request_alloc"),
	# the processor's answers: they come in order, and each is for one mark
	("context_wait_for_deregister_to_register",
		"intel_guc_deregister_done_process_msg"),
	("context_destroyed", "intel_guc_deregister_done_process_msg"),
	("context_destroyed", "intel_guc_sched_done_process_msg"),
	("context_pending_enable", "intel_guc_sched_done_process_msg"),
	("context_pending_disable", "intel_guc_sched_done_process_msg"),
}
# goes by its own name when it calls memcpy(), two calls up
COPIES = "intel_crtc_duplicate_state"
FRAME = re.compile(r"^\s+#\d+ (.+?) (\S+?):(\d+)")


def sides(report):
	"""[(marked, writes, bytes, function, file, who called it)] of the two sides"""
	found = []
	# a message of the driver can come between the lines of a report
	lines = [line for line in report.split("\n") if line[:1] in ("", " ")]
	for i, line in enumerate(lines):
		match = SIDE.match(line)
		if match is None:
			continue
		# not memset() of the sanitizer or of a header of the PC, but who called it
		frames = [FRAME.match(below) for below in lines[i + 1:i + 7]
			if "/sanitizer_common" not in below
			and "/string_fortified.h" not in below]
		frame = frames[0] if frames else None
		caller = frames[1] if len(frames) > 1 else None
		copies = [call for call in frames if call and call[1] == COPIES]
		first = FRAME.match(lines[i + 1]) if i + 1 < len(lines) else None
		if copies and first and first[1] == "memcpy":
			frame = copies[0]
		found.append((match[1] != "", match[2].lower() == "write",
			int(match[3]), frame[1] if frame else "?",
			frame[2] if frame else "?", caller[1] if caller else "?"))
	return found


def passes(pair):
	if len(pair) != 2:
		return False
	if any("page_point" in side[3] for side in pair):
		return True
	writer, reader = sorted(pair, key=lambda side: not side[1])
	if (writer[3], reader[3]) in KNOWN:
		return True
	if any(side[0] and side[3] == "store" for side in pair) \
			and any(side[3] in CARD for side in pair):
		return True
	if pair[0][0] and pair[0][3] == "load" and pair[1][1] and pair[1][3] == EMPTIED:
		return True
	if writer[3] == PROGRAM and reader[0] and reader[3] == "load":
		return True
	# the word with how far a context is with the small processor: changed with its
	# lock, and some questions about it are asked without
	if all(side[4].endswith("/uc/intel_guc_submission.c") for side in pair) \
			and writer[2] == 4 and STATE.match(writer[3]) \
			and (reader[3], reader[5]) in ASKED:
		return True
	plain = [side for side in pair if not side[0]]
	if len(plain) != 1:
		return False
	_, writes, size, _, file, _ = plain[0]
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
