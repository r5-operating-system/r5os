/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Three faults in Haiku's kits of December 2026 that R5 does not take over
	(#6329): BBufferIO::SetSize(), BNetBuffer::AppendMessage() and
	BMimeType::SetTo(). Run by scripts/test-kits-merge.sh, which takes the two
	functions of BMimeType out of MimeType.cpp.
*/


#include <BufferIO.h>
#include <DataIO.h>
#include <Message.h>

#include "NetBuffer.h"

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>


static int sFailed = 0;


static void
check(bool condition, const char* what)
{
	if (condition)
		return;
	printf("FAILED: %s\n", what);
	sFailed++;
}


#define B_MIME_TYPE_LENGTH 240

class BMimeType {
public:
	BMimeType() : fType(NULL), fCStatus(B_NO_INIT) {}
	~BMimeType() { Unset(); }
	status_t SetTo(const char* mimeType);
	void Unset();
	status_t InitCheck() const { return fCStatus; }
	const char* Type() const { return fType; }
	static bool IsValid(const char* type) { return strchr(type, ' ') == NULL; }

private:
	char* fType;
	status_t fCStatus;
};

#include "mime_functions.h"


static void
test_buffer_io()
{
	BMallocIO file;
	const std::string old(3000, 'o');
	file.Write(old.data(), old.size());

	BBufferIO buffer(&file, 1024, false);
	char piece[600];
	memset(piece, 'n', sizeof(piece));
	check(buffer.WriteAt(2000, piece, sizeof(piece)) == (ssize_t)sizeof(piece),
		"write into the buffer");
	check(buffer.SetSize(2100) == B_OK, "make the file shorter");
	check(buffer.Flush() == B_OK, "write the buffer to the file");

	std::string expected = old.substr(0, 2000) + std::string(100, 'n');
	check(file.BufferLength() == expected.size()
		&& memcmp(file.Buffer(), expected.data(), expected.size()) == 0,
		"the file has what was written before its new end");
}


static void
test_net_buffer()
{
	BMessage message('test');
	message.AddInt32("number", 42);
	BNetBuffer buffer;
	check(buffer.AppendMessage(message) == B_OK, "append a message");
	check(buffer.Size() == (size_t)message.FlattenedSize(),
		"the buffer has the size of the message");

	BMessage back;
	int32 number = 0;
	check(back.Unflatten(reinterpret_cast<const char*>(buffer.Data())) == B_OK
		&& back.what == 'test' && back.FindInt32("number", &number) == B_OK
		&& number == 42, "the message comes back");
}


static void
test_mime_type()
{
	BMimeType type;
	check(type.SetTo("text/plain") == B_OK, "a valid type");
	check(type.SetTo("not valid") == B_BAD_VALUE, "an invalid type");
	check(type.SetTo("text/plain") == B_OK && type.InitCheck() == B_OK
		&& strcmp(type.Type(), "text/plain") == 0,
		"the first type again, after an invalid one");
}


int
main()
{
	test_buffer_io();
	test_net_buffer();
	test_mime_type();
	if (sFailed == 0)
		printf("kits: all passed\n");
	return sFailed == 0 ? 0 : 1;
}
