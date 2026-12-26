/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What every part of TakeNotes knows.
 */
#ifndef TAKE_NOTES_H
#define TAKE_NOTES_H


#include <GraphicsDefs.h>
#include <InterfaceDefs.h>
#include <SupportDefs.h>


// TakeNotes' own signature and file type, so its notes keep opening
extern const char* const kSignature;
extern const char* const kNoteType;

extern const rgb_color kPaperColors[];
extern const int32 kPaperColorCount;
	// yellow, orange, pink, green, blue, white; the first is the default

enum {
	kMsgNewNote = 'tnnw',
	kMsgOpenPanel = 'tnop',
	kMsgOpenPath = 'tnph',
		// "path": string
	kMsgRing = 'tnrg',
		// "path": string, "title": string, "alarm": int64
	kMsgNoteClosed = 'tncl',
		// "window": pointer
	kMsgShowInDeskbar = 'tndb',
	kMsgAbout = 'tnab'
};


rgb_color	ink_for(rgb_color paper);
	// the colour of text, buttons and labels on this paper
rgb_color	shade(rgb_color paper, float amount);
	// the paper with a little of its ink
bool		same_color(rgb_color a, rgb_color b);
	// whatever the alpha is
float		px(float value);
	// a size at font size 12, for the size of the plain font


#endif	// TAKE_NOTES_H
