/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One person: a card to read, or a form to change.
 */
#ifndef PERSON_PANE_H
#define PERSON_PANE_H


#include <GroupView.h>

#include <vector>

#include "PersonFields.h"


class BBitmap;
class BTextView;

namespace BAppearanceKit {
	class BTextField;
}


class PersonPane : public BGroupView {
public:
								PersonPane();

			// A line in the middle, with a button for a new person or not.
			void				ShowEmpty(const char* text, bool canAdd);
			// Both take the picture.
			void				ShowCard(const PersonValues& values,
									BBitmap* picture);
			void				ShowForm(const PersonValues& values,
									BBitmap* picture);

			// What is in the form now.
			PersonValues		FormValues() const;
			// Keeps the field with the focus in sight.
			void				ShowFocus();

private:
			void				_Clear();
			BGroupView*			_AddSheet();
			void				_AddRows(BGroupView* sheet,
									const char* title,
									const std::vector<PersonRow>& rows);
			void				_AddField(BGroupView* sheet, int index);

			PersonValues		fValues;
			std::vector<BAppearanceKit::BTextField*> fFields;
				// NULL for one that is not shown
			BTextView*			fNotes;
			BView*				fSheet;
};


#endif	// PERSON_PANE_H
