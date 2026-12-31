/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Thread-local data has room in every thread (GitHub #6615): the main thread,
 * other threads, and threads on a stack that the program made. The runtime
 * loader used to make the stack area larger for it, and gave out an address
 * that is not mapped when something was right behind that area. With
 * DISABLE_ASLR=1, which gcc sets for cc1, that is always so in the main
 * thread.
 *
 *	tls_room_test DIRECTORY [ROUNDS]
 *
 * DIRECTORY has the libraries of tls_room_lib.cpp:
 *	libtlsroom_small.so		400 bytes
 *	libtlsroom_big.so		2 MB, more than the static TLS block
 *	libtlsroom_ie.so		20000 bytes, initial-exec
 *	libtlsroom_iebig.so		2 MB, initial-exec: cannot be loaded
 *	libtlsroom_base.so		90000 bytes, for the next one
 *	libtlsroom_user.so		uses the data of libtlsroom_base.so, initial-exec
 *
 * Run it with and without DISABLE_ASLR=1 (scripts/tls-room-guest.sh).
 */

#include <OS.h>
#include <image.h>

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>


typedef bool (*tls_room_func)(char mark);

struct Library {
	const char*		name;
	tls_room_func	first;
	tls_room_func	again;
};

static Library sLibraries[] = {
	{ "small" }, { "big" }, { "ie" }
};
static const int kLibraryCount = 3;
static const int kThreads = 8;
static const size_t kStackSize = 128 * 1024;
static const size_t kBehindSize = 2 * 1024 * 1024;

static __thread int sOwn = 4711;
static __thread char sOwnArray[30000];

static const char* sDirectory;
static int sRounds = 200;
static int32 sFailures = 0;


static bool
check(bool ok, const char* who, const char* what)
{
	if (!ok)
		atomic_add(&sFailures, 1);
	printf("%s %s: %s\n", ok ? "PASS" : "FAIL", who, what);
	fflush(stdout);
	return ok;
}


// Only a failure is worth a line.
static bool
quiet_check(bool ok, const char* who, const char* what)
{
	return ok || check(false, who, what);
}


static void
library_path(char* path, size_t size, const char* name)
{
	snprintf(path, size, "%s/libtlsroom_%s.so", sDirectory, name);
}


static bool
own_data_is_new()
{
	bool isNew = sOwn == 4711;
	for (size_t i = 0; i < sizeof(sOwnArray); i++)
		isNew = isNew && sOwnArray[i] == 0;
	sOwn = find_thread(NULL);
	memset(sOwnArray, 1, sizeof(sOwnArray));
	return isNew;
}


static void
use_all(const char* who, char mark)
{
	check(own_data_is_new(), who, "the program's own data");
	for (int i = 0; i < kLibraryCount; i++)
		check(sLibraries[i].first(mark + i), who, sLibraries[i].name);
	bool kept = sOwn == find_thread(NULL);
	for (int i = 0; i < kLibraryCount; i++)
		kept = sLibraries[i].again(mark + i) && kept;
	check(kept, who, "everything keeps its value");
}


static void*
other_thread(void* who)
{
	use_all((const char*)who, 40);
	return NULL;
}


// #pragma mark - a stack of our own


struct OwnStack {
	uint8*	stack;
	bool	whole;
};


static void*
own_stack_entry(void* data)
{
	OwnStack* own = (OwnStack*)data;
	thread_info info;
	own->whole = get_thread_info(find_thread(NULL), &info) == B_OK
		&& info.stack_base == own->stack
		&& info.stack_end == own->stack + kStackSize;
	use_all("own stack", 60);
	return NULL;
}


static void
test_own_stack()
{
	// What is behind the stack belongs to somebody else.
	OwnStack own;
	area_id area = create_area("own stack", (void**)&own.stack,
		B_ANY_ADDRESS, kStackSize + kBehindSize, B_NO_LOCK,
		B_READ_AREA | B_WRITE_AREA);
	if (!check(area >= 0, "own stack", "the area"))
		return;
	uint8* behind = own.stack + kStackSize;
	memset(behind, 0x5a, kBehindSize);

	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	pthread_attr_setstack(&attributes, own.stack, kStackSize);
	// Twice: the stack is not new the second time, the data must be.
	for (int i = 0; i < 2; i++) {
		pthread_t thread;
		int error = pthread_create(&thread, &attributes, own_stack_entry, &own);
		if (!check(error == 0, "own stack", "the thread starts"))
			break;
		pthread_join(thread, NULL);
		check(own.whole, "own stack", "the thread has the whole stack");
	}
	pthread_attr_destroy(&attributes);

	bool untouched = true;
	for (size_t i = 0; i < kBehindSize; i++)
		untouched = untouched && behind[i] == 0x5a;
	check(untouched, "own stack", "nothing is written behind it");
	delete_area(area);
}


// #pragma mark - loading


static void
test_same_load()
{
	// One dlopen() loads both. libtlsroom_base.so is relocated first, and is
	// so large that it gets a block per thread if nobody asks for more.
	char path[B_PATH_NAME_LENGTH];
	library_path(path, sizeof(path), "user");
	void* handle = dlopen(path, RTLD_NOW);
	if (!check(handle != NULL, "two libraries", "one dlopen()")) {
		printf("INFO %s\n", dlerror());
		return;
	}
	tls_room_func first = (tls_room_func)dlsym(handle, "tls_room_first");
	tls_room_func again = (tls_room_func)dlsym(handle,
		"tls_room_shared_again");
	if (!check(first != NULL && again != NULL, "two libraries",
			"the functions"))
		return;
	check(first(90), "two libraries", "the data is new");
	check(again(90), "two libraries", "both see the same data");
}


static void
test_no_room()
{
	char path[B_PATH_NAME_LENGTH];
	library_path(path, sizeof(path), "iebig");
	check(access(path, R_OK) == 0, "no room", "the library is there");
	check(dlopen(path, RTLD_NOW) == NULL, "no room", "dlopen() fails");
	image_id image = load_add_on(path);
	printf("INFO no room: load_add_on: %s\n", strerror(image));
	check(image < 0, "no room", "load_add_on() fails");
}


static void*
load_thread(void* data)
{
	// An add-on is a new image each time, also if another thread has it.
	int number = (int)(addr_t)data;
	for (int round = 0; round < sRounds && sFailures == 0; round++) {
		const char* name = sLibraries[(round + number) % kLibraryCount].name;
		char path[B_PATH_NAME_LENGTH];
		library_path(path, sizeof(path), name);
		image_id image = load_add_on(path);
		if (!quiet_check(image >= 0, "load and unload", "load_add_on()")) {
			printf("INFO %s: %s\n", name, strerror(image));
			break;
		}
		tls_room_func first;
		tls_room_func again;
		if (!quiet_check(get_image_symbol(image, "tls_room_first",
					B_SYMBOL_TYPE_TEXT, (void**)&first) == B_OK
				&& get_image_symbol(image, "tls_room_again",
					B_SYMBOL_TYPE_TEXT, (void**)&again) == B_OK,
				"load and unload", "the functions"))
			break;
		char mark = (char)(1 + (round + number) % 100);
		quiet_check(first(mark), "load and unload", "new data");
		snooze(round % 5 * 100);
		quiet_check(again(mark), "load and unload", "the data stays");
		quiet_check(unload_add_on(image) == B_OK, "load and unload",
			"unload_add_on()");
	}
	return NULL;
}


static void*
start_thread_loop(void*)
{
	// Threads that start while the others load and unload.
	for (int round = 0; round < sRounds && sFailures == 0; round++) {
		pthread_t thread;
		if (!quiet_check(pthread_create(&thread, NULL, [](void*) -> void* {
				quiet_check(own_data_is_new(), "new thread", "its own data");
				quiet_check(sLibraries[0].first(3) && sLibraries[2].first(4)
						&& sLibraries[0].again(3) && sLibraries[2].again(4),
					"new thread", "the libraries' data");
				return NULL;
			}, NULL) == 0, "new thread", "pthread_create()"))
			break;
		pthread_join(thread, NULL);
	}
	return NULL;
}


static void
test_load_unload()
{
	bigtime_t start = system_time();
	pthread_t threads[kThreads + 1];
	int count = 0;
	for (; count < kThreads; count++) {
		pthread_create(&threads[count], NULL, load_thread,
			(void*)(addr_t)count);
	}
	pthread_create(&threads[count++], NULL, start_thread_loop, NULL);
	for (int i = 0; i < count; i++)
		pthread_join(threads[i], NULL);
	printf("INFO load and unload: %d times in %d threads, %d ms\n", sRounds,
		kThreads, (int)((system_time() - start) / 1000));
	check(sFailures == 0, "load and unload", "in many threads");
}


static void
test_fork()
{
	fflush(stdout);
	pid_t child = fork();
	if (child == 0) {
		bool ok = sOwn != 4711;
		for (int i = 0; i < kLibraryCount; i++)
			ok = sLibraries[i].again(20 + i) && ok;
		_exit(ok ? 0 : 1);
	}
	int status = -1;
	waitpid(child, &status, 0);
	check(child > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0, "fork",
		"the child has the data");
}


static void
print_layout()
{
	area_info stack;
	if (get_area_info(area_for(&stack), &stack) != B_OK)
		return;
	addr_t end = (addr_t)stack.address + stack.size;
	area_info info;
	area_info next;
	next.address = NULL;
	ssize_t cookie = 0;
	while (get_next_area_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		if ((addr_t)info.address >= end
			&& (next.address == NULL || info.address < next.address))
			next = info;
	}
	if (next.address == NULL)
		printf("INFO nothing is behind the main stack\n");
	else {
		printf("INFO \"%s\" is %" B_PRIuADDR " bytes behind the main stack\n",
			next.name, (addr_t)next.address - end);
	}
}


int
main(int argc, char** argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s DIRECTORY [ROUNDS]\n", argv[0]);
		return 2;
	}
	sDirectory = argv[1];
	if (argc > 2)
		sRounds = atoi(argv[2]);
	const char* disabled = getenv("DISABLE_ASLR");
	printf("INFO DISABLE_ASLR=%s\n", disabled != NULL ? disabled : "");
	print_layout();

	for (int i = 0; i < kLibraryCount; i++) {
		char path[B_PATH_NAME_LENGTH];
		library_path(path, sizeof(path), sLibraries[i].name);
		void* handle = dlopen(path, RTLD_NOW);
		if (handle != NULL) {
			sLibraries[i].first = (tls_room_func)dlsym(handle,
				"tls_room_first");
			sLibraries[i].again = (tls_room_func)dlsym(handle,
				"tls_room_again");
		} else
			printf("INFO %s\n", dlerror());
		if (!check(sLibraries[i].first != NULL && sLibraries[i].again != NULL,
				"load", sLibraries[i].name))
			return 1;
	}

	use_all("main thread", 20);
	pthread_t thread;
	pthread_create(&thread, NULL, other_thread, (void*)"other thread");
	pthread_join(thread, NULL);
	test_own_stack();
	test_same_load();
	test_no_room();
	test_load_unload();
	test_fork();

	bool kept = sOwn == find_thread(NULL);
	for (int i = 0; i < kLibraryCount; i++)
		kept = sLibraries[i].again(20 + i) && kept;
	check(kept, "main thread", "its data is as it was");

	printf("%s %d failures\n", sFailures == 0 ? "PASS all," : "FAIL",
		(int)sFailures);
	return sFailures == 0 ? 0 : 1;
}
