/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "FontFiles.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>
#include <set>
#include <utility>


namespace Writan {


static std::string
lower(const std::string& text)
{
	std::string result(text);
	for (size_t i = 0; i < result.size(); i++)
		result[i] = tolower((unsigned char)result[i]);
	return result;
}


static bool
ends_with(const char* name, const char* suffix)
{
	size_t length = strlen(name);
	size_t suffixLength = strlen(suffix);
	return length >= suffixLength
		&& strcasecmp(name + length - suffixLength, suffix) == 0;
}


static std::string
face_name(hb_face_t* face, hb_ot_name_id_t id)
{
	char buffer[256];
	unsigned int size = sizeof(buffer);
	hb_language_t english = hb_language_from_string("en", -1);
	if (hb_ot_name_get_utf8(face, id, english, &size, buffer) == 0) {
		size = sizeof(buffer);
		if (hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, &size,
				buffer) == 0)
			return std::string();
	}
	return std::string(buffer);
}


FontFiles::FontFiles()
{
}


FontFiles::~FontFiles()
{
	for (std::map<FontKey, hb_font_t*>::iterator it = fFonts.begin();
			it != fFonts.end(); it++)
		hb_font_destroy(it->second);
	for (std::map<FontFace*, hb_font_t*>::iterator it = fUnitsFonts.begin();
			it != fUnitsFonts.end(); it++)
		hb_font_destroy(it->second);
	for (size_t i = 0; i < fFaces.size(); i++) {
		if (fFaces[i]->face != NULL)
			hb_face_destroy(fFaces[i]->face);
		if (fFaces[i]->coverage != NULL)
			hb_set_destroy(fFaces[i]->coverage);
		delete fFaces[i];
	}
}


void
FontFiles::AddDirectory(const char* path)
{
	std::lock_guard<std::recursive_mutex> guard(fLock);
	std::set<std::pair<dev_t, ino_t> > visited;
	_AddDirectory(path, visited);
}


/*!	Reads one folder. \a visited holds the folders read so far, so a link
	back to a parent folder is not followed round and round.
*/
void
FontFiles::_AddDirectory(const char* path,
	std::set<std::pair<dev_t, ino_t> >& visited)
{
	struct stat self;
	if (stat(path, &self) != 0
		|| !visited.insert(std::make_pair(self.st_dev, self.st_ino)).second)
		return;
	DIR* directory = opendir(path);
	if (directory == NULL)
		return;
	std::vector<std::string> entries;
	while (dirent* entry = readdir(directory)) {
		if (entry->d_name[0] == '.')
			continue;
		entries.push_back(entry->d_name);
	}
	closedir(directory);
	std::sort(entries.begin(), entries.end());

	for (size_t i = 0; i < entries.size(); i++) {
		std::string full = std::string(path) + "/" + entries[i];
		struct stat info;
		if (stat(full.c_str(), &info) != 0)
			continue;
		if (S_ISDIR(info.st_mode))
			_AddDirectory(full.c_str(), visited);
		else if (ends_with(entries[i].c_str(), ".ttf")
			|| ends_with(entries[i].c_str(), ".otf")
			|| ends_with(entries[i].c_str(), ".ttc")
			|| ends_with(entries[i].c_str(), ".otc"))
			_AddFile(full.c_str());
	}
}


void
FontFiles::_AddFile(const char* path)
{
	hb_blob_t* blob = hb_blob_create_from_file_or_fail(path);
	if (blob == NULL)
		return;
	unsigned int count = hb_face_count(blob);
	for (unsigned int index = 0; index < count; index++) {
		hb_face_t* face = hb_face_create(blob, index);
		hb_font_t* font = hb_font_create(face);
		FontFace* entry = new FontFace;
		entry->path = path;
		entry->index = index;
		entry->family = face_name(face, HB_OT_NAME_ID_FONT_FAMILY);
		entry->style = face_name(face, HB_OT_NAME_ID_FONT_SUBFAMILY);
		entry->typoFamily = face_name(face, HB_OT_NAME_ID_TYPOGRAPHIC_FAMILY);
		entry->typoStyle = face_name(face,
			HB_OT_NAME_ID_TYPOGRAPHIC_SUBFAMILY);
		if (entry->typoFamily.empty())
			entry->typoFamily = entry->family;
		if (entry->typoStyle.empty())
			entry->typoStyle = entry->style;
		entry->weight = hb_style_get_value(font, HB_STYLE_TAG_WEIGHT);
		entry->italic = hb_style_get_value(font, HB_STYLE_TAG_ITALIC) > 0
			|| hb_style_get_value(font, HB_STYLE_TAG_SLANT_ANGLE) != 0;
		entry->variable = hb_ot_var_has_data(face);
		entry->face = NULL;
		entry->coverage = NULL;
		hb_font_destroy(font);
		hb_face_destroy(face);
		if (entry->family.empty()) {
			delete entry;
			continue;
		}
		fFaces.push_back(entry);
		std::string family = lower(entry->family);
		std::string typo = lower(entry->typoFamily);
		fFamilies[family].push_back(entry);
		if (typo != family)
			fFamilies[typo].push_back(entry);
	}
	hb_blob_destroy(blob);
}


bool
FontFiles::_Load(FontFace* face)
{
	if (face->face != NULL)
		return true;
	hb_blob_t* blob = hb_blob_create_from_file_or_fail(face->path.c_str());
	if (blob == NULL)
		return false;
	face->face = hb_face_create(blob, face->index);
	hb_blob_destroy(blob);
	return face->face != NULL;
}


FontFace*
FontFiles::_Best(const std::vector<FontFace*>& list, uint16_t faceBits)
{
	float wanted = (faceBits & kBoldFace) != 0 ? 700 : 400;
	bool italic = (faceBits & kItalicFace) != 0;
	FontFace* best = NULL;
	float bestScore = 0;
	for (size_t i = 0; i < list.size(); i++) {
		FontFace* face = list[i];
		// A variable font covers every weight.
		float weight = face->variable ? wanted : face->weight;
		float score = fabsf(weight - wanted);
		if (face->italic != italic)
			score += 1000;
		// Condensed and display cuts share a typographic family; prefer
		// the plain one.
		std::string style = lower(face->typoStyle);
		if (style.find("condensed") != std::string::npos
			|| style.find("expanded") != std::string::npos)
			score += 500;
		if (best == NULL || score < bestScore) {
			best = face;
			bestScore = score;
		}
	}
	return best;
}


FontFace*
FontFiles::Find(const char* family, uint16_t faceBits)
{
	std::lock_guard<std::recursive_mutex> guard(fLock);
	if (family == NULL)
		return NULL;
	std::map<std::string, std::vector<FontFace*> >::iterator found
		= fFamilies.find(lower(family));
	if (found == fFamilies.end()) {
		// Documents from other systems name fonts R5 does not have. Keep
		// their kind (serif, sans, monospaced) instead of falling back to
		// Noto Sans for all of them.
		static const struct {
			const char* name;
			const char* replacement;
		} kSubstitutes[] = {
			{ "times new roman", "Noto Serif" },
			{ "times", "Noto Serif" },
			{ "georgia", "Noto Serif" },
			{ "cambria", "Noto Serif" },
			{ "liberation serif", "Noto Serif" },
			{ "courier new", "Noto Sans Mono" },
			{ "courier", "Noto Sans Mono" },
			{ "consolas", "Noto Sans Mono" },
			{ "liberation mono", "Noto Sans Mono" },
			{ "arial", "Noto Sans" },
			{ "helvetica", "Noto Sans" },
			{ "calibri", "Noto Sans" },
			{ "verdana", "Noto Sans" },
			{ "segoe ui", "Noto Sans" },
			{ "liberation sans", "Noto Sans" },
		};
		std::string name = lower(family);
		for (size_t i = 0; i < sizeof(kSubstitutes) / sizeof(kSubstitutes[0]);
				i++) {
			if (name == kSubstitutes[i].name) {
				found = fFamilies.find(lower(kSubstitutes[i].replacement));
				break;
			}
		}
		if (found == fFamilies.end())
			return NULL;
	}
	return _Best(found->second, faceBits);
}


/*!	Review 5.1 and 5.8: the characters of a face, read once from its
	character map. A face that is not loaded yet is opened only for that
	and closed again: looking for a fallback goes through every font file,
	and keeping them all would hold every font in memory.
*/
hb_set_t*
FontFiles::_Coverage(FontFace* face)
{
	if (face->coverage != NULL)
		return face->coverage;
	face->coverage = hb_set_create();
	if (face->face != NULL) {
		hb_face_collect_unicodes(face->face, face->coverage);
		return face->coverage;
	}
	hb_blob_t* blob = hb_blob_create_from_file_or_fail(face->path.c_str());
	if (blob == NULL)
		return face->coverage;
	hb_face_t* probe = hb_face_create(blob, face->index);
	hb_blob_destroy(blob);
	hb_face_collect_unicodes(probe, face->coverage);
	hb_face_destroy(probe);
	return face->coverage;
}


bool
FontFiles::HasGlyph(FontFace* face, uint32_t codePoint)
{
	std::lock_guard<std::recursive_mutex> guard(fLock);
	if (face == NULL)
		return false;
	return hb_set_has(_Coverage(face), codePoint);
}


//! Like HasGlyph(); the face is not kept open.
bool
FontFiles::_ProbeGlyph(FontFace* face, uint32_t codePoint)
{
	if (face == NULL)
		return false;
	return hb_set_has(_Coverage(face), codePoint);
}


FontFace*
FontFiles::Fallback(uint32_t codePoint, uint16_t faceBits)
{
	std::lock_guard<std::recursive_mutex> guard(fLock);
	uint64_t key = ((uint64_t)codePoint << 8)
		| (faceBits & (kBoldFace | kItalicFace));
	std::map<uint64_t, FontFace*>::iterator cached = fFallbacks.find(key);
	if (cached != fFallbacks.end())
		return cached->second;

	hb_script_t script = hb_unicode_script(hb_unicode_funcs_get_default(),
		codePoint);
	std::vector<const char*> preferred;
	switch (script) {
		case HB_SCRIPT_ARABIC:
			preferred.push_back("Noto Sans Arabic");
			preferred.push_back("Noto Naskh Arabic");
			break;
		case HB_SCRIPT_HEBREW:
			preferred.push_back("Noto Sans Hebrew");
			break;
		case HB_SCRIPT_HAN:
		case HB_SCRIPT_HIRAGANA:
		case HB_SCRIPT_KATAKANA:
		case HB_SCRIPT_HANGUL:
		case HB_SCRIPT_BOPOMOFO:
			preferred.push_back("Noto Sans CJK JP");
			preferred.push_back("Noto Sans CJK SC");
			break;
		case HB_SCRIPT_THAI:
			preferred.push_back("Noto Sans Thai");
			break;
		default:
			break;
	}
	preferred.push_back("Noto Sans");
	preferred.push_back("Noto Sans Symbols");
	preferred.push_back("Noto Sans Symbols2");

	FontFace* result = NULL;
	for (size_t i = 0; i < preferred.size() && result == NULL; i++) {
		FontFace* face = Find(preferred[i], faceBits);
		if (face != NULL && HasGlyph(face, codePoint))
			result = face;
	}
	for (size_t i = 0; i < fFaces.size() && result == NULL; i++) {
		if (_ProbeGlyph(fFaces[i], codePoint))
			result = fFaces[i];
	}
	fFallbacks[key] = result;
	return result;
}


/*static*/ int32_t
FontFiles::SizeKey(float size)
{
	if (!(size >= 1 && size <= 1638))
		size = 12;
	return (int32_t)lroundf(size * 10);
}


// Check of round 8, 2.17: the fonts kept for the next caller. Past this
// the cache lets go of all of them; the layout holds its own references.
static const size_t kMaxFonts = 2048;


FontRef
FontFiles::Font(FontFace* face, float size, uint16_t faceBits)
{
	std::lock_guard<std::recursive_mutex> guard(fLock);
	if (face == NULL || !_Load(face))
		return FontRef();
	bool bold = (faceBits & kBoldFace) != 0;
	bool italic = (faceBits & kItalicFace) != 0;
	// Review 2.17 and 2.18: sizes go in steps of a tenth of a point and
	// the whole path is in the key, however long.
	int32_t tenths = SizeKey(size);
	size = tenths / 10.0f;
	FontKey key(std::make_pair(face, tenths),
		(bold ? 2 : 0) | (italic ? 1 : 0));
	std::map<FontKey, hb_font_t*>::iterator found = fFonts.find(key);
	if (found != fFonts.end())
		return FontRef(hb_font_reference(found->second));
	if (fFonts.size() >= kMaxFonts) {
		for (std::map<FontKey, hb_font_t*>::iterator it = fFonts.begin();
				it != fFonts.end(); it++)
			hb_font_destroy(it->second);
		fFonts.clear();
	}

	hb_font_t* font = hb_font_create(face->face);
	int scale = (int)lroundf(size * 64);
	hb_font_set_scale(font, scale, scale);
	if (face->variable) {
		hb_variation_t weight;
		weight.tag = HB_TAG('w', 'g', 'h', 't');
		weight.value = bold ? 700 : 400;
		hb_font_set_variations(font, &weight, 1);
	} else if (bold && face->weight < 600)
		hb_font_set_synthetic_bold(font, 0.02f, 0.02f, false);
	if (italic && !face->italic)
		hb_font_set_synthetic_slant(font, 0.2f);
	// Check of round 8, N31: windows lay out at the same time; HarfBuzz
	// reads an immutable font from many threads.
	hb_font_make_immutable(font);
	fFonts[key] = font;
	return FontRef(hb_font_reference(font));
}


hb_font_t*
FontFiles::UnitsFont(FontFace* face)
{
	std::lock_guard<std::recursive_mutex> guard(fLock);
	if (face == NULL || !_Load(face))
		return NULL;
	std::map<FontFace*, hb_font_t*>::iterator found = fUnitsFonts.find(face);
	if (found != fUnitsFonts.end())
		return found->second;
	hb_font_t* font = hb_font_create(face->face);
	hb_ot_font_set_funcs(font);
	hb_font_make_immutable(font);
	fUnitsFonts[face] = font;
	return font;
}


}	// namespace Writan
