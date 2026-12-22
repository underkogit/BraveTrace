#include <windows.h>
#include <string>
#include <fstream>
#include "paths.h"

std::wstring bravePath;
std::wstring dllPath;
std::wstring netLogPath;
HWND mainWindow = nullptr;
DWORD processId = 0;
HANDLE processHandle = nullptr;
std::ofstream loaderLog;

void log_error(const char* action, DWORD error) {
    loaderLog << action << " failed, GetLastError=" << error << "\n";
    loaderLog.flush();
}

bool is_brave_process(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[32768];
    DWORD length = static_cast<DWORD>(sizeof(path) / sizeof(path[0]));
    bool matches = QueryFullProcessImageNameW(process, 0, path, &length) && CompareStringOrdinal(path, -1, bravePath.c_str(), -1, TRUE) == CSTR_EQUAL;
    CloseHandle(process);
    return matches;
}

struct WindowMatch {
    HWND window;
    DWORD processId;
};

BOOL CALLBACK find_window_callback(HWND window, LPARAM param) {
    WindowMatch* match = reinterpret_cast<WindowMatch*>(param);
    if (!IsWindowVisible(window) || GetWindowTextLengthW(window) == 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (!pid || !is_brave_process(pid)) return TRUE;
    match->window = window;
    match->processId = pid;
    return FALSE;
}

bool find_brave_window() {
    WindowMatch match = { nullptr, 0 };
    EnumWindows(find_window_callback, reinterpret_cast<LPARAM>(&match));
    if (!match.window) return false;
    mainWindow = match.window;
    processId = match.processId;
    return true;
}

struct CloseMatch {
    DWORD processId;
    int count;
};

BOOL CALLBACK close_window_callback(HWND window, LPARAM param) {
    CloseMatch* close = reinterpret_cast<CloseMatch*>(param);
    if (!IsWindowVisible(window) || GetWindowTextLengthW(window) == 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != close->processId) return TRUE;
    PostMessageW(window, WM_CLOSE, 0, 0);
    ++close->count;
    return TRUE;
}

bool close_running_brave() {
    if (!find_brave_window()) {
        loaderLog << "No running Brave window\n";
        loaderLog.flush();
        return true;
    }
    DWORD closingProcessId = processId;
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, closingProcessId);
    if (!process) {
        log_error("OpenProcess for restart", GetLastError());
        return false;
    }
    CloseMatch close = { closingProcessId, 0 };
    EnumWindows(close_window_callback, reinterpret_cast<LPARAM>(&close));
    loaderLog << "Closing Brave windows: " << close.count << "\n";
    loaderLog.flush();
    DWORD waitResult = WaitForSingleObject(process, 5000);
    if (waitResult == WAIT_TIMEOUT) {
        loaderLog << "Brave did not close in time, terminating\n";
        loaderLog.flush();
        TerminateProcess(process, 0);
        WaitForSingleObject(process, 3000);
    } else if (waitResult != WAIT_OBJECT_0) {
        log_error("WaitForSingleObject", GetLastError());
    }
    CloseHandle(process);
    for (int i = 0; i < 50; ++i) {
        if (!find_brave_window()) return true;
        Sleep(100);
    }
    loaderLog << "Brave windows are still open\n";
    loaderLog.flush();
    return false;
}

bool restart_browser() {
    if (!close_running_brave()) return false;
    if (!DeleteFileW(netLogPath.c_str())) {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) log_error("DeleteFileW netlog", error);
    }
    std::wstring commandLine = L"\"" + bravePath + L"\" --restore-last-session --log-net-log=\"" + netLogPath + L"\"";
    std::wstring mutableCommand = commandLine;
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(bravePath.c_str(), &mutableCommand[0], nullptr, nullptr, FALSE, CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi)) {
        log_error("CreateProcess", GetLastError());
        return false;
    }
    loaderLog << "Browser launched with NetLog, pid=" << pi.dwProcessId << "\n";
    loaderLog.flush();
    const ULONGLONG deadline = GetTickCount64() + 20000;
    bool found = false;
    while (GetTickCount64() < deadline) {
        if (find_brave_window()) {
            found = true;
            break;
        }
        Sleep(250);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!found) {
        loaderLog << "Brave window not found within timeout\n";
        loaderLog.flush();
        return false;
    }
    if (GetFileAttributesW(netLogPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        loaderLog << "NetLog file was not created\n";
        loaderLog.flush();
    }
    return true;
}

bool inject_dll() {
    if (!processId) {
        loaderLog << "No target process\n";
        loaderLog.flush();
        return false;
    }
    const DWORD access = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ | SYNCHRONIZE;
    processHandle = OpenProcess(access, FALSE, processId);
    if (!processHandle) {
        DWORD error = GetLastError();
        log_error("OpenProcess", error);
        if (error == ERROR_ACCESS_DENIED) {
            loaderLog << "Run loader as administrator\n";
            loaderLog.flush();
        }
        return false;
    }
    loaderLog << "Target process opened, pid=" << processId << "\n";
    loaderLog.flush();
    if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        log_error("GetFileAttributesW", GetLastError());
        CloseHandle(processHandle);
        processHandle = nullptr;
        return false;
    }
    const SIZE_T pathBytes = (dllPath.size() + 1) * sizeof(wchar_t);
    LPVOID remotePath = VirtualAllocEx(processHandle, nullptr, pathBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remotePath) {
        log_error("VirtualAllocEx", GetLastError());
        CloseHandle(processHandle);
        processHandle = nullptr;
        return false;
    }
    SIZE_T writtenBytes = 0;
    if (!WriteProcessMemory(processHandle, remotePath, dllPath.c_str(), pathBytes, &writtenBytes) || writtenBytes != pathBytes) {
        DWORD error = GetLastError();
        log_error("WriteProcessMemory", error);
        VirtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
        CloseHandle(processHandle);
        processHandle = nullptr;
        return false;
    }
    HMODULE hKernel = GetModuleHandleW(L"kernel32.dll");
    if (!hKernel) {
        log_error("GetModuleHandleW", GetLastError());
        VirtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
        CloseHandle(processHandle);
        processHandle = nullptr;
        return false;
    }
    FARPROC loadLibraryProc = GetProcAddress(hKernel, "LoadLibraryW");
    if (!loadLibraryProc) {
        log_error("GetProcAddress", GetLastError());
        VirtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
        CloseHandle(processHandle);
        processHandle = nullptr;
        return false;
    }
    LPTHREAD_START_ROUTINE loadLibraryAddress = reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<void*>(loadLibraryProc));
    HANDLE threadHandle = CreateRemoteThread(processHandle, nullptr, 0, loadLibraryAddress, remotePath, 0, nullptr);
    if (!threadHandle) {
        log_error("CreateRemoteThread", GetLastError());
        VirtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
        CloseHandle(processHandle);
        processHandle = nullptr;
        return false;
    }
    loaderLog << "Injection thread started\n";
    loaderLog.flush();
    DWORD waitResult = WaitForSingleObject(threadHandle, 10000);
    bool loaded = false;
    if (waitResult == WAIT_OBJECT_0) {
        DWORD module = 0;
        if (GetExitCodeThread(threadHandle, &module)) {
            loaded = module != 0;
            loaderLog << (loaded ? "Remote LoadLibraryW succeeded\n" : "Remote LoadLibraryW failed\n");
            loaderLog.flush();
        } else {
            log_error("GetExitCodeThread", GetLastError());
        }
        VirtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
    } else if (waitResult == WAIT_TIMEOUT) {
        loaderLog << "Injection thread timed out\n";
        loaderLog.flush();
    } else {
        log_error("WaitForSingleObject", GetLastError());
    }
    CloseHandle(threadHandle);
    CloseHandle(processHandle);
    processHandle = nullptr;
    return loaded;
}

bool is_elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation = {};
    DWORD size = 0;
    bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) && elevation.TokenIsElevated;
    CloseHandle(token);
    return elevated;
}

int main() {
    if (!initialize_session_directory()) return 1;
    loaderLog.open(session_file_path_narrow(L"loader_log.log").c_str(), std::ios::app);
    if (!loaderLog.is_open()) return 1;
    bravePath = brave_executable_path();
    dllPath = runtime_file_path(L"hook4.dll");
    netLogPath = session_file_path(L"netlog.json");
    loaderLog << "Loader started\n";
    loaderLog << "Session directory: " << narrow_path(session_directory()) << "\n";
    loaderLog.flush();
    if (!is_elevated()) {
        loaderLog << "Administrator rights are required\n";
        loaderLog.flush();
        return 1;
    }
    if (!restart_browser()) {
        loaderLog << "Browser restart failed\n";
        loaderLog.flush();
        return 1;
    }
    loaderLog << "Browser window found\n";
    loaderLog.flush();
    if (inject_dll()) {
        loaderLog << "DLL injected successfully\n";
        loaderLog.flush();
        return 0;
    }
    loaderLog << "DLL injection failed\n";
    loaderLog.flush();
    return 1;
}
