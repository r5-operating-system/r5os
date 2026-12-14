/*
 * Copyright 2021, Jérôme Duval, jerome.duval@gmail.com.
 * Distributed under the terms of the MIT License.
 *
 * The zero byte of the canary is from air/OS (airos-works/haiku) 73abe38,
 * copyright 2026 jmgasper, MIT, in an SPDX snippet.
 */


#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/cdefs.h>

#include "private/system/symbol_visibility.h"


extern "C" {

long __stack_chk_guard = 0;


void
__init_stack_protector()
{
	if (__stack_chk_guard != 0)
		return;

	int status = getentropy(&__stack_chk_guard, sizeof(__stack_chk_guard));
	if (status != 0) {
		unsigned char* p = (unsigned char *)&__stack_chk_guard;
		p[0] = 0;
		p[1] = 0;
		p[2] = '\n';
		p[3] = 0xff;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// As glibc does: the first byte in memory is zero, so that a string
	// function that overflows into the canary cannot read it out or write it
	// back. (The fallback value above starts with one already.)
	((unsigned char*)&__stack_chk_guard)[0] = 0;
	if (__stack_chk_guard == 0)
		__stack_chk_guard = 0xff00;
	// SPDX-SnippetEnd
}


void
__stack_chk_fail()
{
	HIDDEN_FUNCTION(__stack_chk_fail_local);
	sigset_t mask;
	sigfillset(&mask);
	sigdelset(&mask, SIGABRT);
	sigprocmask(SIG_BLOCK, &mask, NULL);

	abort();
}

}

extern "C" void __stack_chk_fail_local() HIDDEN_FUNCTION_ATTRIBUTE;
__weak_reference(__stack_chk_fail, __stack_chk_fail_local);
