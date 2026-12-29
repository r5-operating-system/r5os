/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef FILM_TEST_H
#define FILM_TEST_H


enum {
	kExitGood = 0,
	kExitFailed = 1,
	kExitNoEngine = 2
};


// Decodes each film, or each film in a folder, with the graphics card and with
// the processor, and compares the pictures. Returns the exit code.
int	test_films(char** paths, int count);


#endif	// FILM_TEST_H
