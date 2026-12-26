/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What LibreSprite asks the system, with the Storage Kit.
 */

#ifndef HAIKU_SUPPORT_H
#define HAIKU_SUPPORT_H


#include <string>


namespace haiku_support {


// The path of the program file; "" when it is not known.
std::string	app_path();
// The person's own settings folder.
std::string	settings_path();
// Opens a file or an address with its preferred program.
bool		open(const std::string& path);
// Shows a folder in Tracker, or the folder of a file with the file selected.
bool		open_folder(const std::string& path);


}	// namespace haiku_support


#endif	// HAIKU_SUPPORT_H
