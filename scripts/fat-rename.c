/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * rename(2) and nothing else, for scripts/fat-names-guest.sh. GNU mv refuses
 * a case-only rename on FAT itself ("are the same file") before it calls
 * rename(), so it cannot test the driver. Built with the cross compiler:
 *   x86_64-unknown-haiku-gcc -O2 -Wall -o fatrn scripts/fat-rename.c
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>


int
main(int argc, char** argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: fatrn FROM TO\n");
		return 2;
	}
	if (rename(argv[1], argv[2]) != 0) {
		fprintf(stderr, "fatrn: %s -> %s: %s\n", argv[1], argv[2], strerror(errno));
		return 1;
	}
	return 0;
}
