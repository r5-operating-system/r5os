/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md).
#ifndef _KEY_H
#define _KEY_H


#include <String.h>
#include <SupportDefs.h>


enum BKeyPurpose {
	B_KEY_PURPOSE_WEB = 3
};


enum BKeyType {
	B_KEY_TYPE_PASSWORD = 2
};


class BKey {
public:
								BKey() {}
			const uint8*		Data() const
									{ return (const uint8*)fData.String(); }
			size_t				DataLength() const
									{ return fData.Length(); }

			BString				fIdentifier;
			BString				fSecondaryIdentifier;
			BString				fData;
};


class BPasswordKey : public BKey {
public:
								BPasswordKey() {}
								BPasswordKey(const char* password,
									BKeyPurpose purpose,
									const char* identifier,
									const char* secondaryIdentifier = NULL)
								{
									fData = password;
									fIdentifier = identifier;
									fSecondaryIdentifier
										= secondaryIdentifier;
								}
			const char*			Password() const { return fData.String(); }
};


#endif	// _KEY_H
