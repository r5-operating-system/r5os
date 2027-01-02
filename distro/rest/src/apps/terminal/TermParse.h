/*
 * Copyright 2013, Haiku, Inc. All rights reserved.
 * Copyright (c) 2003-4 Kian Duffy <myob@users.sourceforge.net>
 * Parts Copyright (C) 1998,99 Kazuho Okui and Takashi Murai. 
 *
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Kian Duffy, myob@users.sourceforge.net
 *		Siarzhuk Zharski, zharik@gmx.li
 */
#ifndef TERMPARSE_H
#define TERMPARSE_H


#include "TermConst.h"

#include <Handler.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Locker.h>
// SPDX-SnippetEnd
#include <OS.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <String.h>
// SPDX-SnippetEnd


#define READ_BUF_SIZE 2048
	// pty read buffer size
#define MIN_PTY_BUFFER_SPACE	16
	// minimal space left before the reader tries to read more
#define ESC_PARSER_BUFFER_SIZE	64
	// size of the parser buffer


class TerminalBuffer;

class TermParse : public BHandler {
public:
	TermParse(int fd);
	~TermParse();

	status_t StartThreads(TerminalBuffer *view);
	status_t StopThreads();

private:
	inline uchar _NextParseChar();

	// Initialize TermParse and PtyReader thread.
	status_t _InitTermParse();
	status_t _InitPtyReader();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t _InitPtyWriter();
	// SPDX-SnippetEnd

	void _StopTermParse();
	void _StopPtyReader();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void _StopPtyWriter();
	// SPDX-SnippetEnd

	int32 EscParse();
	int32 PtyReader();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32 PtyWriter();
	// SPDX-SnippetEnd

	void DumpState(int *groundtable, int *parsestate, uchar c);

	static int32 _ptyreader_thread(void *);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	static int32 _ptywriter_thread(void *);
	// SPDX-SnippetEnd
	static int32 _escparse_thread(void *);

	status_t _ReadParserBuffer();

	// Selected character sets for VT100 G0 - G3
	const char** fCharacterSets[4];
	// Selected character sets for VT220 GL and GR
	int fCurrentGL;
	int fCurrentGR;
	const char** fSavedCharacterSets[4];
	int fSavedGL;
	int fSavedGR;

	void _SaveCursor();
	void _RestoreCursor();
	void _DeviceStatusReport(int n);
	void _DecReqTermParms(int value);
	void _DecPrivateModeSet(int value);
	void _DecPrivateModeReset(int value);
	void _DecPrivateModeRequest(int value);
	void _DecSoftTerminalReset();
	void _AnsiModeRequest(int value);
	int* _GuessGroundTable(int encoding);
	void _ProcessOperatingSystemControls(uchar* params);
	void _WriteReply(BString &reply);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void _WriteReply(const char* reply);
	// SPDX-SnippetEnd
	void _EmptyParseBuffer(bool osc);

	int fFd;

	thread_id fParseThread;
	thread_id fReaderThread;
	sem_id fReaderSem;
	sem_id fReaderLocker;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	thread_id fWriterThread;
	sem_id fWriterSem;
	BLocker fReplyLock;
	BString fReplies;
		// not written yet, protected by fReplyLock
	// SPDX-SnippetEnd

	uint fBufferPosition;
	uchar fReadBuffer[READ_BUF_SIZE];
	int32 fReadBufferSize;

	uchar fParserBuffer[ESC_PARSER_BUFFER_SIZE];
	int32 fParserBufferSize;
	int32 fParserBufferOffset;

	TerminalBuffer *fBuffer;

	bool fQuitting;
};

#endif // TERMPARSE_H
