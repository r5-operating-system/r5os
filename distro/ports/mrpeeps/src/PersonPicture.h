/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The round picture of a person, and the rows of the list.
 */
#ifndef PERSON_PICTURE_H
#define PERSON_PICTURE_H


#include <ListItem.h>
#include <String.h>
#include <View.h>


class BBitmap;


float		px(float value);
	// a size at font size 12, for the size of the plain font


class PersonItem : public BListItem {
public:
								PersonItem(const char* name, int32 person);

			int32				Person() const { return fPerson; }

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

private:
			BString				fName;
			int32				fPerson;
};


// The picture on the card. It takes a file that is dropped on it.
class PersonPicture : public BView {
public:
								PersonPicture(const char* name,
									BBitmap* picture);
									// takes the picture; NULL for the
									// first letter
	virtual						~PersonPicture();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

private:
			BString				fName;
			BBitmap*			fRound;
};


#endif	// PERSON_PICTURE_H
