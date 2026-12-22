#include "logger.h"
#include "paths.h"
#include <string>
#include <unordered_map>
#include <vector>

struct PendingRequest {
    std::string method;
    std::string url;
};

static std::unordered_map<int, PendingRequest> pendingRequests;

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void append_utf8(std::string& out, unsigned int codePoint) {
    if (codePoint <= 0x7F) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

static bool read_json_string(const std::string& line, size_t quotePos, std::string& value, size_t* endPos = nullptr) {
    if (quotePos >= line.size() || line[quotePos] != '"') return false;
    value.clear();
    size_t i = quotePos + 1;
    while (i < line.size()) {
        unsigned char c = static_cast<unsigned char>(line[i++]);
        if (c == '"') {
            if (endPos) *endPos = i;
            return true;
        }
        if (c != '\\') {
            value.push_back(static_cast<char>(c));
            continue;
        }
        if (i >= line.size()) return false;
        char escaped = line[i++];
        switch (escaped) {
            case '"': value.push_back('"'); break;
            case '\\': value.push_back('\\'); break;
            case '/': value.push_back('/'); break;
            case 'b': value.push_back('\b'); break;
            case 'f': value.push_back('\f'); break;
            case 'n': value.push_back('\n'); break;
            case 'r': value.push_back('\r'); break;
            case 't': value.push_back('\t'); break;
            case 'u': {
                if (i + 4 > line.size()) return false;
                unsigned int codePoint = 0;
                for (int j = 0; j < 4; ++j) {
                    int digit = hex_value(line[i + j]);
                    if (digit < 0) return false;
                    codePoint = (codePoint << 4) | static_cast<unsigned int>(digit);
                }
                i += 4;
                if (codePoint >= 0xD800 && codePoint <= 0xDBFF && i + 6 <= line.size() && line[i] == '\\' && line[i + 1] == 'u') {
                    unsigned int low = 0;
                    bool validLow = true;
                    for (int j = 0; j < 4; ++j) {
                        int digit = hex_value(line[i + 2 + j]);
                        if (digit < 0) {
                            validLow = false;
                            break;
                        }
                        low = (low << 4) | static_cast<unsigned int>(digit);
                    }
                    if (validLow && low >= 0xDC00 && low <= 0xDFFF) {
                        codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                        i += 6;
                    }
                }
                append_utf8(value, codePoint);
                break;
            }
            default:
                return false;
        }
    }
    return false;
}

static bool read_string_field(const std::string& line, const char* field, std::string& value) {
    std::string needle = std::string("\"") + field + "\":\"";
    size_t pos = line.find(needle);
    if (pos == std::string::npos) return false;
    return read_json_string(line, pos + needle.size() - 1, value);
}

static bool is_event_type(const std::string& line, int type) {
    std::string needle = "\"type\":" + std::to_string(type);
    size_t pos = line.find(needle);
    if (pos == std::string::npos) return false;
    size_t end = pos + needle.size();
    return end < line.size() && (line[end] == ',' || line[end] == '}');
}

static bool read_source_id(const std::string& line, int& id) {
    const std::string needle = "\"source\":{\"id\":";
    size_t pos = line.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.size();
    size_t end = pos;
    while (end < line.size() && line[end] >= '0' && line[end] <= '9') ++end;
    if (end == pos) return false;
    try {
        id = std::stoi(line.substr(pos, end - pos));
    } catch (...) {
        return false;
    }
    return true;
}

static bool read_headers(const std::string& line, std::vector<std::string>& headers) {
    const std::string needle = "\"headers\":[";
    size_t pos = line.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.size();
    while (pos < line.size()) {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t' || line[pos] == ',' || line[pos] == '\r' || line[pos] == '\n')) ++pos;
        if (pos >= line.size()) return false;
        if (line[pos] == ']') return true;
        if (line[pos] != '"') return false;
        std::string header;
        if (!read_json_string(line, pos, header, &pos)) return false;
        headers.push_back(header);
    }
    return false;
}

static void process_netlog_line(const std::string& line) {
    if (is_event_type(line, 137)) {
        std::string method;
        std::string url;
        std::string requestType;
        if (!read_string_field(line, "method", method) || !read_string_field(line, "url", url)) return;
        read_string_field(line, "request_type", requestType);
        int sourceId = 0;
        if (read_source_id(line, sourceId)) {
            if (pendingRequests.size() > 10000) pendingRequests.clear();
            pendingRequests[sourceId] = { method, url };
        }
        std::string message = "HTTP request: " + method + " " + url;
        if (!requestType.empty()) message += " [" + requestType + "]";
        write_log(message.c_str());
    } else if (is_event_type(line, 242)) {
        std::vector<std::string> headers;
        if (!read_headers(line, headers)) return;
        int sourceId = 0;
        std::string label = "HTTP headers:";
        if (read_source_id(line, sourceId)) {
            auto it = pendingRequests.find(sourceId);
            if (it != pendingRequests.end()) {
                label += " " + it->second.method + " " + it->second.url;
            }
        }
        write_log(label.c_str());
        for (const std::string& header : headers) {
            write_log(header.c_str());
        }
    }
}

static HANDLE open_netlog_file() {
    std::wstring path = session_file_path(L"netlog.json");
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

DWORD WINAPI watch_netlog(LPVOID param) {
    (void)param;
    HANDLE file = INVALID_HANDLE_VALUE;
    bool waitingLogged = false;
    while (file == INVALID_HANDLE_VALUE) {
        file = open_netlog_file();
        if (file == INVALID_HANDLE_VALUE) {
            if (!waitingLogged) {
                write_log("netlog watcher waiting");
                waitingLogged = true;
            }
            Sleep(250);
        }
    }
    write_log("netlog watcher started");
    std::string pending;
    char buffer[65536];
    for (;;) {
        DWORD bytesRead = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &bytesRead, nullptr)) break;
        if (bytesRead == 0) {
            Sleep(100);
            continue;
        }
        pending.append(buffer, bytesRead);
        size_t start = 0;
        for (;;) {
            size_t newline = pending.find('\n', start);
            if (newline == std::string::npos) break;
            process_netlog_line(pending.substr(start, newline - start));
            start = newline + 1;
        }
        if (start > 0) pending.erase(0, start);
        if (pending.size() > 16u * 1024u * 1024u) pending.clear();
    }
    write_log("netlog watcher stopped");
    CloseHandle(file);
    return 0;
}
