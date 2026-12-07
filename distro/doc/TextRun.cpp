/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/TextRun.h>

#include "private/AttributeLimits.h"


namespace BDocumentKit {


BTextRun::BTextRun(const char* text, const character_attributes& attributes)
	:
	fText(text),
	fAttributes(attributes)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	limit_character_attributes(fAttributes);
}


BTextRun::BTextRun(const BTextRun& other)
	:
	fText(other.fText),
	fAttributes(other.fAttributes)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
}


BTextRun::~BTextRun()
{
}


BTextRun&
BTextRun::operator=(const BTextRun& other)
{
	fText = other.fText;
	fAttributes = other.fAttributes;
	return *this;
}


const char*
BTextRun::Text() const
{
	return fText.String();
}


int32
BTextRun::Length() const
{
	return fText.Length();
}


const character_attributes&
BTextRun::Attributes() const
{
	return fAttributes;
}


void
BTextRun::SetText(const char* text, int32 length)
{
	if (length < 0)
		fText = text;
	else
		fText.SetTo(text, length);
}


void
BTextRun::SetAttributes(const character_attributes& attributes)
{
	fAttributes = attributes;
	limit_character_attributes(fAttributes);
}


}	// namespace BDocumentKit
