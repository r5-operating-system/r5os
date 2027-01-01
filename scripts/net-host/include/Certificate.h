/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md).
#ifndef _CERTIFICATE_H
#define _CERTIFICATE_H


#include <SupportDefs.h>


class BCertificate {
public:
								BCertificate() {}
								BCertificate(const BCertificate& other) {}
			bool				operator==(const BCertificate& other) const
									{ return true; }
};


#endif	// _CERTIFICATE_H
