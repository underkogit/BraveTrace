#include "paths.h"
#include <shlobj.h>
#include <shellapi.h>
#include <cstdio>

static const wchar_t* sessionEnvName = L"BRAVETRACE_SESSION_DIR";
static const DWORD pathBufferSize = 32768;

static bool path_exists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

static std::wstring documents_directory() {
    PWSTR knownPath = nullptr;
    HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HRESULT result = SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_CREATE, nullptr, &knownPath);
    std::wstring documents;
    if (SUCCEEDED(result) && knownPath) documents = knownPath;
    if (knownPath) CoTaskMemFree(knownPath);
    if (SUCCEEDED(initResult)) CoUninitialize();
    return documents;
}

std::wstring runtime_directory() {
    wchar_t path[pathBufferSize];
    DWORD length = GetModuleFileNameW(nullptr, path, pathBufferSize);
    if (length == 0 || length >= pathBufferSize) return {};
    std::wstring result(path, length);
    size_t slash = result.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    return result.substr(0, slash);
}

std::wstring runtime_file_path(const wchar_t* name) {
    std::wstring directory = runtime_directory();
    if (directory.empty()) return name ? std::wstring(name) : std::wstring();
    return directory + L"\\" + name;
}

std::wstring brave_executable_path() {
    wchar_t value[pathBufferSize];
    DWORD length = GetEnvironmentVariableW(L"BRAVETRACE_BRAVE", value, pathBufferSize);
    if (length > 0 && length < pathBufferSize) return std::wstring(value, length);
    std::wstring candidates[3];
    length = GetEnvironmentVariableW(L"ProgramFiles", value, pathBufferSize);
    if (length > 0 && length < pathBufferSize) candidates[0] = std::wstring(value, length) + L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe";
    length = GetEnvironmentVariableW(L"ProgramFiles(x86)", value, pathBufferSize);
    if (length > 0 && length < pathBufferSize) candidates[1] = std::wstring(value, length) + L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe";
    length = GetEnvironmentVariableW(L"LOCALAPPDATA", value, pathBufferSize);
    if (length > 0 && length < pathBufferSize) candidates[2] = std::wstring(value, length) + L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe";
    for (const std::wstring& candidate : candidates) {
        if (!candidate.empty() && path_exists(candidate)) return candidate;
    }
    if (!candidates[0].empty()) return candidates[0];
    return L"C:\\Program Files\\BraveSoftware\\Brave-Browser\\Application\\brave.exe";
}

bool initialize_session_directory() {
    std::wstring documents = documents_directory();
    if (documents.empty()) return false;
    std::wstring root = documents + L"\\BraveTrace";
    if (!CreateDirectoryW(root.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    SYSTEMTIME now = {};
    GetLocalTime(&now);
    wchar_t stamp[64] = {};
    swprintf(stamp, 64, L"%04u-%02u-%02u_%02u-%02u-%02u", static_cast<unsigned int>(now.wYear), static_cast<unsigned int>(now.wMonth), static_cast<unsigned int>(now.wDay), static_cast<unsigned int>(now.wHour), static_cast<unsigned int>(now.wMinute), static_cast<unsigned int>(now.wSecond));
    for (unsigned int attempt = 1; attempt < 10000; ++attempt) {
        std::wstring name = stamp;
        if (attempt > 1) name += L"_" + std::to_wstring(attempt);
        std::wstring session = root + L"\\" + name;
        if (CreateDirectoryW(session.c_str(), nullptr)) {
            SetEnvironmentVariableW(sessionEnvName, session.c_str());
            return true;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS) return false;
    }
    return false;
}

std::wstring session_directory() {
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (arguments) {
        const std::wstring prefix = L"--log-net-log=";
        for (int i = 0; i < argumentCount; ++i) {
            std::wstring argument = arguments[i];
            if (argument.compare(0, prefix.size(), prefix) != 0) continue;
            std::wstring netlogPath = argument.substr(prefix.size());
            size_t slash = netlogPath.find_last_of(L"\\/");
            if (slash != std::wstring::npos && slash > 0) {
                std::wstring result = netlogPath.substr(0, slash);
                LocalFree(arguments);
                return result;
            }
        }
        LocalFree(arguments);
    }
    wchar_t value[pathBufferSize];
    DWORD length = GetEnvironmentVariableW(sessionEnvName, value, pathBufferSize);
    if (length > 0 && length < pathBufferSize) return std::wstring(value, length);
    return runtime_directory();
}

std::wstring session_file_path(const wchar_t* name) {
    return session_directory() + L"\\" + name;
}

std::string narrow_path(const std::wstring& path) {
    if (path.empty()) return {};
    int size = WideCharToMultiByte(CP_ACP, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(size, '\0');
    WideCharToMultiByte(CP_ACP, 0, path.c_str(), -1, &result[0], size, nullptr, nullptr);
    result.resize(size - 1);
    return result;
}

std::string session_file_path_narrow(const wchar_t* name) {
    return narrow_path(session_file_path(name));
}
