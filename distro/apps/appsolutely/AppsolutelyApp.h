/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef APPSOLUTELY_APP_H
#define APPSOLUTELY_APP_H


#include <Application.h>
#include <Message.h>
#include <SupportDefs.h>


class StoreWindow;


/*!	Appsolutely, R5's app store. The engine is HaikuDepot's
	(haikudepot/); this class is the face's side of it: it shows what the
	engine reports (AppUtils::PostReport()) and answers its questions
	(DecisionProvider).
*/
class AppsolutelyApp : public BApplication {
public:
								AppsolutelyApp();
	virtual						~AppsolutelyApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				RefsReceived(BMessage* message);

private:
			bool				_CheckWorkingFiles();
	static	bool				_IsFirstRun();

			void				_ShowAlert(BMessage* message);
			void				_ShowTransportError(BMessage* message);
			void				_AskDecision();
			void				_AnswerDecision(BMessage* message);

private:
			StoreWindow*		fWindow;
			BMessage			fRefs;
				// files to open once there is a window
};


#endif // APPSOLUTELY_APP_H
