/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_FONT_FILES_H
#define WRITAN_FONT_FILES_H


// Portable C++ (no Be API), so the layout test also runs on the build host.

#include <stdint.h>
#include <sys/types.h>

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <hb.h>
#include <hb-ot.h>


namespace Writan {


// The face bits of BFont (InterfaceDefs.h), so this file needs no Be header.
enum {
	kItalicFace		= 0x0001,
	kUnderscoreFace	= 0x0002,
	kStrikeoutFace	= 0x0010,
	kBoldFace		= 0x0020
};


struct FontFace {
	std::string		path;
	unsigned		index;			// in a collection
	std::string		family;			// name ID 1
	std::string		style;			// name ID 2
	std::string		typoFamily;		// name ID 16, or the family
	std::string		typoStyle;		// name ID 17, or the style
	float			weight;			// OS/2 weight class, 400 regular
	bool			italic;
	bool			variable;
	hb_face_t*		face;			// loaded on first use
	hb_set_t*		coverage;		// its characters, read on first use
};


// Every font file in the font directories, by family and style, and the
// HarfBuzz fonts made from them. A family name matches the family of
// either the legacy or the typographic name.
class FontFiles {
public:
								FontFiles();
								~FontFiles();

			// Reads the font files under `path`, its folders too.
			void				AddDirectory(const char* path);

			// The face that draws `family` with `face` bits; a near
			// weight or slant when there is no exact one. NULL when the
			// family is not installed.
			FontFace*			Find(const char* family, uint16_t face);

			// The first face that has `codePoint`: the families for its
			// script first, then any. NULL when none has it.
			FontFace*			Fallback(uint32_t codePoint, uint16_t face);

			bool				HasGlyph(FontFace* face, uint32_t codePoint);

			// A HarfBuzz font of `face` at `size` points; positions come in
			// 1/64 point. Bold on a variable font sets its weight axis;
			// bold or italic the file lacks is synthesized.
			hb_font_t*			Font(FontFace* face, float size,
									uint16_t faceBits);

			int32_t				CountFaces() const
									{ return (int32_t)fFaces.size(); }

private:
			void				_AddDirectory(const char* path,
									std::set<std::pair<dev_t, ino_t> >&
										visited);
			void				_AddFile(const char* path);
			bool				_ProbeGlyph(FontFace* face,
									uint32_t codePoint);
			bool				_Load(FontFace* face);
			hb_set_t*			_Coverage(FontFace* face);
			FontFace*			_Best(const std::vector<FontFace*>& list,
									uint16_t face);

			std::vector<FontFace*> fFaces;
			std::map<std::string, std::vector<FontFace*> > fFamilies;
				// lower-case family name to its faces
			// Review 5.1: a font by its face, size in tenths of a point,
			// bold and italic; no string key.
			typedef std::pair<std::pair<FontFace*, int32_t>, int>
								FontKey;
			std::map<FontKey, hb_font_t*> fFonts;
			std::map<uint64_t, FontFace*> fFallbacks;
				// code point and bold and italic, to the face found
			mutable std::recursive_mutex fLock;
};


}	// namespace Writan


#endif	// WRITAN_FONT_FILES_H
