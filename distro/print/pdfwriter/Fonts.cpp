/*

Copyright (c) 2001, 2002 OpenBeOS. 

Authors: 
	Philippe Houdoin
	Simon Gauvin	
	Michael Pfeiffer
	
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

*/

#include <stdio.h>
#include <malloc.h>
#include <string.h>
#include <syslog.h>
#include <StorageKit.h>
#include "Fonts.h"
#include "Report.h"

// FontFile

// ---------------------------------------
// Implementation of BArchivable interface
// ---------------------------------------


// --------------------------------------------------
FontFile::FontFile(BMessage *archive)
{
	int8 type;
	archive->FindString("name", &fName);
	archive->FindString("path", &fPath);
	archive->FindInt64 ("size", &fSize);
	if (B_OK == archive->FindInt8  ("type", &type))
		fType = (font_type)type;
	else
		fType = unknown_type;
	archive->FindBool  ("embed", &fEmbed);
	archive->FindString("subst", &fSubst);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (archive->FindInt32("face", &fFace) != B_OK)
		fFace = 0;
	// SPDX-SnippetEnd
}

// --------------------------------------------------
BArchivable *FontFile::Instantiate(BMessage *archive)
{
	if (!validate_instantiation(archive, "FontFile")) {
		return NULL;
	}
	return new FontFile(archive);
}


// --------------------------------------------------
status_t FontFile::Archive(BMessage *archive, bool deep) const
{
	archive->AddString("class", "FontFile");
	archive->AddString("name", fName);
	archive->AddString("path", fPath);
	archive->AddInt64 ("size", fSize);
	archive->AddInt8  ("type", (int8)fType);
	archive->AddBool  ("embed", fEmbed);
	archive->AddString("subst", fSubst);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	archive->AddInt32("face", fFace);
	// SPDX-SnippetEnd
	return B_OK;
}


// Fonts

#define fmin(x, y) ( (x < y) ? x : y);

#define TRUETYPE_VERSION		0x00010000
#define OPENTYPE_CFF_VERSION	'OTTO'

#define TRUETTYPE_TABLE_NAME_TAG	'name'

static uint16 ttf_get_uint16(FILE * ttf);
static uint32 ttf_get_uint32(FILE *ttf);
static status_t ttf_add_faces(Fonts* fonts, const char* path, int64 size);
static status_t psf_get_fontname(const char * path, char * fontname, size_t fn_size);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static int sFontFiles = 0;
static int sFontNamed = 0;
static int sFontEmbed = 0;
static int sFontRejected = 0;
// SPDX-SnippetEnd


// --------------------------------------------------
Fonts::Fonts()
{
	SetDefaultCJKOrder();
}


void
Fonts::SetDefaultCJKOrder()
{
	SetCJKOrder(0, japanese_encoding,     true);
	SetCJKOrder(1, chinese_gb1_encoding,  true);
	SetCJKOrder(2, chinese_cns1_encoding, true);
	SetCJKOrder(3, korean_encoding,       true);
}

// --------------------------------------------------
bool
Fonts::SetCJKOrder(int i, font_encoding  enc, bool  active)
{
	if (0 <= i && i < no_of_cjk_encodings) {
		fCJKOrder[i].encoding = enc;
		fCJKOrder[i].active   = active;
		return true;
	}
	return false;
}


// --------------------------------------------------
bool
Fonts::GetCJKOrder(int i, font_encoding& enc, bool& active) const
{
	if (0 <= i && i < no_of_cjk_encodings) {
		enc    = fCJKOrder[i].encoding;
		active = fCJKOrder[i].active;
		return true;
	}
	return false;
}


// ---------------------------------------
// Implementation of BArchivable interface
// ---------------------------------------


// --------------------------------------------------
Fonts::Fonts(BMessage *archive)
{
	BMessage m;
	for (int i = 0; archive->FindMessage("fontfile", i, &m) == B_OK; i++) {
		BArchivable* base = instantiate_object(&m);
		if (base) {
			FontFile* f = dynamic_cast<FontFile*>(base);
			if (f) fFontFiles.AddItem(f);
			else delete f;
		}
	}
	if (archive->FindMessage("cjk_order", &m) == B_OK) {
		for (int i = 0; i < no_of_cjk_encodings; i++) {
			bool active; int32 encoding;
			if (m.FindInt32("encoding", i, &encoding) == B_OK &&
				m.FindBool("active", i, &active) == B_OK &&
				first_cjk_encoding <= encoding &&
				encoding < first_cjk_encoding + no_of_cjk_encodings) {
				SetCJKOrder(i, (font_encoding)encoding, active);
			} else {
				SetDefaultCJKOrder(); return;
			}
		}
		return;
	}		
	SetDefaultCJKOrder();
}


// --------------------------------------------------
BArchivable *Fonts::Instantiate(BMessage *archive)
{
	if (!validate_instantiation(archive, "Fonts")) {
		return NULL;
	}
	return new Fonts(archive);
}


// --------------------------------------------------
status_t Fonts::Archive(BMessage *archive, bool deep) const
{
	archive->AddString("class", "Fonts");
	const int n = Length();
	for (int i = 0; i < n; i++) {
		FontFile* f = At(i);
		BMessage m;
		if (f->Archive(&m) == B_OK) {
			archive->AddMessage("fontfile", &m);
		}
	}
	BMessage m;
	font_encoding enc;
	bool active;
	for (int i = 0; GetCJKOrder(i, enc, active); i++) {
		m.AddInt32("encoding", enc);
		m.AddBool("active", active);
	}
	archive->AddMessage("cjk_order", &m);
	return B_OK;
}


// --------------------------------------------------
status_t 
Fonts::CollectFonts()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	sFontFiles = 0;
	sFontNamed = 0;
	sFontEmbed = 0;
	sFontRejected = 0;
	// SPDX-SnippetEnd
	BPath				path;
	directory_which	*	which_dir;
	directory_which		lookup_dirs[] = {
		B_SYSTEM_FONTS_DIRECTORY,
		B_SYSTEM_NONPACKAGED_FONTS_DIRECTORY,
		B_USER_FONTS_DIRECTORY,
		B_USER_NONPACKAGED_FONTS_DIRECTORY,
		(directory_which) -1
	};

	which_dir = lookup_dirs;
	while (*which_dir >= 0) {
		if ( find_directory(*which_dir, &path) == B_OK ) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			syslog(LOG_INFO, "PDF Writer fonts: looking in %s", path.Path());
			// SPDX-SnippetEnd
			LookupFontFiles(path);
		}

		which_dir++;
	};

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "PDF Writer fonts: %d font files, %d named, "
		"%d TrueType outlines, %d rejected",
		sFontFiles, sFontNamed, sFontEmbed, sFontRejected);
	// SPDX-SnippetEnd

	return B_OK;
}


// --------------------------------------------------
status_t
Fonts::LookupFontFiles(BPath path)
{
	BDirectory 	dir(path.Path());
	BEntry 		entry;

	if (dir.InitCheck() != B_OK)
		return B_ERROR;

	dir.Rewind();
	while (dir.GetNextEntry(&entry) >= 0) {
		BPath 		name;
		char 		fn[512];
		font_type	ft = unknown_type; // to keep the compiler silent.
		off_t 		size;
		status_t	status;
		
		entry.GetPath(&name);
		if (entry.IsDirectory())
			// recursivly lookup in sub-directories...
			LookupFontFiles(name);

		if (! entry.IsFile())
			continue;

		fn[0] = 0;
		ft = unknown_type;
				
		if (entry.GetSize(&size) != B_OK)
			size = 1024*1024*1024;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// TrueType (glyf), including a face of a .ttc. OpenType CFF is
		// left out: libharu cannot embed it. The letters are drawn as
		// paths instead (PDFText.cpp).
		status = ttf_add_faces(this, name.Path(), size);
		if (status == B_OK)
			continue;
		// SPDX-SnippetEnd

		// okay, maybe it's a postscript type file?
		status = psf_get_fontname(name.Path(), fn, sizeof(fn));
		if (status == B_OK) {
			ft = type1_type;
		}

		if (ft == unknown_type)
			// not a font file...
			continue;

		REPORT(kDebug, -1, "Installed font %s -> %s", fn, name.Path());
		fFontFiles.AddItem(new FontFile(fn, name.Path(), size, ft, size < 100*1024));
	}	// while dir.GetNextEntry()...	

	return B_OK;
}

// --------------------------------------------------
void
Fonts::SetTo(BMessage *archive)
{
	BArchivable *a = Instantiate(archive);
	Fonts *f = a ? dynamic_cast<Fonts*>(a) : NULL;
	if (f) {
		const int n = Length();
		const int m = f->Length();
		for (int i = 0; i < m; i ++) {
			FontFile *font = f->At(i);
			for (int j = 0; j < n; j ++) {
				if (strcmp(font->Path(), At(j)->Path()) == 0) {
					At(j)->SetEmbed(font->Embed());
					At(j)->SetSubst(font->Subst());
					break;
				}
			}
		}
		
		font_encoding enc; 
		bool          active;
		for (int i = 0; f->GetCJKOrder(i, enc, active); i++) {
			SetCJKOrder(i, enc, active);
		}
		delete f;
	}
}


// --------------------------------------------------
static uint16 ttf_get_uint16(FILE * ttf)
{
    uint16 v;

	if (fread(&v, 1, 2, ttf) != 2)
		return 0;

	return B_BENDIAN_TO_HOST_INT16(v);
}


// --------------------------------------------------
static uint32 ttf_get_uint32(FILE *ttf)
{
    uint32 buf;

    if (fread(&buf, 1, 4, ttf) != 4)
		return 0;

	return B_BENDIAN_TO_HOST_INT32(buf);
}


// --------------------------------------------------
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

void
Fonts::AddOutline(const char* name, const char* path, int64 size, int32 face)
{
	const int n = Length();
	for (int i = 0; i < n; i++) {
		if (strcmp(At(i)->Name(), name) == 0)
			return;
	}
	fFontFiles.AddItem(new FontFile(name, path, size, true_type_type,
		size < 100 * 1024, face));
	sFontEmbed++;
	syslog(LOG_INFO, "PDF Writer font: \"%s\" face %d %s", name, (int)face, path);
}


/*!	Windows English first, then any Windows Unicode, then Unicode, then
	Mac Roman. A typographic name (id 16 / 17) beats the legacy one
	(id 1 / 2), which is what FreeType reports to BFont.
*/
static int
name_rank(uint16 platform, uint16 encoding, uint16 language, uint16 nameId)
{
	int rank = 40;
	if (platform == 3 && encoding == 1 && language == 0x0409)
		rank = 0;
	else if (platform == 3 && encoding == 1)
		rank = 8;
	else if (platform == 0)
		rank = 16;
	else if (platform == 1 && encoding == 0)
		rank = 24;
	else
		return 100;
	if (nameId == 1 || nameId == 2)
		rank += 1;
	return rank;
}


static void
keep_name(char* dest, int* best, int rank, const char* text)
{
	if (rank >= *best || text == NULL || text[0] == '\0')
		return;
	strlcpy(dest, text, 256);
	*best = rank;
}


static status_t
read_face(FILE* file, uint32 offset, int32 index, Fonts* fonts,
	const char* path, int64 size)
{
	if (fseek(file, offset, SEEK_SET) != 0)
		return B_ERROR;

	uint32 version = ttf_get_uint32(file);
	if (version != TRUETYPE_VERSION && version != OPENTYPE_CFF_VERSION
		&& version != 0x74727565)
		return B_ERROR;

	uint16 nbTables = ttf_get_uint16(file);
	if (fseek(file, offset + 12, SEEK_SET) != 0)
		return B_ERROR;

	uint32 nameOffset = 0;
	bool haveName = false;
	bool glyf = false;
	for (uint16 i = 0; i < nbTables; i++) {
		uint32 tag = ttf_get_uint32(file);
		ttf_get_uint32(file);
		uint32 table = ttf_get_uint32(file);
		ttf_get_uint32(file);
		if (tag == TRUETTYPE_TABLE_NAME_TAG) {
			nameOffset = table;
			haveName = true;
		} else if (tag == 'glyf')
			glyf = true;
	}

	sFontFiles++;
	if (!haveName) {
		sFontRejected++;
		syslog(LOG_INFO, "PDF Writer font: no name table in %s face %d",
			path, index);
		return B_ERROR;
	}

	if (fseek(file, nameOffset, SEEK_SET) != 0)
		return B_ERROR;
	ttf_get_uint16(file);
	uint16 records = ttf_get_uint16(file);
	uint32 strings = nameOffset + ttf_get_uint16(file);

	char family[256];
	char style[256];
	family[0] = '\0';
	style[0] = '\0';
	int familyRank = 100;
	int styleRank = 100;

	for (uint16 i = 0; i < records; i++) {
		uint16 platform = ttf_get_uint16(file);
		uint16 encoding = ttf_get_uint16(file);
		uint16 language = ttf_get_uint16(file);
		uint16 nameId = ttf_get_uint16(file);
		uint16 length = ttf_get_uint16(file);
		uint16 stringOffset = ttf_get_uint16(file);
		if (nameId != 1 && nameId != 2 && nameId != 16 && nameId != 17)
			continue;
		if (length == 0 || length > 512)
			continue;

		long mark = ftell(file);
		if (fseek(file, strings + stringOffset, SEEK_SET) != 0)
			return B_ERROR;
		char* buffer = (char*)malloc(length + 2);
		if (buffer == NULL)
			return B_NO_MEMORY;
		if (fread(buffer, 1, length, file) != length) {
			free(buffer);
			return B_ERROR;
		}
		buffer[length] = '\0';
		buffer[length + 1] = '\0';
		fseek(file, mark, SEEK_SET);

		if ((platform == 3 && encoding == 1) || platform == 0) {
			int chars = length / 2;
			for (int k = 0; k < chars; k++)
				buffer[k] = buffer[2 * k + 1];
			buffer[chars] = '\0';
		}

		int rank = name_rank(platform, encoding, language, nameId);
		if (nameId == 1 || nameId == 16)
			keep_name(family, &familyRank, rank, buffer);
		else
			keep_name(style, &styleRank, rank, buffer);
		free(buffer);
	}

	if (family[0] == '\0' || style[0] == '\0') {
		sFontRejected++;
		syslog(LOG_INFO, "PDF Writer font: no family and style in %s face %d",
			path, index);
		return B_ERROR;
	}

	char fontName[512];
	snprintf(fontName, sizeof(fontName), "%s-%s", family, style);
	sFontNamed++;
	if (!glyf) {
		syslog(LOG_INFO, "PDF Writer font: \"%s\" is not TrueType (no glyf) %s",
			fontName, path);
		return B_ERROR;
	}

	fonts->AddOutline(fontName, path, size, index);
	return B_OK;
}


static status_t
ttf_add_faces(Fonts* fonts, const char* path, int64 size)
{
	FILE* file = fopen(path, "rb");
	if (file == NULL)
		return B_ERROR;

	uint32 tag = ttf_get_uint32(file);
	status_t status = B_ERROR;
	if (tag == 'ttcf') {
		if (fseek(file, 8, SEEK_SET) != 0) {
			fclose(file);
			return B_ERROR;
		}
		uint32 count = ttf_get_uint32(file);
		if (count > 64)
			count = 64;
		uint32 offsets[64];
		for (uint32 i = 0; i < count; i++)
			offsets[i] = ttf_get_uint32(file);
		for (uint32 i = 0; i < count; i++) {
			if (read_face(file, offsets[i], (int32)i, fonts, path, size)
				== B_OK)
				status = B_OK;
		}
	} else if (tag == TRUETYPE_VERSION || tag == OPENTYPE_CFF_VERSION
		|| tag == 0x74727565) {
		status = read_face(file, 0, 0, fonts, path, size);
	}

	fclose(file);
	return status;
}

// SPDX-SnippetEnd
// --------------------------------------------------
static status_t psf_get_fontname(const char * path, char * fontname, size_t fn_size)
{
	FILE *		psf;
	status_t	status;
	int			i;
	char		line[1024];
	char * 		token;
	char *		name;

	// *.afm	search for "FontName <font_name_without_blank>" line
	// *.pfa 	search for "/FontName /<font_name_without_blank> def" line

	status = B_ERROR;
	
	psf = fopen(path, "r");
	if (! psf) 
		return status;

	name = NULL;
	
	i = 0;
	while ( fgets(line, sizeof(line), psf) != NULL ) {
		i++;
		if ( i > 64 )
			// only check the first 64 lines of files...
			break;
		
		token = strtok(line, " \r\n");
		if (! token)
			continue;
			
		if (strcmp(token, "FontName") == 0)
			name = strtok(NULL, " \r\n");
		else if (strcmp(token, "/FontName") == 0) {
			name = strtok(NULL, " \r\n");
			if (name)
				name++;	// skip the '/'
		}

		if (name)
			break;
	}
		
	if (name) {
		strncpy(fontname, name, fn_size);
		status = B_OK;
	}
		
	fclose(psf);
	return status;
}

// Implementation of UserDefinedEncodings

UserDefinedEncodings::UserDefinedEncodings()
	: fCurrentEncoding(0)
	, fCurrentIndex(0)
{
	memset(fUsedMask, 0, sizeof(fUsedMask));
	memset(fEncoding, 0, sizeof(fEncoding));
	memset(fIndex, 0, sizeof(fIndex));
}

bool UserDefinedEncodings::Get(uint16 unicode, uint8 &encoding, uint8 &index) {
	bool missing = !IsUsed(unicode);
	if (missing) {
		SetUsed(unicode);
		fEncoding[unicode] = fCurrentEncoding; fIndex[unicode] = fCurrentIndex;
		if (fCurrentIndex == 255) {
			fCurrentIndex = 0; fCurrentEncoding ++;
		} else {
			fCurrentIndex ++;
		}
	}
	encoding = fEncoding[unicode]; index = fIndex[unicode];
	return missing;
}


