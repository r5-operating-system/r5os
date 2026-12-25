/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A person as a file, the way Haiku's People and Sendan know it.
 */
#ifndef PERSON_FILE_H
#define PERSON_FILE_H


#include <Entry.h>
#include <String.h>

#include <vector>

#include "PersonFields.h"


class BBitmap;


struct Person {
								Person();

			status_t			Load(const entry_ref& ref);
			// Writes what changed. A new person gets a file in the folder.
			// The file keeps the name of the person, unless somebody gave it
			// another one.
			status_t			Save(const PersonValues& changed,
									const char* folder);
			bool				IsNew() const { return ref.name == NULL; }
			std::string			Name() const { return shown_name(values); }

			entry_ref			ref;
			ino_t				node;
			time_t				modified;
			PersonValues		values;
};


// "people" in the person's home, where People and Sendan look as well.
status_t	people_folder(BString* path);

void		load_people(const char* folder, std::vector<Person>& people);

// The picture is the content of the file. The caller owns the bitmap.
BBitmap*	read_picture(const entry_ref& ref);
status_t	write_picture(const entry_ref& ref, BBitmap* picture);
				// NULL takes it away

status_t	move_to_trash(const entry_ref& ref);


#endif	// PERSON_FILE_H
