/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Style.h>

#include <Message.h>
#include <String.h>

#include <document/DocumentLimits.h>

#include "private/AttributeLimits.h"

#include <new>
#include <string.h>


namespace BDocumentKit {


struct BStyle::Data {
	int32					id;
	style_kind				kind;
	BString					name;
	int32					basedOn;
	int32					next;
	character_attributes	character;
	uint32					characterMask;
	paragraph_attributes	paragraph;
	uint32					paragraphMask;
};


BStyle::BStyle(style_kind kind, const char* name)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData == NULL)
		return;
	fData->id = 0;
	fData->kind = kind;
	fData->name = name;
	fData->basedOn = 0;
	fData->next = 0;
	default_character_attributes(&fData->character);
	fData->characterMask = 0;
	default_paragraph_attributes(&fData->paragraph);
	fData->paragraphMask = 0;
}


BStyle::BStyle(const BStyle& other)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData != NULL && other.fData != NULL)
		*fData = *other.fData;
}


BStyle::~BStyle()
{
	delete fData;
}


BStyle&
BStyle::operator=(const BStyle& other)
{
	if (this != &other && fData != NULL && other.fData != NULL)
		*fData = *other.fData;
	return *this;
}


int32 BStyle::ID() const { return fData->id; }
void BStyle::_SetID(int32 id) { fData->id = id; }
style_kind BStyle::Kind() const { return fData->kind; }
const char* BStyle::Name() const { return fData->name.String(); }
void BStyle::SetName(const char* name) { fData->name = name; }
int32 BStyle::BasedOn() const { return fData->basedOn; }
void BStyle::SetBasedOn(int32 id) { fData->basedOn = id; }
int32 BStyle::Next() const { return fData->next; }
void BStyle::SetNext(int32 id) { fData->next = id; }


const character_attributes&
BStyle::CharacterAttributes() const
{
	return fData->character;
}


uint32
BStyle::CharacterMask() const
{
	return fData->characterMask;
}


void
BStyle::SetCharacterAttributes(const character_attributes& attributes,
	uint32 mask)
{
	fData->character = attributes;
	fData->character.style = 0;
	fData->character.direct = 0;
	fData->character.field = B_FIELD_NONE;
	limit_character_attributes(fData->character);
	fData->characterMask = mask & B_CHARACTER_LOOK;
}


const paragraph_attributes&
BStyle::ParagraphAttributes() const
{
	return fData->paragraph;
}


uint32
BStyle::ParagraphMask() const
{
	return fData->paragraphMask;
}


void
BStyle::SetParagraphAttributes(const paragraph_attributes& attributes,
	uint32 mask)
{
	fData->paragraph = attributes;
	fData->paragraph.style = 0;
	fData->paragraph.direct = 0;
	fData->paragraph.list = 0;
	fData->paragraph.list_level = 0;
	limit_paragraph_attributes(fData->paragraph);
	fData->paragraphMask = mask & B_PARAGRAPH_LOOK;
}


status_t
BStyle::Archive(BMessage* archive) const
{
	const character_attributes& c = fData->character;
	const paragraph_attributes& p = fData->paragraph;
	status_t status = archive->AddInt32("id", fData->id);
	if (status == B_OK)
		status = archive->AddInt32("kind", fData->kind);
	if (status == B_OK)
		status = archive->AddString("name", fData->name);
	if (status == B_OK)
		status = archive->AddInt32("based on", fData->basedOn);
	if (status == B_OK)
		status = archive->AddInt32("next", fData->next);
	if (status == B_OK)
		status = archive->AddInt32("text mask", (int32)fData->characterMask);
	if (status == B_OK)
		status = archive->AddString("family", c.family);
	if (status == B_OK)
		status = archive->AddInt32("face", c.face);
	if (status == B_OK)
		status = archive->AddFloat("size", c.size);
	if (status == B_OK)
		status = archive->AddColor("color", c.color);
	if (status == B_OK)
		status = archive->AddColor("highlight", c.highlight);
	if (status == B_OK)
		status = archive->AddString("language", c.language);
	if (status == B_OK && c.flags != 0)
		status = archive->AddInt32("char flags", (int32)c.flags);
	if (status == B_OK && c.spacing != 0)
		status = archive->AddFloat("spacing", c.spacing);
	if (status == B_OK && c.position != 0)
		status = archive->AddFloat("position", c.position);
	if (fData->kind != B_PARAGRAPH_STYLE_KIND)
		return status;
	if (status == B_OK) {
		status = archive->AddInt32("paragraph mask",
			(int32)fData->paragraphMask);
	}
	if (status == B_OK)
		status = archive->AddInt32("align", p.alignment);
	if (status == B_OK)
		status = archive->AddFloat("line spacing", p.line_spacing);
	if (status == B_OK)
		status = archive->AddFloat("space before", p.space_before);
	if (status == B_OK)
		status = archive->AddFloat("space after", p.space_after);
	if (status == B_OK)
		status = archive->AddFloat("left indent", p.left_indent);
	if (status == B_OK)
		status = archive->AddFloat("right indent", p.right_indent);
	if (status == B_OK)
		status = archive->AddFloat("first indent", p.first_line_indent);
	if (status == B_OK)
		status = archive->AddInt32("flags", (int32)p.flags);
	if (status == B_OK && p.shading.alpha != 0)
		status = archive->AddColor("shading", p.shading);
	if (status == B_OK && p.border != 0) {
		status = archive->AddInt32("border", (int32)p.border);
		if (status == B_OK)
			status = archive->AddColor("border color", p.border_color);
		if (status == B_OK)
			status = archive->AddFloat("border width", p.border_width);
	}
	return status;
}


status_t
BStyle::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL)
		return B_BAD_VALUE;
	int32 kind = archive->GetInt32("kind", B_PARAGRAPH_STYLE_KIND);
	if (kind != B_PARAGRAPH_STYLE_KIND && kind != B_CHARACTER_STYLE_KIND)
		return B_BAD_DATA;
	fData->kind = (style_kind)kind;
	fData->id = archive->GetInt32("id", 0);
	fData->name = archive->GetString("name", "");
	fData->basedOn = archive->GetInt32("based on", 0);
	fData->next = archive->GetInt32("next", 0);

	character_attributes& c = fData->character;
	default_character_attributes(&c);
	fData->characterMask = (uint32)archive->GetInt32("text mask", 0)
		& (B_CHARACTER_ALL | B_CHARACTER_STYLE | B_CHARACTER_DIRECT
			| B_CHARACTER_FIELD | B_CHARACTER_LINK | B_CHARACTER_CHANGE
			| B_CHARACTER_FLAGS | B_CHARACTER_SPACING | B_CHARACTER_POSITION);
	const char* value;
	if (archive->FindString("family", &value) == B_OK)
		strlcpy(c.family, value, sizeof(c.family));
	c.face = (uint16)archive->GetInt32("face", 0) & (B_BOLD_FACE
		| B_ITALIC_FACE | B_UNDERSCORE_FACE | B_STRIKEOUT_FACE);
	c.size = finite_or(archive->GetFloat("size", c.size), 1, 1638, c.size);
	c.color = archive->GetColor("color", c.color);
	c.highlight = archive->GetColor("highlight", c.highlight);
	if (archive->FindString("language", &value) == B_OK)
		strlcpy(c.language, value, sizeof(c.language));
	c.flags = (uint32)archive->GetInt32("char flags", 0)
		& (B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS | B_CHAR_ALL_CAPS);
	c.spacing = finite_or(archive->GetFloat("spacing", 0), -100, 100, 0);
	c.position = finite_or(archive->GetFloat("position", 0), -1638, 1638, 0);

	paragraph_attributes& p = fData->paragraph;
	default_paragraph_attributes(&p);
	fData->paragraphMask = (uint32)archive->GetInt32("paragraph mask", 0)
		& (B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS | B_PARAGRAPH_STYLE
			| B_PARAGRAPH_LIST | B_PARAGRAPH_DIRECT | B_PARAGRAPH_CHANGE
			| B_PARAGRAPH_SHADING | B_PARAGRAPH_BORDER);
	p.alignment = archive->GetInt32("align", p.alignment);
	if (p.alignment < B_PARAGRAPH_ALIGN_LEFT
		|| p.alignment > B_PARAGRAPH_ALIGN_JUSTIFY)
		p.alignment = B_PARAGRAPH_ALIGN_LEFT;
	p.line_spacing = finite_or(archive->GetFloat("line spacing",
		p.line_spacing), 0.1f, 100.0f, p.line_spacing);
	p.space_before = finite_or(archive->GetFloat("space before",
		p.space_before), 0, 1440, p.space_before);
	p.space_after = finite_or(archive->GetFloat("space after",
		p.space_after), 0, 1440, p.space_after);
	p.left_indent = finite_or(archive->GetFloat("left indent",
		p.left_indent), -1440, 14400, p.left_indent);
	p.right_indent = finite_or(archive->GetFloat("right indent",
		p.right_indent), -1440, 14400, p.right_indent);
	p.first_line_indent = finite_or(archive->GetFloat("first indent",
		p.first_line_indent), -1440, 14400, p.first_line_indent);
	p.flags = (uint32)archive->GetInt32("flags", 0)
		& (B_PAGE_BREAK_BEFORE | B_KEEP_WITH_NEXT | B_COLUMN_BREAK_BEFORE
			| B_DONT_HYPHENATE | B_CONTEXTUAL_SPACING | B_RIGHT_TO_LEFT);
	p.shading = archive->GetColor("shading", make_color(0, 0, 0, 0));
	p.border = (uint32)archive->GetInt32("border", 0)
		& (B_BORDER_TOP | B_BORDER_LEFT | B_BORDER_BOTTOM | B_BORDER_RIGHT);
	p.border_color = archive->GetColor("border color",
		make_color(0, 0, 0, 255));
	p.border_width = finite_or(archive->GetFloat("border width", 0), 0, 100,
		0);
	return B_OK;
}


}	// namespace BDocumentKit
