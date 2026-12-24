// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// A stand-in for the few ICU calls that ICUCategoryData.cpp and
// ICUCollateData.cpp make. The objects live on the heap like ICU's own, so
// ThreadSanitizer and AddressSanitizer see a race on them.
#ifndef LOCALE_HOST_ICU_H
#define LOCALE_HOST_ICU_H

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define U_NAMESPACE_USE
#define U_NAMESPACE_QUALIFIER
#define UCNV_MAX_CONVERTER_NAME_LENGTH 60

typedef char16_t UChar;
typedef int32_t UChar32;
enum UErrorCode {
	U_ZERO_ERROR = 0, U_BUFFER_OVERFLOW_ERROR = 15, U_INVALID_CHAR_FOUND = 10,
	U_TRUNCATED_CHAR_FOUND = 11, U_ILLEGAL_CHAR_FOUND = 12
};
#define U_SUCCESS(status) ((status) == U_ZERO_ERROR)

struct UConverter { char name[UCNV_MAX_CONVERTER_NAME_LENGTH]; };

// ICU asks for the locale itself when it first needs its default one. The
// test makes that a call to the backend, to see that it cannot hang.
extern void (*gAskLocale)();

// How many converters there are now.
extern std::atomic<int> gConverters;

inline UConverter*
ucnv_open(const char* name, UErrorCode*)
{
	gAskLocale();
	// A name that is half of one charset and half of another is the race.
	if (strcmp(name, "utf-8") != 0 && strcmp(name, "US-ASCII") != 0
		&& strcmp(name, "ISO8859-1") != 0) {
		fprintf(stderr, "FAIL torn charset name \"%s\"\n", name);
		exit(1);
	}
	UConverter* converter = new UConverter;
	strcpy(converter->name, name);
	gConverters++;
	return converter;
}
inline void
ucnv_close(UConverter* converter)
{
	gConverters--;
	delete converter;
}

#define UCNV_TO_U_CALLBACK_STOP NULL
#define UCNV_FROM_U_CALLBACK_STOP NULL
inline void ucnv_setToUCallBack(UConverter*, void*, void*, void*, void*,
	UErrorCode*) {}
inline void ucnv_setFromUCallBack(UConverter*, void*, void*, void*, void*,
	UErrorCode*) {}
inline int32_t ucnv_fromUChars(UConverter*, char*, int32_t, const UChar*,
	int32_t, UErrorCode*) { return 0; }
inline int32_t
ucnv_toUChars(UConverter*, UChar* out, int32_t, const char* in, int32_t length,
	UErrorCode* status)
{
	if (out == NULL) {
		*status = U_BUFFER_OVERFLOW_ERROR;
		return length;
	}
	for (int32_t i = 0; i < length; i++)
		out[i] = (unsigned char)in[i];
	return length;
}

class Locale {
public:
	Locale() : fName(strdup("")) {}
	explicit Locale(const char* name) : fName(strdup(name)) {}
	Locale(const Locale& other) : fName(strdup(other.fName)) {}
	~Locale() { free(fName); }
	Locale& operator=(const Locale& other)
	{
		if (this != &other) {
			free(fName);
			fName = strdup(other.fName);
		}
		return *this;
	}
	static Locale createFromName(const char* name)
		{ gAskLocale(); return Locale(name); }
	static Locale createCanonical(const char* name) { return Locale(name); }
	const char* getISO3Language() const
		{ return strncmp(fName, "xx", 2) == 0 ? "" : "eng"; }
	const char* getName() const { return fName; }
private:
	char* fName;
};

class UnicodeString {
public:
	UnicodeString() : fBuffer(), fLength(0) {}
	static UnicodeString fromUTF32(const UChar32*, int32_t)
		{ return UnicodeString(); }
	void remove() { fLength = 0; }
	UChar* getBuffer(int32_t) { return fBuffer; }
	const UChar* getBuffer() const { return fBuffer; }
	void releaseBuffer(int32_t length) { fLength = length; }
	int32_t length() const { return fLength; }
private:
	UChar fBuffer[64];
	int32_t fLength;
};

struct UCharIterator { const char* text; };
inline void uiter_setUTF8(UCharIterator* iterator, const char* text, int32_t)
	{ iterator->text = text; }

class Collator {
public:
	Collator(const Locale& locale) : fLocale(locale) {}
	static Collator* createInstance(const Locale& locale, UErrorCode&)
		{ gAskLocale(); return new Collator(locale); }
	int compare(const UCharIterator& a, const UCharIterator& b, UErrorCode&)
		{ return Use() + strcasecmp(a.text, b.text); }
	int compare(const UnicodeString& a, const UnicodeString& b, UErrorCode&)
		{ return Use() + a.getBuffer()[0] - b.getBuffer()[0]; }
	int32_t getSortKey(const UnicodeString& string, uint8_t* key, int32_t size)
	{
		if (key != NULL)
			memset(key, Use(), size);
		return string.length() + 1;
	}
private:
	int Use() { return strcmp(fLocale.getName(), "en_US") == 0 ? 0 : 0; }
	Locale fLocale;
};

#endif
