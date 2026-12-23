/*
 * Copyright 2017, Andrew Lindesay <apl@lindesay.co.nz>
 * Distributed under the terms of the MIT License.
 */


#include <JsonTextWriter.h>

#include <AutoDeleter.h>
#include <DataIO.h>
#include <String.h>

#include <TestSuiteAddon.h>
#include <cppunit/TestFixture.h>
#include <cppunit/extensions/HelperMacros.h>

#include "JsonSamples.h"


using namespace BPrivate;


class JsonTextWriterTest : public CppUnit::TestFixture {
	CPPUNIT_TEST_SUITE(JsonTextWriterTest);
	CPPUNIT_TEST(TestString);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	CPPUNIT_TEST(TestStringSurrogatePair);
	CPPUNIT_TEST(TestStringInvalidUtf8);
	// SPDX-SnippetEnd
	CPPUNIT_TEST(TestFalse);
	CPPUNIT_TEST(TestDouble);
	CPPUNIT_TEST(TestInteger);
	CPPUNIT_TEST(TestObjectA);
	CPPUNIT_TEST(TestArrayA);
	CPPUNIT_TEST_SUITE_END();

	void _TestStringGeneric(const char *input, const char *expectedOut)
	{
		BMallocIO outputData;
		BJsonTextWriter writer(&outputData);

		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString(input));
		writer.Complete();

		BString outputString((char*)outputData.Buffer(),
			outputData.BufferLength());

		CPPUNIT_ASSERT_EQUAL(BString(expectedOut), outputString);
	}

public:
	void TestString()
	{
		_TestStringGeneric(
			"\"Eichh\xc3\xb6rnchen\"\nsind\nTiere.",
			"\"\\\"Eichh\\u00f6rnchen\\\"\\nsind\\nTiere.\"");
			// complex example with unicode, escapes and simple sequences.
		_TestStringGeneric("", "\"\"");
		_TestStringGeneric("Press \"C\" to continue",
			"\"Press \\\"C\\\" to continue\"");
			// test of a simple string of one character enclosed with escape
			// characters to check handling of one character simple sub-sequences.
		_TestStringGeneric("\xc3\xb6", "\"\\u00f6\"");
			// test of a unicode character on its own.
		_TestStringGeneric("simple", "\"simple\"");
			// test of a simple string that contains no escapes or anything complex.
		_TestStringGeneric("\t", "\"\\t\"");
			// test of a single escape character.
		_TestStringGeneric("\007B", "\"B\"");
			// contains an illegal character which should be ignored.
		_TestStringGeneric("X", "\"X\"");
			// a simple string with a single character
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void TestStringSurrogatePair()
	{
		_TestStringGeneric("a\xf0\x9f\x98\x80z", "\"a\\ud83d\\ude00z\"");
			// U+1F600, five hex digits.
		_TestStringGeneric("\xef\xbf\xbf", "\"\\uffff\"");
			// the last character that needs no pair.
		_TestStringGeneric("\xf0\x90\x80\x80", "\"\\ud800\\udc00\"");
			// U+10000, the first pair.
		_TestStringGeneric("\xf4\x8f\xbf\xbf", "\"\\udbff\\udfff\"");
			// U+10FFFF, six hex digits, the last pair.
		_TestStringGeneric("\xed\xa0\xbd\xed\xb8\x80", "\"\\ud83d\\ude00\"");
			// the two halves of a pair as BJson::Parse() stores them.
	}

	void TestStringInvalidUtf8()
	{
		_TestStringGeneric("a\xf0", "\"a\\ufffd\"");
			// a sequence of four bytes that stops after one: nothing past the
			// end of the string may be read.
		_TestStringGeneric("a\xf0\x9f\x98", "\"a\\ufffd\"");
		_TestStringGeneric("\xc3\"b", "\"\\ufffd\\\"b\"");
			// the quote is not part of the sequence and stays escaped.
		_TestStringGeneric("\x80\x80z", "\"\\ufffdz\"");
			// continuation bytes without a start.
		_TestStringGeneric("\xc0\xaf", "\"\\ufffd\"");
			// an overlong form of "/".
		_TestStringGeneric("\xf4\x90\x80\x80", "\"\\ufffd\"");
			// past U+10FFFF.
		_TestStringGeneric("\xf8\x88\x80\x80\x80", "\"\\ufffd\"");
			// a sequence of five bytes.
		_TestStringGeneric("\xffz", "\"\\ufffdz\"");
	}
	// SPDX-SnippetEnd

	void TestFalse()
	{
		BMallocIO outputData;
		BJsonTextWriter writer(&outputData);
		static const char* expectedOut = "false";

		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteFalse());
		writer.Complete();

		BString outputString((char*)outputData.Buffer(),
			outputData.BufferLength());

		CPPUNIT_ASSERT_EQUAL(BString(expectedOut), outputString);
	}

	void TestDouble()
	{
		BMallocIO outputData;
		BJsonTextWriter writer(&outputData);
		static const char* expectedOut = "3.142857";

		CPPUNIT_ASSERT_EQUAL(B_OK,
			writer.WriteDouble(JSON_SAMPLE_NUMBER_A_LITERAL));
		writer.Complete();

		BString outputString((char *)outputData.Buffer(),
			outputData.BufferLength());

		CPPUNIT_ASSERT_EQUAL(BString(expectedOut), outputString);
	}

	void TestInteger()
	{
		BMallocIO outputData;
		BJsonTextWriter writer(&outputData);
		static const char* expectedOut = JSON_SAMPLE_NUMBER_B_EXPECTED_OUT;

		CPPUNIT_ASSERT_EQUAL(B_OK,
			writer.WriteInteger(JSON_SAMPLE_NUMBER_B_LITERAL));
		writer.Complete();

		BString outputString((char *)outputData.Buffer(),
			outputData.BufferLength());

		CPPUNIT_ASSERT_EQUAL(BString(expectedOut), outputString);
	}

	void TestObjectA()
	{
		BMallocIO outputData;
		BJsonTextWriter writer(&outputData);

		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteObjectStart());
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteObjectName("weather"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("raining"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteObjectName("humidity"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("too-high"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteObjectName("daysOfWeek"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteArrayStart());
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("MON"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("TUE"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("WED"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("THR"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("FRI"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteArrayEnd());
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteObjectEnd());
		writer.Complete();

		BString outputString((char*)outputData.Buffer(),
			outputData.BufferLength());

		CPPUNIT_ASSERT_EQUAL(BString(JSON_SAMPLE_OBJECT_A_EXPECTED_OUT),
			outputString);
	}

	void TestArrayA()
	{
		BMallocIO outputData;
		BJsonTextWriter writer(&outputData);

		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteArrayStart());
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("1234"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteInteger(4567));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteArrayStart());
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("A"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("b"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteString("C\xc3\xa9zanne"));
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteArrayEnd());
		CPPUNIT_ASSERT_EQUAL(B_OK, writer.WriteArrayEnd());
		writer.Complete();

		BString outputString((char*)outputData.Buffer(),
			outputData.BufferLength());

		CPPUNIT_ASSERT_EQUAL(BString(JSON_SAMPLE_ARRAY_A_EXPECTED_OUT),
			outputString);
	}
};


CPPUNIT_TEST_SUITE_NAMED_REGISTRATION(JsonTextWriterTest, getTestSuiteName());
