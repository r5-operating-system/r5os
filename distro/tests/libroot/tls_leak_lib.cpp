// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Library for tls_leak_test (GitHub #4700). Built twice, as libtlsleak_a.so
// (stays loaded) and libtlsleak_b.so (loaded and unloaded in a loop). The
// counter is general-dynamic TLS, so every call goes through __tls_get_addr.
// It has no destructor, so dlclose() really unloads the library.

static __thread long sCounter;
static __thread long sMark = 0x5a;
	// a TLS image with bytes to copy, not only zeroes. Kept small: every
	// load still adds the image to the static block of each thread that
	// uses it, because slots and their space are not reused.


extern "C" long
tls_leak_bump()
{
	if (sMark != 0x5a)
		return -1;
	return ++sCounter;
}
