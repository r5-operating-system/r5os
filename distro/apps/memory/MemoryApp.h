/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory, find the pairs (docs/design/PAIRS.md): Haiku's Pairs with the
 * look of Doubles.
 */
#ifndef MEMORY_APP_H
#define MEMORY_APP_H


#include <Application.h>

#include "MemoryIcons.h"


extern const char* kMemorySignature;


class MemoryApp : public BApplication {
public:
								MemoryApp();

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
			MemoryIcons			fIcons;
				// the card faces, for as long as Memory runs
};


#endif	// MEMORY_APP_H
