/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience, the classic card game (docs/design/PATIENCE.md).
 */
#ifndef PATIENCE_APP_H
#define PATIENCE_APP_H


#include <Application.h>


extern const char* kPatienceSignature;


class PatienceApp : public BApplication {
public:
								PatienceApp();

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();
	virtual	void				MessageReceived(BMessage* message);
};


#endif	// PATIENCE_APP_H
