/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ARCHIVEFS_CALLER_H
#define ARCHIVEFS_CALLER_H


#include <sys/types.h>


// The uid and group of the thread whose request is being answered. False
// when there is none (then nothing is allowed but to uid 0's own server).
bool archivefs_caller(uid_t* _user, gid_t* _group);


#endif	// ARCHIVEFS_CALLER_H
