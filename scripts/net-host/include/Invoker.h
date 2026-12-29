/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): the message goes to a
// function of the test.
#ifndef _INVOKER_H
#define _INVOKER_H


#include <Message.h>


class BInvoker {
public:
								BInvoker(BMessage* message,
									void (*target)(const BMessage&))
									: fMessage(message), fTarget(target) {}
	virtual						~BInvoker() { delete fMessage; }

			BMessage*			Message() const { return fMessage; }
	virtual	status_t			Invoke(BMessage* message = NULL)
								{
									fTarget(message != NULL
										? *message : *fMessage);
									return B_OK;
								}

private:
			BMessage*			fMessage;
			void				(*fTarget)(const BMessage&);
};


#endif	// _INVOKER_H
