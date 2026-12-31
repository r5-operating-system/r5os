/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of where the runtime loader puts thread-local data (GitHub
 * #6615), with the real elf_tls.cpp and the few Haiku calls it needs from
 * scripts/tls-host.
 *
 * Every thread here gets what the kernel gives a thread: TLS_AREA_SIZE bytes
 * from its thread pointer on, with a page behind it that cannot be touched, as
 * if the commpage were there. Before #6615 the loader wanted to make that area
 * larger, and gave out addresses behind it when that failed.
 *
 * Each case runs in a process of its own, so it starts with an empty loader.
 *
 * g++ -std=gnu++17 -pthread -Iscripts/tls-host \
 *     -Idistro/rest/headers/private/system scripts/test-tls-blocks.cpp && ./a.out
 */

#include "../distro/rest/src/system/runtime_loader/elf_tls.cpp"

#include <pthread.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <map>


bool gProgramLoaded = false;

static __thread char* sThreadPointer;
static size_t sRoom = TLS_AREA_SIZE;
static bool sNoAreas = false;
static std::atomic<int> sFailures(0);

static pthread_mutex_t sAreasLock = PTHREAD_MUTEX_INITIALIZER;
static std::map<void*, size_t> sAreas;


void*
tls_get(int32 index)
{
	return ((void**)sThreadPointer)[index];
}


void
tls_set(int32 index, void* value)
{
	((void**)sThreadPointer)[index] = value;
}


status_t
_kern_get_next_area_info(team_id, ssize_t* cookie, area_info* info)
{
	if (*cookie != 0)
		return -1;
	*cookie = 1;
	info->address = sThreadPointer;
	info->size = sRoom;
	return B_OK;
}


area_id
_kern_create_area(const char*, void** address, uint32, size_t size, uint32,
	uint32)
{
	if (sNoAreas)
		return B_NO_MEMORY;
	void* memory = mmap(NULL, size, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (memory == MAP_FAILED)
		return B_NO_MEMORY;
	pthread_mutex_lock(&sAreasLock);
	sAreas[memory] = size;
	pthread_mutex_unlock(&sAreasLock);
	*address = memory;
	return 1;
}


static __thread void* sAreaFound;


area_id
_kern_area_for(void* address)
{
	sAreaFound = address;
	return 1;
}


status_t
_kern_delete_area(area_id)
{
	pthread_mutex_lock(&sAreasLock);
	auto found = sAreas.find(sAreaFound);
	if (found != sAreas.end()) {
		munmap(found->first, found->second);
		sAreas.erase(found);
	} else
		sFailures++;
	pthread_mutex_unlock(&sAreasLock);
	return B_OK;
}


void
_kern_debugger(const char* message)
{
	fprintf(stderr, "    stopped: %s\n", message);
	_exit(42);
}


void
_kern_exit_team(status_t)
{
	_exit(43);
}


// #pragma mark - a thread and an image


static void
start_thread()
{
	char* memory = (char*)mmap(NULL, TLS_AREA_SIZE + B_PAGE_SIZE,
		PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (memory == MAP_FAILED
		|| mprotect(memory + TLS_AREA_SIZE, B_PAGE_SIZE, PROT_NONE) != 0) {
		perror("a thread");
		_exit(1);
	}
	sThreadPointer = memory;
	tls_set(TLS_BASE_ADDRESS_SLOT, memory);
	materialize_initial_exec_tls();
}


static void
end_thread()
{
	destroy_thread_tls();
	munmap(sThreadPointer, TLS_AREA_SIZE + B_PAGE_SIZE);
	sThreadPointer = NULL;
}


static char sImage[64] = "the data of an image";
static const size_t kImageSize = sizeof(sImage);


static unsigned
map_image(size_t size, size_t alignment = 16)
{
	// The address in the file first, as load_image() does.
	TLSBlockTemplate block(NULL, std::min(size, kImageSize), size, alignment);
	TLSBlockTemplates& templates = TLSBlockTemplates::Get();
	unsigned dso = templates.Register(block);
	templates.SetBaseAddress(dso, (addr_t)sImage);
	return dso;
}


static unsigned
load(size_t size, size_t alignment = 16)
{
	unsigned dso = map_image(size, alignment);
	TLSBlockTemplates::Get().SetRelocated(dso);
	materialize_initial_exec_tls();
	return dso;
}


static void
unload(unsigned dso)
{
	TLSBlockTemplates::Get().Unregister(dso);
}


static bool
is_static(unsigned dso)
{
	uint64 placement;
	return TLSBlockTemplates::Get().Placement(dso, &placement)
		== r5_tls::kSlotStatic;
}


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "    line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (false)


// The block is as the image has it. Then it gets this thread's own bytes.
static void
use_new(unsigned dso, size_t size, char mark)
{
	char* data = (char*)get_tls_address(dso, 0);
	CHECK(data != NULL);
	if (data == NULL)
		return;
	CHECK(memcmp(data, sImage, std::min(size, kImageSize)) == 0);
	for (size_t i = kImageSize; i < size; i += 61)
		CHECK(data[i] == 0);
	if (size > kImageSize)
		CHECK(data[size - 1] == 0);
	memset(data, mark, size);
}


static void
use_again(unsigned dso, size_t size, char mark)
{
	char* data = (char*)get_tls_address(dso, 0);
	CHECK(data != NULL);
	if (data == NULL)
		return;
	CHECK(data[0] == mark && data[size / 2] == mark
		&& data[size - 1] == mark);
	CHECK(get_tls_address(dso, size - 1) == data + size - 1);
}


// #pragma mark - cases


static void
test_program_start()
{
	start_thread();
	unsigned program = load(200);
	unsigned library = load(300 * 1024, 4096);
	unsigned tooLarge = load(TLS_STATIC_BLOCK_SIZE);
	unsigned last = load(100);
	CHECK(is_static(program) && is_static(library) && is_static(last));
	CHECK(!is_static(tooLarge));

	uint64 offset;
	CHECK(r5_initial_exec_offset(library, 24, 8, &offset) == B_OK);
	CHECK(sThreadPointer + offset == (char*)get_tls_address(library, 32));
	CHECK(((addr_t)get_tls_address(library, 0) & 4095) == 0);
	CHECK(r5_initial_exec_offset(tooLarge, 0, 0, &offset) == B_NO_MEMORY);
	CHECK(r5_initial_exec_offset(unsigned(-1), 0, 0, &offset) == B_OK
		&& offset == 0);

	use_new(program, 200, 1);
	use_new(library, 300 * 1024, 2);
	use_new(tooLarge, TLS_STATIC_BLOCK_SIZE, 3);
	use_new(last, 100, 4);
	use_again(program, 200, 1);
	use_again(library, 300 * 1024, 2);
	use_again(tooLarge, TLS_STATIC_BLOCK_SIZE, 3);
	use_again(last, 100, 4);

	// No thread-local data, and an image that is gone.
	CHECK(get_tls_address(unsigned(-1), 0) == NULL);
	unload(last);
	CHECK(get_tls_address(last, 0) == NULL);
	end_thread();
	CHECK(sAreas.empty());
}


static void
test_old_kernel()
{
	// Only the slots, as an older kernel gives them.
	sRoom = B_PAGE_SIZE;
	start_thread();
	mprotect(sThreadPointer + B_PAGE_SIZE, TLS_AREA_SIZE - B_PAGE_SIZE,
		PROT_NONE);
	unsigned first = load(200);
	unsigned second = load(8);
	CHECK(!is_static(first) && !is_static(second));
	use_new(first, 200, 1);
	use_new(second, 8, 2);
	use_again(first, 200, 1);
	unsigned third = map_image(16);
	uint64 offset;
	CHECK(r5_initial_exec_offset(third, 0, 0, &offset) == B_NO_MEMORY);
	end_thread();
}


static void
test_late_images()
{
	start_thread();
	load(200);
	gProgramLoaded = true;

	// Until the room for ordinary images is used up.
	std::vector<unsigned> images;
	while (images.size() < 1000) {
		unsigned dso = load(40000);
		if (!is_static(dso))
			break;
		images.push_back(dso);
	}
	CHECK(images.size() > 15 && images.size() < 30);

	// There is still room for one that needs it, also a large one.
	unsigned needsStatic = map_image(100000, 64);
	CHECK(!is_static(needsStatic));
	uint64 offset;
	CHECK(r5_initial_exec_offset(needsStatic, 0, 0, &offset) == B_OK);
	CHECK(is_static(needsStatic));
	TLSBlockTemplates::Get().SetRelocated(needsStatic);
	CHECK(sThreadPointer + offset == (char*)get_tls_address(needsStatic, 0));
	use_new(needsStatic, 100000, 9);

	// Not for the next one. That load fails, and what is there goes on.
	unsigned noRoom = map_image(100000);
	CHECK(r5_initial_exec_offset(noRoom, 0, 0, &offset) == B_NO_MEMORY);
	unload(noRoom);

	// One that is used already cannot move.
	unsigned used = load(100000);
	use_new(used, 100000, 10);
	unload(images.back());
	images.pop_back();
	CHECK(r5_initial_exec_offset(used, 0, 0, &offset) == B_NO_MEMORY);
	use_again(used, 100000, 10);

	for (size_t i = 0; i < images.size(); i++)
		use_new(images[i], 40000, (char)(20 + i));
	for (size_t i = 0; i < images.size(); i++)
		use_again(images[i], 40000, (char)(20 + i));
	use_again(needsStatic, 100000, 9);
	end_thread();
	CHECK(sAreas.empty());
}


static void*
start_and_end(void*)
{
	start_thread();
	end_thread();
	return NULL;
}


static void
test_same_load()
{
	// One dlopen() of two libraries: the second one has an initial-exec
	// relocation to the data of the first one, which is large and was
	// relocated before it (relocate_dependencies()).
	start_thread();
	load(200);
	gProgramLoaded = true;
	unsigned base = map_image(100000);
	unsigned user = map_image(300);
	CHECK(!is_static(base));

	// a thread that starts now does not go past them
	pthread_t thread;
	pthread_create(&thread, NULL, start_and_end, NULL);
	pthread_join(thread, NULL);

	uint64 offset;
	CHECK(r5_initial_exec_offset(base, 0, 0, &offset) == B_OK);
	CHECK(is_static(base));
	TLSBlockTemplates::Get().SetRelocated(base);
	TLSBlockTemplates::Get().SetRelocated(user);
	materialize_initial_exec_tls();

	// The initial-exec code reads without a call.
	char* data = sThreadPointer + offset;
	CHECK(memcmp(data, sImage, kImageSize) == 0);
	CHECK(data == (char*)get_tls_address(base, 0));
	use_new(base, 100000, 7);
	use_new(user, 300, 8);
	use_again(base, 100000, 7);
	end_thread();
	CHECK(sAreas.empty());
}


static void
test_alignment()
{
	start_thread();
	const size_t alignments[] = { 1, 16, 64, 4096, 8192, 65536 };
	for (size_t alignment : alignments) {
		unsigned dso = load(500, alignment);
		CHECK(is_static(dso) == (alignment <= B_PAGE_SIZE));
		CHECK(((addr_t)get_tls_address(dso, 0) & (alignment - 1)) == 0);
		use_new(dso, 500, 5);
		use_again(dso, 500, 5);
	}
	end_thread();
	CHECK(sAreas.empty());
}


static void
test_unload()
{
	// A library that is loaded and unloaded again and again takes the same
	// places, and starts new each time. One that stays is left alone.
	start_thread();
	unsigned stays = load(200);
	gProgramLoaded = true;
	unsigned staysDynamic = load(200000);
	use_new(stays, 200, 1);
	use_new(staysDynamic, 200000, 2);
	for (int i = 0; i < 3000; i++) {
		unsigned small = load(5000);
		unsigned large = load(100000);
		CHECK(is_static(small) && !is_static(large));
		use_new(small, 5000, 3);
		use_new(large, 100000, 4);
		use_again(large, 100000, 4);
		unload(small);
		unload(large);
		if (sFailures != 0)
			break;
	}
	use_again(stays, 200, 1);
	use_again(staysDynamic, 200000, 2);
	CHECK(sAreas.size() == 2);
	CHECK(dynamic_blocks()->count <= 4);

	// The block of an unloaded library goes when the next one is made, also
	// if that has another index.
	unsigned first = load(100000);
	unsigned second = load(100000);
	use_new(first, 100000, 5);
	unload(first);
	use_new(second, 100000, 6);
	CHECK(sAreas.size() == 2);
	end_thread();
	CHECK(sAreas.empty());
}


static void
test_fork()
{
	start_thread();
	unsigned small = load(200);
	unsigned large = load(TLS_STATIC_BLOCK_SIZE);
	use_new(small, 200, 1);
	use_new(large, TLS_STATIC_BLOCK_SIZE, 2);
	tls_reinit_after_fork();
	use_again(small, 200, 1);
	use_again(large, TLS_STATIC_BLOCK_SIZE, 2);
	unsigned later = load(300);
	use_new(later, 300, 3);
	use_again(small, 200, 1);
	end_thread();
	CHECK(sAreas.empty());
}


static void
test_no_memory()
{
	start_thread();
	unsigned large = load(TLS_STATIC_BLOCK_SIZE);
	sNoAreas = true;
	get_tls_address(large, 0);
	// Not reached: _kern_debugger() ends the process.
	sFailures++;
}


// #pragma mark - threads


static const int kThreads = 6;
static unsigned sResident[2];
static std::atomic<unsigned> sLoaded[2];
static std::atomic<int> sRound(0);
static std::atomic<int> sBusy(0);
static std::atomic<bool> sStop(false);


static void*
resident_thread(void*)
{
	// Uses two libraries that stay, while others come and go.
	start_thread();
	use_new(sResident[0], 3000, 1);
	use_new(sResident[1], 100000, 2);
	while (!sStop && sFailures == 0) {
		use_again(sResident[0], 3000, 1);
		use_again(sResident[1], 100000, 2);
	}
	end_thread();
	return NULL;
}


static void*
round_thread(void*)
{
	// Uses the two libraries of this round, in a thread that stays.
	start_thread();
	int round = 0;
	while (true) {
		while (sRound == round)
			sched_yield();
		round = sRound;
		if (round < 0)
			break;
		use_new(sLoaded[0], 7000, 3);
		use_new(sLoaded[1], 90000, 4);
		use_again(sLoaded[0], 7000, 3);
		use_again(sLoaded[1], 90000, 4);
		sBusy--;
	}
	end_thread();
	return NULL;
}


static void*
short_thread(void*)
{
	// Starts while a library is being loaded.
	start_thread();
	use_new(sResident[0], 3000, 5);
	use_new(sResident[1], 100000, 6);
	use_again(sResident[0], 3000, 5);
	end_thread();
	return NULL;
}


static void
test_threads()
{
	start_thread();
	load(200);
	gProgramLoaded = true;
	sResident[0] = load(3000);
	sResident[1] = load(100000);

	pthread_t threads[2 * kThreads];
	for (int i = 0; i < kThreads; i++) {
		pthread_create(&threads[2 * i], NULL, resident_thread, NULL);
		pthread_create(&threads[2 * i + 1], NULL, round_thread, NULL);
	}
	for (int round = 1; round <= 1500 && sFailures == 0; round++) {
		pthread_t extra;
		if (round % 8 == 0)
			pthread_create(&extra, NULL, short_thread, NULL);
		sLoaded[0] = load(7000);
		sLoaded[1] = load(90000);
		sBusy = kThreads;
		sRound = round;
		while (sBusy != 0)
			sched_yield();
		unload(sLoaded[0]);
		unload(sLoaded[1]);
		if (round % 8 == 0)
			pthread_join(extra, NULL);
	}
	sStop = true;
	sRound = -1;
	for (pthread_t thread : threads)
		pthread_join(thread, NULL);
	end_thread();
	CHECK(sAreas.empty());
}


static bool
run(const char* name, void (*test)(), int expected = 0)
{
	fflush(NULL);
	pid_t child = fork();
	if (child == 0) {
		test();
		exit(sFailures == 0 ? 0 : 1);
	}
	int status = 0;
	waitpid(child, &status, 0);
	bool ok = WIFEXITED(status) && WEXITSTATUS(status) == expected;
	printf("%s %s", ok ? "ok" : "FAIL", name);
	if (!ok)
		printf(" (status 0x%x)", status);
	printf("\n");
	return ok;
}


int
main()
{
	bool ok = run("images of a program", test_program_start);
	ok &= run("a kernel without the room", test_old_kernel);
	ok &= run("libraries loaded later", test_late_images);
	ok &= run("two libraries in one load", test_same_load);
	ok &= run("alignment", test_alignment);
	ok &= run("load and unload", test_unload);
	ok &= run("fork", test_fork);
	ok &= run("no memory for a block", test_no_memory, 42);
	ok &= run("many threads", test_threads);
	return ok ? 0 : 1;
}
