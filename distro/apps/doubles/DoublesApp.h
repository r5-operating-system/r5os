/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles, a sliding number game (docs/design/DOUBLES.md).
 */
#ifndef DOUBLES_APP_H
#define DOUBLES_APP_H


#include <Application.h>


extern const char* kDoublesSignature;


class DoublesApp : public BApplication {
public:
								DoublesApp();

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();
	virtual	void				MessageReceived(BMessage* message);
};


#endif	// DOUBLES_APP_H
