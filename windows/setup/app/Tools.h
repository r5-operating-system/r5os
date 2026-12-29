/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_TOOLS_H
#define R5_SETUP_TOOLS_H


#include <windows.h>

#include <functional>
#include <string>
#include <vector>


/*!	R5 Setup's steps are the tools of windows/setup (r5-check, r5-room,
	r5-bfs-copy, r5-start, r5-locale, r5-state), linked into R5Setup.exe.
	"R5Setup.exe --tool <name> <arguments>" runs one; the window runs each
	as its own process of the same program, so a step that fails or stops
	cannot leave the window's process in a broken state, and reads its
	lines through a pipe.
*/

// Runs the tool of argv[2] in this process; returns its exit code, or -1
// when there is no such tool.
int		r5_tool_run(int argc, char** argv);


struct ToolResult {
	DWORD						exitCode;
	std::vector<std::string>	lines;		// what it printed, line by line
	std::string					errors;		// what it wrote to stderr
};


/*!	Runs "R5Setup.exe --tool <arguments>" and waits for it. \a input is
	written to its standard input and the pipe closed (the password for
	r5-bfs-copy --install: never on a command line). \a line is called
	for each line it prints, on the calling thread, as it comes. Returns
	false when the process could not be started. When the event \a cancel is
	set the tool is ended where it is: only for one that can go on later.
*/
bool	r5_tool_spawn(const std::vector<std::string>& arguments,
			const std::string& input, ToolResult& result,
			const std::function<void(const std::string&)>& line = nullptr,
			void* cancel = nullptr);


/*!	The value of "KEY=value" in \a lines, or empty. */
std::string	r5_tool_value(const std::vector<std::string>& lines,
			const char* key);


std::string	r5_utf8(const std::wstring& text);
std::wstring r5_wide(const std::string& text);


#endif	// R5_SETUP_TOOLS_H
