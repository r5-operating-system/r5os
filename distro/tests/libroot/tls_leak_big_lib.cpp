// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Library for tls_leak_test (GitHub #5337): a large TLS image (64 KiB) with
// an alignment of 64, loaded and unloaded in a loop. Without reuse of the
// static TLS space, every load added 64 KiB to the stack area of each
// thread that touched it.

#include <stdint.h>


alignas(64) static __thread char sBig[65536] = { 7 };


// Returns how often this thread touched this load of the library (1, 2,
// ...), -1 if the image was not copied, -2 if it is not aligned to 64.
extern "C" long
tls_leak_big_touch()
{
	if (((uintptr_t)sBig & 63) != 0)
		return -2;
	if (sBig[0] != 7)
		return -1;
	return ++sBig[sizeof(sBig) - 1];
}
