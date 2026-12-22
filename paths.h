#ifndef BRAVETRACE_PATHS_H
#define BRAVETRACE_PATHS_H

#include <windows.h>
#include <string>

std::wstring runtime_directory();
std::wstring runtime_file_path(const wchar_t* name);
std::wstring brave_executable_path();
bool initialize_session_directory();
std::wstring session_directory();
std::wstring session_file_path(const wchar_t* name);
std::string narrow_path(const std::wstring& path);
std::string session_file_path_narrow(const wchar_t* name);

#endif
