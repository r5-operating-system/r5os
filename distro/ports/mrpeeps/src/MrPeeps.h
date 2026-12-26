/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the files of Mr. Peeps share.
 */
#ifndef MR_PEEPS_H
#define MR_PEEPS_H


#include <SupportDefs.h>


extern const char* const kSignature;

enum {
	kMsgNew = 'mpnw',
	kMsgEdit = 'mped',
	kMsgEditDone = 'mpdn',
	kMsgFormChanged = 'mpfc',
	kMsgMail = 'mpml',
	kMsgWeb = 'mpwb',
	kMsgPhotoFile = 'mpph',
		// "refs": what was dropped on the picture, or chosen
	kMsgAbout = 'mpab'
};


#endif	// MR_PEEPS_H
