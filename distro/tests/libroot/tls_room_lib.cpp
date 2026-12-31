/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The libraries of tls_room_test (GitHub #6615): one source, built with
 * -DDATA_SIZE=<bytes> and, for a library that can only work in the static TLS
 * block, -DINITIAL_EXEC. scripts/build-stability-tests.sh has the four.
 */

#include <string.h>


#ifdef INITIAL_EXEC
#	define MODEL __attribute__((tls_model("initial-exec")))
#else
#	define MODEL
#endif

alignas(64) static __thread char sData[DATA_SIZE] MODEL = "tls room";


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
