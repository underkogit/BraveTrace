#include "logger.h"

DWORD WINAPI watch_netlog(LPVOID param);

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        write_log("DllMain called");
        HANDLE thread = CreateThread(nullptr, 0, watch_netlog, nullptr, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
        } else {
            write_log("netlog watcher thread failed");
        }
    }
    return TRUE;
}
