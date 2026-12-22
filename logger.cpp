#include "logger.h"
#include "paths.h"
#include <fstream>
#include <mutex>

static std::ofstream logFile;
static std::mutex logMutex;

void write_log(const char* msg) {
    std::lock_guard<std::mutex> lock(logMutex);
    if (!logFile.is_open()) {
        logFile.open(session_file_path_narrow(L"data_log.log").c_str(), std::ios::app);
    }
    if (logFile.is_open()) {
        logFile << msg << "\n";
        logFile.flush();
    }
}
