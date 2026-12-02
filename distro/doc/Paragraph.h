/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_PARAGRAPH_H
#define _R5_PARAGRAPH_H


#include <String.h>

#include <document/Block.h>
#include <document/DocumentDefs.h>


namespace BDocumentKit {


class BTextRun;


// A paragraph: its attributes, its tab stops, and its text as runs. It
// always has at least one run, also when it is empty, so the look of the
// next typed character is known. Offsets are bytes in the UTF-8 text.
// Neighbouring runs with the same attributes are joined.
class BParagraph : public BBlock {
public:
								BParagraph(
									const character_attributes& attributes);
								BParagraph(const BParagraph& other);
	virtual						~BParagraph();

	virtual	BBlock*				Clone() const;
	virtual	status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

			const paragraph_attributes& Attributes() const;
			void				SetAttributes(
									const paragraph_attributes& attributes,
									uint32 mask = B_PARAGRAPH_ALL);

			int32				CountTabStops() const;
			tab_stop			TabStopAt(int32 index) const;
			void				SetTabStops(const tab_stop* stops,
									int32 count);

			// The whole text, without a line end.
			const char*			Text() const;
			int32				Length() const;

			int32				CountRuns() const;
			const BTextRun*		RunAt(int32 index) const;
			// The run that holds `offset`; at a run boundary the run
			// before it (where typing continues).
			int32				RunIndexAt(int32 offset) const;
			const character_attributes& AttributesAt(int32 offset) const;

			void				InsertText(int32 offset, const char* text,
									int32 length,
									const character_attributes& attributes);
			void				DeleteText(int32 offset, int32 length);
			void				SetCharacterAttributes(int32 offset,
									int32 length,
									const character_attributes& attributes,
									uint32 mask);
			// Moves the text from `offset` on into a new paragraph with the
			// same attributes, which the caller owns.
			BParagraph*			Split(int32 offset);
			// Appends the runs of `other`.
			void				Append(const BParagraph& other);

private:
			struct Data;

			void				_Join();
			int32				_SplitRunAt(int32 offset);

	virtual	void				_ReservedParagraph1();
	virtual	void				_ReservedParagraph2();
	virtual	void				_ReservedParagraph3();
	virtual	void				_ReservedParagraph4();

			BParagraph&			operator=(const BParagraph&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_PARAGRAPH_H
