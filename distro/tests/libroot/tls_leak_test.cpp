// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// TLS memory and correctness across dlopen()/dlclose() (GitHub #4700).
//
// libtlsleak_a.so stays loaded. Four threads call its TLS counter without
// pause, through __tls_get_addr, and check that it counts 1, 2, 3, ... in
// each thread while the main thread loads and unloads libtlsleak_b.so in a
// loop. Every load, the main thread checks that the new library's counter
// starts at 1. Every 16 loads a new thread starts while the library is
// loaded and counts it too, and another thread starts and ends without
// touching TLS. At the end a fork()ed child counts both libraries, then
// execs /bin/true.
//
// Memory: the sum of the team's areas after a tenth of the loads and at the
// end. Before #4700 each load and each unload left a copy of the TLS
// placement table behind, so 3000 loads grew by tens of megabytes. Now the
// growth is a few bytes per load (one slot) plus the library's TLS in each
// thread's static block, and the test fails above 4 MB.
//
// Build (scripts/build-stability-tests.sh):
//   x86_64-unknown-haiku-g++ -shared -fPIC -o libtlsleak_a.so tls_leak_lib.cpp
//   x86_64-unknown-haiku-g++ -shared -fPIC -o libtlsleak_b.so tls_leak_lib.cpp
//   x86_64-unknown-haiku-g++ -o tls_leak_test tls_leak_test.cpp
// Run next to the two libraries: ./tls_leak_test [loads]

#include <OS.h>

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>


typedef long (*bump_func)();

static const int kHammerThreads = 4;
static const off_t kMaxGrowth = 4 * 1024 * 1024;

static bump_func sResidentBump;
static int32 sStop;
static int32 sFailed;
static int64 sHammerCalls;


static void
fail(const char* what, long got, long expected)
{
	printf("FAIL %s: got %ld, expected %ld\n", what, got, expected);
	atomic_add(&sFailed, 1);
}


static off_t
team_memory()
{
	off_t total = 0;
	area_info info;
	ssize_t cookie = 0;
	while (get_next_area_info(B_CURRENT_TEAM, &cookie, &info) == B_OK)
		total += info.ram_size;
	return total;
}


static void*
hammer(void*)
{
	long expected = 0;
	while (atomic_get(&sStop) == 0) {
		long got = sResidentBump();
		expected++;
		if (got != expected) {
			fail("resident counter in a hammer thread", got, expected);
			return NULL;
		}
	}
	atomic_add64(&sHammerCalls, expected);
	return NULL;
}


static void*
newcomer(void* data)
{
	// Starts while libtlsleak_b.so is loaded: the thread copies its TLS
	// image at start or on the first call.
	bump_func bump = (bump_func)data;
	for (long expected = 1; expected <= 3; expected++) {
		long got = bump();
		if (got != expected) {
			fail("loaded counter in a new thread", got, expected);
			break;
		}
	}
	long got = sResidentBump();
	if (got != 1)
		fail("resident counter in a new thread", got, 1);
	return NULL;
}


static void*
idle(void*)
{
	// A thread that never touches TLS.
	return NULL;
}


int
main(int argc, char** argv)
{
	int loads = argc > 1 ? atoi(argv[1]) : 3000;
	if (loads < 10)
		loads = 10;

	char directory[B_PATH_NAME_LENGTH];
	strlcpy(directory, argv[0], sizeof(directory));
	char* slash = strrchr(directory, '/');
	if (slash != NULL)
		*slash = '\0';
	else
		strlcpy(directory, ".", sizeof(directory));
	char residentPath[B_PATH_NAME_LENGTH];
	char cyclePath[B_PATH_NAME_LENGTH];
	snprintf(residentPath, sizeof(residentPath), "%s/libtlsleak_a.so",
		directory);
	snprintf(cyclePath, sizeof(cyclePath), "%s/libtlsleak_b.so", directory);

	void* resident = dlopen(residentPath, RTLD_NOW);
	if (resident == NULL) {
		printf("FAIL dlopen %s: %s\n", residentPath, dlerror());
		return 1;
	}
	sResidentBump = (bump_func)dlsym(resident, "tls_leak_bump");
	if (sResidentBump == NULL) {
		printf("FAIL dlsym in %s\n", residentPath);
		return 1;
	}

	pthread_t hammers[kHammerThreads];
	for (int i = 0; i < kHammerThreads; i++)
		pthread_create(&hammers[i], NULL, hammer, NULL);

	off_t early = 0;
	bigtime_t start = system_time();
	for (int load = 1; load <= loads && atomic_get(&sFailed) == 0; load++) {
		void* handle = dlopen(cyclePath, RTLD_NOW);
		if (handle == NULL) {
			printf("FAIL load %d: dlopen: %s\n", load, dlerror());
			atomic_add(&sFailed, 1);
			break;
		}
		bump_func bump = (bump_func)dlsym(handle, "tls_leak_bump");
		if (bump == NULL) {
			printf("FAIL load %d: dlsym\n", load);
			atomic_add(&sFailed, 1);
			break;
		}
		for (long expected = 1; expected <= 2; expected++) {
			long got = bump();
			if (got != expected)
				fail("loaded counter in the main thread", got, expected);
		}
		if (load % 16 == 0) {
			pthread_t thread;
			pthread_create(&thread, NULL, newcomer, (void*)bump);
			pthread_join(thread, NULL);
			pthread_create(&thread, NULL, idle, NULL);
			pthread_join(thread, NULL);
		}
		dlclose(handle);

		if (load == loads / 10)
			early = team_memory();
	}
	off_t late = team_memory();
	bigtime_t elapsed = system_time() - start;

	atomic_set(&sStop, 1);
	for (int i = 0; i < kHammerThreads; i++)
		pthread_join(hammers[i], NULL);

	// fork(): the child has only this thread, and counts on.
	long mainCount = sResidentBump();
	pid_t child = fork();
	if (child == 0) {
		long got = sResidentBump();
		if (got != mainCount + 1) {
			printf("FAIL resident counter after fork: got %ld, expected "
				"%ld\n", got, mainCount + 1);
			_exit(2);
		}
		void* handle = dlopen(cyclePath, RTLD_NOW);
		bump_func bump = handle != NULL
			? (bump_func)dlsym(handle, "tls_leak_bump") : NULL;
		if (bump == NULL || bump() != 1) {
			printf("FAIL loaded counter after fork\n");
			_exit(3);
		}
		dlclose(handle);
		execl("/bin/true", "true", (char*)NULL);
		_exit(4);
	}
	int status = 0;
	if (child < 0 || waitpid(child, &status, 0) != child
		|| !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		printf("FAIL fork child: status 0x%x\n", status);
		atomic_add(&sFailed, 1);
	}

	off_t growth = late - early;
	printf("%d loads in %lld ms, %lld calls in the hammer threads\n", loads,
		(long long)(elapsed / 1000), (long long)sHammerCalls);
	printf("team memory after %d loads %lld KiB, at the end %lld KiB, "
		"growth %lld KiB\n", loads / 10, (long long)(early / 1024),
		(long long)(late / 1024), (long long)(growth / 1024));
	if (growth > kMaxGrowth) {
		printf("FAIL memory grew by more than %lld KiB\n",
			(long long)(kMaxGrowth / 1024));
		atomic_add(&sFailed, 1);
	}

	dlclose(resident);
	if (atomic_get(&sFailed) != 0) {
		printf("FAIL\n");
		return 1;
	}
	printf("PASS\n");
	return 0;
}
