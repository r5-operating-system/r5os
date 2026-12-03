/*
 * Copyright 2021 Haiku, inc.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#ifndef HTTP_TEST_H
#define HTTP_TEST_H


#include <HttpSession.h>
#include <TestCase.h>
#include <TestSuite.h>
#include <tools/cppunit/ThreadedTestCase.h>

#include "HttpDebugLogger.h"
#include "TestServer.h"

using BPrivate::Network::BHttpSession;


class HttpProtocolTest : public BTestCase
{
public:
								HttpProtocolTest();

			void				HttpFieldsTest();
			void				HttpMethodTest();
			void				HttpRequestTest();
			void				HttpTimeTest();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// Ported from RenkuOS 2e7652d0d2/db7a77806e.
			void				HttpParserFramingTest();
			// SPDX-SnippetEnd

	static	void				AddTests(BTestSuite& suite);
};


class HttpIntegrationTest : public BThreadedTestCase
{
public:
								HttpIntegrationTest(TestServerMode mode);

	virtual	void				setUp() override;
	virtual	void				tearDown() override;

			void				HostAndNetworkFailTest();
			void				GetTest();
			void				GetWithBufferTest();
			void				HeadTest();
			void				NoContentTest();
			void				AutoRedirectTest();
			void				BasicAuthTest();
			void				StopOnErrorTest();
			void				RequestCancelTest();
			void				PostTest();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// Ported from RenkuOS 2e7652d0d2/db7a77806e.
			void				MalformedFramingTest();
			// SPDX-SnippetEnd

	static	void				AddTests(BTestSuite& suite);

private:
			TestServer			fTestServer;
			BHttpSession		fSession;
			HttpDebugLogger*	fLogger;
			BMessenger			fLoggerMessenger;
};

#endif
