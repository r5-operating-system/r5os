/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The libraries of tls_room_test (GitHub #6615): one source, built with
 * -DDATA_SIZE=<bytes> and, for a library that can only work in the static TLS
 * block, -DINITIAL_EXEC. scripts/build-stability-tests.sh has them all.
 *
 * -DSHARED_DATA=1 makes the library that has the data of the next one, and
 * -DSHARED_DATA=2 the library that uses it, with initial-exec.
 */

#include <string.h>


#ifdef INITIAL_EXEC
#	define MODEL __attribute__((tls_model("initial-exec")))
#else
#	define MODEL
#endif

#if SHARED_DATA == 1
#	define sData tls_room_shared
#	define tls_room_first tls_room_shared_first
#	define tls_room_again tls_room_shared_again
extern "C" {
alignas(64) __thread char tls_room_shared[DATA_SIZE] = "tls room";
}
#elif SHARED_DATA == 2
#	define sData tls_room_shared
extern "C" {
alignas(64) extern __thread char tls_room_shared[DATA_SIZE] MODEL;
}
#else
alignas(64) static __thread char sData[DATA_SIZE] MODEL = "tls room";
#endif


// Whether this thread's data is as new. Then every page of it gets the mark.
extern "C" bool
tls_room_first(char mark)
{
	bool isNew = strcmp(sData, "tls room") == 0 && sData[DATA_SIZE - 1] == 0;
	for (size_t i = 0; i < DATA_SIZE; i += 1024)
		sData[i] = mark;
	sData[DATA_SIZE - 1] = mark;
	return isNew;
}


// Whether this thread's data still has the mark.
extern "C" bool
tls_room_again(char mark)
{
	for (size_t i = 0; i < DATA_SIZE; i += 1024) {
		if (sData[i] != mark)
			return false;
	}
	return sData[DATA_SIZE - 1] == mark;
}
