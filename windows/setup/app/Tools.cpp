/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "Tools.h"

#include <string.h>


// The tools' own main(), renamed when they are built into R5Setup.exe
// (CMakeLists.txt).
int r5_bfs_copy_main(int argc, const char* const* argv);
int r5_room_main(int argc, char** argv);
int r5_start_main(int argc, char** argv);
int r5_locale_main(int argc, char** argv);
int r5_check_main(int argc, char** argv);
int r5_state_main(int argc, char** argv);
int r5_download_main(int argc, char** argv);


int
r5_tool_run(int argc, char** argv)
{
	if (argc < 3)
		return -1;
	const char* name = argv[2];
	// The tool sees itself as argv[0].
	int count = argc - 2;
	char** arguments = argv + 2;
	if (strcmp(name, "bfs-copy") == 0)
		return r5_bfs_copy_main(count, arguments);
	if (strcmp(name, "room") == 0)
		return r5_room_main(count, arguments);
	if (strcmp(name, "start") == 0)
		return r5_start_main(count, arguments);
	if (strcmp(name, "locale") == 0)
		return r5_locale_main(count, arguments);
	if (strcmp(name, "check") == 0)
		return r5_check_main(count, arguments);
	if (strcmp(name, "state") == 0)
		return r5_state_main(count, arguments);
	if (strcmp(name, "download") == 0)
		return r5_download_main(count, arguments);
	return -1;
}


std::string
r5_utf8(const std::wstring& text)
{
	if (text.empty())
		return std::string();
	int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(),
		NULL, 0, NULL, NULL);
	std::string result(size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &result[0],
		size, NULL, NULL);
	return result;
}


std::wstring
r5_wide(const std::string& text)
{
	if (text.empty())
		return std::wstring();
	int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(),
		NULL, 0);
	std::wstring result(size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &result[0],
		size);
	return result;
}


// Quotes one argument for CreateProcess as CommandLineToArgvW reads it.
static std::wstring
quote(const std::wstring& argument)
{
	if (!argument.empty()
		&& argument.find_first_of(L" \t\"") == std::wstring::npos)
		return argument;
	std::wstring result = L"\"";
	size_t backslashes = 0;
	for (wchar_t c : argument) {
		if (c == L'\\') {
			backslashes++;
			continue;
		}
		if (c == L'"')
			result.append(backslashes * 2 + 1, L'\\');
		else
			result.append(backslashes, L'\\');
		backslashes = 0;
		result += c;
	}
	result.append(backslashes * 2, L'\\');
	result += L'"';
	return result;
}


namespace {

struct ErrorReader {
	HANDLE		pipe;
	std::string	text;
};

}	// namespace


static DWORD WINAPI
read_errors(void* data)
{
	ErrorReader* reader = (ErrorReader*)data;
	char buffer[4096];
	DWORD read;
	while (ReadFile(reader->pipe, buffer, sizeof(buffer), &read, NULL)
		&& read > 0) {
		// Enough to say what went wrong; a tool that writes more is cut.
		if (reader->text.size() < 65536)
			reader->text.append(buffer, read);
	}
	return 0;
}


static DWORD WINAPI
end_on_cancel(void* data)
{
	// The process and the event
	HANDLE* handles = (HANDLE*)data;
	if (WaitForMultipleObjects(2, handles, FALSE, INFINITE)
			== WAIT_OBJECT_0 + 1) {
		TerminateProcess(handles[0], 3);
	}
	return 0;
}


bool
r5_tool_spawn(const std::vector<std::string>& arguments,
	const std::string& input, ToolResult& result,
	const std::function<void(const std::string&)>& line, void* cancel)
{
	result.exitCode = (DWORD)-1;
	result.lines.clear();
	result.errors.clear();

	wchar_t program[MAX_PATH];
	if (GetModuleFileNameW(NULL, program, MAX_PATH) == MAX_PATH)
		return false;
	std::wstring commandLine = quote(program) + L" --tool";
	for (const std::string& argument : arguments)
		commandLine += L" " + quote(r5_wide(argument));

	SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
	HANDLE outRead = NULL;
	HANDLE outWrite = NULL;
	HANDLE errRead = NULL;
	HANDLE errWrite = NULL;
	HANDLE inRead = NULL;
	HANDLE inWrite = NULL;
	if (!CreatePipe(&outRead, &outWrite, &inherit, 0)
		|| !CreatePipe(&errRead, &errWrite, &inherit, 0)
		|| !CreatePipe(&inRead, &inWrite, &inherit, 0)) {
		HANDLE handles[] = { outRead, outWrite, errRead, errWrite, inRead,
			inWrite };
		for (HANDLE handle : handles) {
			if (handle != NULL)
				CloseHandle(handle);
		}
		return false;
	}
	// Only the child's ends are inherited.
	SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW startup = { sizeof(startup) };
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = inRead;
	startup.hStdOutput = outWrite;
	startup.hStdError = errWrite;
	PROCESS_INFORMATION process = {};
	bool started = CreateProcessW(program, &commandLine[0], NULL, NULL, TRUE,
		CREATE_NO_WINDOW, NULL, NULL, &startup, &process) != 0;
	CloseHandle(outWrite);
	CloseHandle(errWrite);
	CloseHandle(inRead);
	if (!started) {
		CloseHandle(outRead);
		CloseHandle(errRead);
		CloseHandle(inWrite);
		return false;
	}

	// A tool that did not get all of its input refuses it itself; the caller
	// hears it too.
	DWORD written = 0;
	bool sent = input.empty()
		|| (WriteFile(inWrite, input.data(), (DWORD)input.size(), &written,
				NULL) && written == input.size());
	CloseHandle(inWrite);

	ErrorReader reader = { errRead, std::string() };
	HANDLE errorThread = CreateThread(NULL, 0, read_errors, &reader, 0, NULL);

	HANDLE cancelHandles[2] = { process.hProcess, cancel };
	HANDLE cancelThread = cancel != NULL
		? CreateThread(NULL, 0, end_on_cancel, cancelHandles, 0, NULL) : NULL;

	std::string pending;
	char buffer[4096];
	DWORD read;
	while (ReadFile(outRead, buffer, sizeof(buffer), &read, NULL) && read > 0) {
		pending.append(buffer, read);
		size_t end;
		while ((end = pending.find('\n')) != std::string::npos) {
			std::string text = pending.substr(0, end);
			if (!text.empty() && text.back() == '\r')
				text.pop_back();
			pending.erase(0, end + 1);
			result.lines.push_back(text);
			if (line)
				line(text);
		}
	}
	if (!pending.empty()) {
		result.lines.push_back(pending);
		if (line)
			line(pending);
	}
	CloseHandle(outRead);

	WaitForSingleObject(process.hProcess, INFINITE);
	GetExitCodeProcess(process.hProcess, &result.exitCode);
	if (cancelThread != NULL) {
		WaitForSingleObject(cancelThread, INFINITE);
		CloseHandle(cancelThread);
	}
	if (errorThread != NULL) {
		WaitForSingleObject(errorThread, INFINITE);
		CloseHandle(errorThread);
	}
	CloseHandle(errRead);
	result.errors = reader.text;
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return sent;
}


std::string
r5_tool_value(const std::vector<std::string>& lines, const char* key)
{
	size_t length = strlen(key);
	for (const std::string& line : lines) {
		if (line.compare(0, length, key) == 0 && line.size() > length
			&& line[length] == '=')
			return line.substr(length + 1);
	}
	return std::string();
}
