/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the runtime loader's dynamic TLS blocks
 * (DynamicThreadVector::operator[], elf_tls.cpp), with the real file and
 * the few Haiku calls it needs from scripts/tls-host.
 *
 * Every unload raises the generation. A thread frees its blocks of the
 * libraries that changed since the generation its vector is at. A new vector
 * has to start at the current generation: when it stayed at 0, the second
 * access in a new thread freed the block of the first one, and the values
 * the thread had just stored were gone.
 *
 * g++ -std=gnu++17 -Iscripts/tls-host -Idistro/rest/headers/private/system \
 *     scripts/test-tls-generation.cpp && ./a.out
 */

#include "../distro/rest/src/system/runtime_loader/elf_tls.cpp"

#include <stdio.h>


static void* sTls[TLS_MAX_KEYS];


void*
tls_get(int32 index)
{
	return sTls[index];
}


void**
tls_address(int32 index)
{
	return &sTls[index];
}


void
tls_set(int32 index, void* value)
{
	sTls[index] = value;
}


status_t
_kern_get_next_area_info(team_id, ssize_t*, area_info*)
{
	// No areas: the static block is not part of this test.
	return -1;
}


status_t
_kern_resize_area(area_id, size_t)
{
	return -1;
}


static int
fail(const char* what)
{
	fprintf(stderr, "fail: %s\n", what);
	return 1;
}


/* The block of a library in this thread as the vector holds it, without
 * making one: element 0 is the Generation. */
static void*
block_of(unsigned dso)
{
	return ((void**)*tls_address(TLS_DYNAMIC_THREAD_VECTOR))[dso + 1];
}


static int*
value_of(unsigned dso)
{
	DynamicThreadVector vector;
	// The Generation is in the thread's TLS slot; destroy_thread_tls()
	// frees it, and LeakSanitizer watches that it does.
	// NOLINTNEXTLINE(clang-analyzer-cplusplus.NewDeleteLeaks)
	return (int*)(vector[dso] + 0);
}


int
main()
{
	static int image[4] = { 11, 0, 0, 0 };
	TLSBlockTemplate block(image, sizeof(int), sizeof(image), 16);
	TLSBlockTemplates& templates = TLSBlockTemplates::Get();

	// Two libraries were unloaded before the thread starts, and two more
	// were loaded after that.
	templates.Unregister(templates.Register(block));
	templates.Unregister(templates.Register(block));
	unsigned first = templates.Register(block);
	unsigned second = templates.Register(block);
	if (templates.GetGeneration(first) == 0)
		return fail("an unload did not raise the generation");

	// The new thread.
	int* value = value_of(first);
	if (value[0] != 11 || value[1] != 0)
		return fail("a new block is not the library's image");
	value[0] = 42;
	value_of(second)[0] = 43;
	if (block_of(first) != value || value_of(first) != value
		|| value[0] != 42)
		return fail("a new thread lost its first block");

	// Another library goes: the thread keeps the blocks of the ones that
	// stayed, also when the vector grows.
	unsigned third = templates.Register(block);
	int* thirdValue = value_of(third);
	thirdValue[0] = 44;
	templates.Unregister(second);
	for (int i = 0; i < 20; i++)
		value_of(templates.Register(block))[0] = 100 + i;
	if (value_of(first) != value || value[0] != 42)
		return fail("an unload freed a block of a loaded library");
	if (value_of(third) != thirdValue || thirdValue[0] != 44)
		return fail("a growing vector lost a block");

	// The block of the library that went is freed at the next access.
	if (block_of(second) != NULL)
		return fail("the block of an unloaded library is still there");

	destroy_thread_tls();
	if (*tls_address(TLS_DYNAMIC_THREAD_VECTOR) != NULL)
		return fail("the vector stays after the thread");

	printf("ok tls generation\n");
	return 0;
}
