/*
 * Copyright 2017, Andrew Lindesay <apl@lindesay.co.nz>
 * Distributed under the terms of the MIT License.
 */


#include <Json.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <JsonMessageWriter.h>
#include <JsonTextWriter.h>
// SPDX-SnippetEnd

#include <DataIO.h>
#include <String.h>

#include <TestSuiteAddon.h>
#include <cppunit/TestFixture.h>
#include <cppunit/extensions/HelperMacros.h>

#include "JsonSamples.h"


using namespace BPrivate;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Gives its text in two reads, the first of which ends after \a split bytes. */
class SplitDataIO : public BDataIO {
public:
	SplitDataIO(const BString& text, size_t split)
		:
		fText(text),
		fSplit(split),
		fPosition(0)
	{
	}

	virtual ssize_t Read(void* buffer, size_t size)
	{
		size_t end = fPosition < fSplit ? fSplit : fText.Length();
		size = min_c(size, end - fPosition);
		memcpy(buffer, fText.String() + fPosition, size);
		fPosition += size;
		return size;
	}

private:
	BString	fText;
	size_t	fSplit;
	size_t	fPosition;
};
// SPDX-SnippetEnd


class JsonToMessageTest : public CppUnit::TestFixture {
	CPPUNIT_TEST_SUITE(JsonToMessageTest);
	CPPUNIT_TEST(TestHaikuDepotFetchBatch);
	CPPUNIT_TEST(TestUnterminatedArray);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	CPPUNIT_TEST(TestTooDeep);
	// SPDX-SnippetEnd
	CPPUNIT_TEST(TestUnterminatedObject);
	CPPUNIT_TEST(TestObjectC);
	CPPUNIT_TEST(TestObjectB);
	CPPUNIT_TEST(TestObjectA);
	CPPUNIT_TEST(TestArrayB);
	CPPUNIT_TEST(TestArrayA);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	CPPUNIT_TEST(TestSurrogatePair);
	CPPUNIT_TEST(TestLoneSurrogate);
	CPPUNIT_TEST(TestSplitSurrogatePair);
	CPPUNIT_TEST(TestWriteAndParse);
	// SPDX-SnippetEnd
	CPPUNIT_TEST_SUITE_END();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void _TestString(const char* input, const char* expected)
	{
		BMessage message;
		BString json;
		BString value;
		json << "{\"key\":\"" << input << "\"}";

		CPPUNIT_ASSERT_EQUAL(B_OK, BJson::Parse(json, message));
		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindString("key", &value));
		CPPUNIT_ASSERT_EQUAL(BString(expected), value);
	}
	// SPDX-SnippetEnd

public:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void TestSurrogatePair()
	{
		_TestString("a\\ud83d\\ude00z", "a\xf0\x9f\x98\x80z");
			// U+1F600
		_TestString("\\uD83D\\uDE00\\ud83d\\ude01",
			"\xf0\x9f\x98\x80\xf0\x9f\x98\x81");
			// two pairs in a row, the first in capitals.
		_TestString("\\ud800\\udc00", "\xf0\x90\x80\x80");
			// U+10000, the first pair.
		_TestString("\\udbff\\udfff", "\xf4\x8f\xbf\xbf");
			// U+10FFFF, the last pair.
		_TestString("\\ud7ff\\ue000", "\xed\x9f\xbf\xee\x80\x80");
			// the characters just before and after the surrogates.
	}

	void TestLoneSurrogate()
	{
		_TestString("\\ud83d", "\xef\xbf\xbd");
		_TestString("\\ude00z", "\xef\xbf\xbdz");
		_TestString("\\ud83dx\\ude00", "\xef\xbf\xbdx\xef\xbf\xbd");
			// a character between the halves.
		_TestString("\\ud83d\\n\\ude00", "\xef\xbf\xbd\n\xef\xbf\xbd");
		_TestString("\\ud83d\\u0041", "\xef\xbf\xbd" "A");
		_TestString("\\ud83d\\ud83d\\ude00", "\xef\xbf\xbd\xf0\x9f\x98\x80");
			// only the second high surrogate has its other half.
		_TestString("\\ude00\\ud83d", "\xef\xbf\xbd\xef\xbf\xbd");
			// the halves in the wrong order.
	}

	void TestSplitSurrogatePair()
	{
		// the input ends its first read at every place in the text
		BString json("{\"key\":\"a\\ud83d\\ude00z\"}");
		for (int32 split = 1; split < json.Length(); split++) {
			SplitDataIO input(json, split);
			BMessage message;
			BString value;
			BJsonMessageWriter writer(message);
			BJson::Parse(&input, &writer);
			CPPUNIT_ASSERT_EQUAL(B_OK, writer.ErrorStatus());
			CPPUNIT_ASSERT_EQUAL(B_OK, message.FindString("key", &value));
			CPPUNIT_ASSERT_EQUAL(BString("a\xf0\x9f\x98\x80z"), value);
		}

		// the parser's own buffer (64 bytes, then steps of 256) grows at every
		// place in the pair
		BString text;
		for (int32 length = 0; length < 600; length++) {
			BString input(text);
			BString expected(text);
			input << "\\ud83d\\ude00";
			expected << "\xf0\x9f\x98\x80";
			_TestString(input, expected);
			text << 'x';
		}
	}

	void TestWriteAndParse()
	{
		static const char* const kTexts[] = {
			"a\xf0\x9f\x98\x80z",
			"\xf0\x9f\x98\x80\xf0\x9f\x98\x81",
			"\xf0\x90\x80\x80\xf4\x8f\xbf\xbf",
			"\xed\x9f\xbf\xee\x80\x80\xef\xbf\xbf",
			"\"C\xc3\xa9zanne\"\n\\/\t"
		};

		for (size_t i = 0; i < B_COUNT_OF(kTexts); i++) {
			BMallocIO output;
			BJsonTextWriter writer(&output);
			writer.WriteObjectStart();
			writer.WriteObjectName("key");
			writer.WriteString(kTexts[i]);
			writer.WriteObjectEnd();
			writer.Complete();
			CPPUNIT_ASSERT_EQUAL(B_OK, writer.ErrorStatus());

			BMessage message;
			BString value;
			CPPUNIT_ASSERT_EQUAL(B_OK, BJson::Parse(
				(const char*)output.Buffer(), output.BufferLength(), message));
			CPPUNIT_ASSERT_EQUAL(B_OK, message.FindString("key", &value));
			CPPUNIT_ASSERT_EQUAL(BString(kTexts[i]), value);
		}
	}
	// SPDX-SnippetEnd

	void TestHaikuDepotFetchBatch()
	{
		const unsigned char input[] = JSON_SAMPLE_HDS_FETCH_BATCH_PKGS;
		BMessage message;
		BMessage resultMessage;
		BMessage pkgsMessage;
		BMessage pkgMessage1;
		double modifyTimestampDouble;
		double expectedModifyTimestampDouble = 1488785331631.0;

		status_t result = BJson::Parse((const char*)input, message);

		CPPUNIT_ASSERT_EQUAL(B_OK, result);

		// this is quite a large test input so a random sample "thing to
		// check" is chosen to indicate that the parse was successful.

		CPPUNIT_ASSERT_EQUAL_MESSAGE("result", B_OK,
			message.FindMessage("result", &resultMessage));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("pkgs", B_OK,
			resultMessage.FindMessage("pkgs", &pkgsMessage));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("1", B_OK,
			pkgsMessage.FindMessage("1", &pkgMessage1));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("modifyTimestamp", B_OK,
			pkgMessage1.FindDouble("modifyTimestamp", &modifyTimestampDouble));

		CPPUNIT_ASSERT_EQUAL(expectedModifyTimestampDouble, modifyTimestampDouble);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	//!	A text that would use up the stack of the thread is refused.
	void TestTooDeep()
	{
		BMessage message;
		BString input;
		input.SetTo('[', 200);
		BString end;
		end.SetTo(']', 200);
		input << end;
		CPPUNIT_ASSERT_EQUAL(B_OK, BJson::Parse(input, message));

		input.SetTo('[', 1000000);
		CPPUNIT_ASSERT(BJson::Parse(input, message) != B_OK);
	}
	// SPDX-SnippetEnd

	void TestUnterminatedArray()
	{
		BMessage message;
		status_t result = BJson::Parse(JSON_SAMPLE_BROKEN_UNTERMINATED_ARRAY,
			message);
		CPPUNIT_ASSERT_EQUAL(B_BAD_DATA, result);
	}

	void TestUnterminatedObject()
	{
		BMessage message;
		status_t result = BJson::Parse(JSON_SAMPLE_BROKEN_UNTERMINATED_OBJECT,
			message);
		CPPUNIT_ASSERT_EQUAL(B_BAD_DATA, result);
	}

	void TestObjectC()
	{
		BMessage message;
		BString stringValue;

		BJson::Parse(JSON_SAMPLE_OBJECT_C_IN, message);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindString("key", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("value"), stringValue);
	}

	void TestObjectB()
	{
		BMessage message;
		bool boolValue;
		void *ptrValue; // this is how NULL is represented.

		BJson::Parse(JSON_SAMPLE_OBJECT_B_IN, message);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindBool("testTrue", &boolValue));
		CPPUNIT_ASSERT_EQUAL(true, boolValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindBool("testFalse", &boolValue));
		CPPUNIT_ASSERT_EQUAL(false, boolValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindPointer("testNull", &ptrValue));
		CPPUNIT_ASSERT_EQUAL(0, (int)reinterpret_cast<addr_t>(ptrValue));
	}

	void TestObjectA()
	{
		BMessage message;
		BMessage subMessage;
		BString stringValue;

		BJson::Parse(JSON_SAMPLE_OBJECT_A_IN, message);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindString("weather", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("raining"), stringValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindString("humidity", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("too-high"), stringValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, message.FindMessage("daysOfWeek", &subMessage));

		CPPUNIT_ASSERT_EQUAL(B_OK, subMessage.FindString("0", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("MON"), stringValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, subMessage.FindString("1", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("TUE"), stringValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, subMessage.FindString("2", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("WED"), stringValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, subMessage.FindString("3", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("THR"), stringValue);

		CPPUNIT_ASSERT_EQUAL(B_OK, subMessage.FindString("4", &stringValue));
		CPPUNIT_ASSERT_EQUAL(BString("FRI"), stringValue);
	}

	void TestArrayB()
	{
		BMessage message;
		BMessage subMessage;
		BMessage subSubMessage;
		BString stringValue;

		BJson::Parse(JSON_SAMPLE_ARRAY_B_IN, message);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [0]", B_OK,
			message.FindString("0", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [0]", BString("Whirinaki"), stringValue);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [1]", B_OK,
			message.FindString("1", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [1]", BString("Wellington"), stringValue);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2]", B_OK,
			message.FindMessage("2", &subMessage));

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2.0]", B_OK,
			subMessage.FindMessage("key", &subSubMessage));

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2.0.0]", B_OK,
			subSubMessage.FindString("0", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [2.0.0]", BString("value"), stringValue);
	}

	void TestArrayA()
	{
		BMessage message;
		BMessage subMessage;
		BString stringValue;
		double doubleValue;

		BJson::Parse(JSON_SAMPLE_ARRAY_A_IN, message);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [0]", B_OK,
			message.FindString("0", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [0]", BString("1234"), stringValue);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [1]", B_OK,
			message.FindDouble("1", &doubleValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [1]", 4567.0, doubleValue);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2]", B_OK,
			message.FindMessage("2", &subMessage));

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2.0]", B_OK,
			subMessage.FindString("0", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [2.0]", BString("A"), stringValue);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2.1]", B_OK,
			subMessage.FindString("1", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [2.1]", BString("b"), stringValue);

		CPPUNIT_ASSERT_EQUAL_MESSAGE("!find [2.2]", B_OK,
			subMessage.FindString("2", &stringValue));
		CPPUNIT_ASSERT_EQUAL_MESSAGE("!eq [2.2]", BString("C\xc3\xa9zanne"),
			stringValue);
	}
};


CPPUNIT_TEST_SUITE_NAMED_REGISTRATION(JsonToMessageTest, getTestSuiteName());
