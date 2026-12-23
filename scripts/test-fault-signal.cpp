/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * A fault the program cannot ignore (send_signal_to_thread_forced(), Haiku
 * hrev60600; R5's send_fault_signal() before that): a SIGSEGV that is
 * ignored or blocked would come back for ever, so its handler becomes the
 * default, which ends the team, and it is unblocked, before it is sent.
 */

#include <stdio.h>
#include <string.h>

static int
load(const char* path, char* text, size_t cap)
{
	FILE* file = fopen(path, "rb");
	if (file == NULL)
		return 0;
	size_t n = fread(text, 1, cap - 1, file);
	fclose(file);
	text[n] = 0;
	return 1;
}

static int
fail(const char* what)
{
	fprintf(stderr, "fail: %s\n", what);
	return 1;
}


static bool
in_order(const char* text, const char** marks, int count)
{
	for (int i = 0; i < count; i++) {
		text = strstr(text, marks[i]);
		if (text == NULL) {
			fail(marks[i]);
			return false;
		}
	}
	return true;
}


int
main()
{
	static char text[700000];
	if (!load("distro/kernel/src/system/kernel/signal.cpp", text, sizeof(text)))
		return fail("signal.cpp");
	char* fn = strstr(text,
		"\nsend_signal_to_thread_forced(Thread* thread, const Signal& signal)\n{");
	char* next = fn != NULL ? strstr(fn, "\n}\n") : NULL;
	if (fn == NULL || next == NULL)
		return fail("send_signal_to_thread_forced() is gone");
	*next = 0;
	const char* forced[] = {
		"thread->team_lock",
		"teamHandler.sa_handler == SIG_IGN",
		"(thread->sig_block_mask & mask) != 0",
		"teamHandler.sa_handler = SIG_DFL",
		"thread->sig_block_mask &= ~mask",
		"send_signal_to_thread_locked("
	};
	if (!in_order(fn, forced, 6))
		return 1;
	if (!load("distro/kernel/src/system/kernel/vm/vm.cpp", text, sizeof(text)))
		return fail("vm.cpp");
	const char* fault[] = {
		"signal.SetAddress((void*)address)",
		"send_signal_to_thread_forced(thread, signal)",
		"return B_HANDLED_INTERRUPT"
	};
	if (!in_order(text, fault, 3))
		return 1;
	printf("ok fault signal\n");
	return 0;
}
