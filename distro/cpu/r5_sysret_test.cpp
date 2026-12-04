/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A system call that returns to a RIP the CPU cannot jump to must give the
 * program a signal, not a kernel panic. A signal handler sets the RIP of
 * the interrupted code to a non-canonical address and returns; the kernel
 * leaves through the return from the signal handler. The child must die of
 * SIGSEGV (or catch it). The same is done with a canonical kernel address.
 * x86_64 only.
 */


#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>


static uint64_t sTarget;


static void
segv_handler(int signal, siginfo_t* info, void* context)
{
	// Reached through an ordinary fault in user mode: the kernel survived.
	static const char kMessage[] = "child: SIGSEGV caught\n";
	write(STDOUT_FILENO, kMessage, sizeof(kMessage) - 1);
	_exit(0);
}


static void
usr1_handler(int signal, siginfo_t* info, void* _context)
{
	ucontext_t* context = (ucontext_t*)_context;
	context->uc_mcontext.rip = sTarget;
}


static int
run_child(uint64_t target, const char* label)
{
	pid_t child = fork();
	if (child < 0) {
		printf("r5_sysret_test FAIL fork\n");
		return 1;
	}
	if (child == 0) {
		sTarget = target;

		struct sigaction action;
		memset(&action, 0, sizeof(action));
		action.sa_flags = SA_SIGINFO;
		action.sa_sigaction = segv_handler;
		sigaction(SIGSEGV, &action, NULL);
		action.sa_sigaction = usr1_handler;
		sigaction(SIGUSR1, &action, NULL);

		raise(SIGUSR1);
		// Not reached: the return from the handler jumps to sTarget.
		static const char kMessage[] = "child: came back\n";
		write(STDOUT_FILENO, kMessage, sizeof(kMessage) - 1);
		_exit(2);
	}

	int status = 0;
	if (waitpid(child, &status, 0) != child) {
		printf("r5_sysret_test FAIL %s waitpid\n", label);
		return 1;
	}
	if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
		printf("r5_sysret_test %s ok (SIGSEGV caught)\n", label);
		return 0;
	}
	if (WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV) {
		printf("r5_sysret_test %s ok (killed by SIGSEGV)\n", label);
		return 0;
	}
	printf("r5_sysret_test FAIL %s status 0x%x\n", label, status);
	return 1;
}


int
main()
{
	int failures = 0;
	// Just above the 47-bit user half: not canonical.
	failures += run_child(0x0000800000001000ULL, "non-canonical");
	// High non-canonical value.
	failures += run_child(0x8000000000000000ULL, "non-canonical high");
	// Canonical, but kernel half: a fault in user mode.
	failures += run_child(0xffff800000001000ULL, "kernel address");

	if (failures == 0)
		printf("r5_sysret_test PASS\n");
	return failures == 0 ? 0 : 1;
}
