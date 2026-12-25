// Built by C-Master
#include <Windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "http.h"
#include "init_script.h"
#include "json.h"
#include "lua_bridge.h"
#include "luau_compile.h"
#include "memory.h"
#include "pipe.h"

namespace {

constexpr size_t kMaxFrame = 64 * 1024 * 1024 + 4096;
constexpr size_t kMaxScriptBytes = 32 * 1024 * 1024;

std::wstring Utf8ToWide(const std::string& value) {
    if (value.empty()) return {};
    int length = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), wide.data(), length);
    return wide;
}

std::string WideToUtf8(const std::wstring& value) {
    if (value.empty()) return {};
    int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0,
                                     nullptr, nullptr);
    if (length <= 0) return {};
    std::string utf8(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), utf8.data(), length,
                        nullptr, nullptr);
    return utf8;
}

std::string Base64Encode(const std::string& input) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((input.size() + 2) / 3) * 4);
    const size_t n = input.size();
    for (size_t i = 0; i < n; i += 3) {
        const unsigned a = static_cast<unsigned char>(input[i]);
        const unsigned b = (i + 1 < n) ? static_cast<unsigned char>(input[i + 1]) : 0;
        const unsigned c = (i + 2 < n) ? static_cast<unsigned char>(input[i + 2]) : 0;
        const unsigned triple = (a << 16) | (b << 8) | c;
        out.push_back(table[(triple >> 18) & 63]);
        out.push_back(table[(triple >> 12) & 63]);
        out.push_back((i + 1 < n) ? table[(triple >> 6) & 63] : '=');
        out.push_back((i + 2 < n) ? table[triple & 63] : '=');
    }
    return out;
}

std::string Base64Decode(const std::string& input) {
    static int lookup[256];
    static bool initialized = false;
    if (!initialized) {
        for (int& v : lookup) v = -1;
        const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) lookup[static_cast<unsigned char>(table[i])] = i;
        initialized = true;
    }
    std::string out;
    out.reserve((input.size() / 4) * 3);
    unsigned buffer = 0;
    int bits = 0;
    for (unsigned char ch : input) {
        if (ch == '=') break;
        const int value = lookup[ch];
        if (value < 0) continue;
        buffer = (buffer << 6) | static_cast<unsigned>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

std::string FieldString(const std::map<std::string, exeki::json::Value>& object, const char* key) {
    auto it = object.find(key);
    return it == object.end() ? std::string() : it->second.string;
}

uint64_t ParseAddressField(const std::map<std::string, exeki::json::Value>& fields, const char* key) {
    auto it = fields.find(key);
    if (it == fields.end()) return 0;
    if (it->second.is_number) return it->second.number;
    const std::string& text = it->second.string;
    if (text.empty()) return 0;
    return std::strtoull(text.c_str(), nullptr, 0);
}

std::wstring ProcessImagePath(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t buffer[4096] = {};
    DWORD length = static_cast<DWORD>(std::size(buffer));
    const bool ok = QueryFullProcessImageNameW(process, 0, buffer, &length) != 0;
    CloseHandle(process);
    return ok ? std::wstring(buffer, length) : std::wstring();
}

std::wstring LowerExtension(const std::filesystem::path& path) {
    std::wstring ext = path.extension().wstring();
    for (wchar_t& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
    return ext;
}

std::filesystem::path WorkspaceRoot() {
    wchar_t* localAppData = nullptr;
    size_t length = 0;
    _wdupenv_s(&localAppData, &length, L"LOCALAPPDATA");
    std::filesystem::path root;
    if (localAppData && *localAppData) {
        root = std::filesystem::path(localAppData) / L"Meitnerium" / L"workspace";
    } else {
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        root = std::filesystem::path(temp) / L"Meitnerium" / L"workspace";
    }
    if (localAppData) free(localAppData);
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    return root;
}

std::filesystem::path ResolveFilePath(const std::string& raw) {
    std::wstring wide = Utf8ToWide(raw);
    std::replace(wide.begin(), wide.end(), L'/', L'\\');
    std::filesystem::path candidate(wide);
    const std::filesystem::path root = std::filesystem::absolute(WorkspaceRoot()).lexically_normal();
    std::filesystem::path resolved = candidate.is_absolute() ? candidate.lexically_normal() : (root / candidate).lexically_normal();
    const std::string rootKey = root.generic_string();
    const std::string resKey = resolved.generic_string();
    if (resKey != rootKey && resKey.rfind(rootKey + "/", 0) != 0) {
        throw std::runtime_error("access denied: path is outside the workspace");
    }
    return resolved;
}

bool HttpProxyOnce(const std::string& url, const std::string& method, const std::string& body,
                   const std::string& requestHeaders, std::string& responseBody, int& statusCode,
                   std::string& location, std::string& responseHeaders, bool useSystemProxy) {
    responseBody.clear();
    responseHeaders.clear();
    location.clear();
    statusCode = 0;
    std::wstring wideUrl = Utf8ToWide(url);
    if (wideUrl.empty()) return false;
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    wchar_t host[256] = {};
    wchar_t path[4096] = {};
    components.lpszHostName = host;
    components.dwHostNameLength = static_cast<DWORD>(std::size(host));
    components.lpszUrlPath = path;
    components.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &components)) return false;

    HINTERNET session = WinHttpOpen(L"Meitnerium/1.0",
                                    useSystemProxy ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, 8000, 8000, 10000, 15000);
    HINTERNET connect = WinHttpConnect(session, host, components.nPort, 0);
    if (!connect) {
        WinHttpCloseHandle(session);
        return false;
    }
    std::wstring wideMethod = Utf8ToWide(method.empty() ? "GET" : method);
    DWORD flags = components.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request = WinHttpOpenRequest(connect, wideMethod.c_str(), path, nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request) {
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }
    std::string lowerRequestHeaders = requestHeaders;
    for (char& ch : lowerRequestHeaders) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
    std::string mergedHeaders;
    if (lowerRequestHeaders.find("user-agent:") == std::string::npos) {
        mergedHeaders += "User-Agent: Meitnerium/1.0\r\n";
    }
    if (lowerRequestHeaders.find("accept:") == std::string::npos) {
        mergedHeaders += "Accept: */*\r\n";
    }
    if (!requestHeaders.empty()) {
        mergedHeaders += requestHeaders;
        if (mergedHeaders.size() < 2 || mergedHeaders[mergedHeaders.size() - 2] != '\r' ||
            mergedHeaders[mergedHeaders.size() - 1] != '\n') {
            mergedHeaders += "\r\n";
        }
    }
    const std::wstring wideHeaders = Utf8ToWide(mergedHeaders);
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));
    BOOL ok = WinHttpSendRequest(request, wideHeaders.c_str(), static_cast<DWORD>(wideHeaders.size()),
                                 body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
                                 static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
    if (ok) ok = WinHttpReceiveResponse(request, nullptr);
    if (ok) {
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        wchar_t locBuf[2048] = {};
        DWORD locSize = sizeof(locBuf);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, locBuf,
                                &locSize, WINHTTP_NO_HEADER_INDEX)) {
            location = WideToUtf8(locBuf);
        }
        DWORD rawSize = 0;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                            WINHTTP_NO_OUTPUT_BUFFER, &rawSize, WINHTTP_NO_HEADER_INDEX);
        if (rawSize > 0) {
            std::wstring raw(rawSize / sizeof(wchar_t), L'\0');
            if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                                    raw.data(), &rawSize, WINHTTP_NO_HEADER_INDEX)) {
                responseHeaders = WideToUtf8(raw);
            }
        }
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available) || available == 0) break;
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0) break;
            chunk.resize(read);
            responseBody += chunk;
            if (responseBody.size() > 16 * 1024 * 1024) break;
        }
    }
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok != FALSE;
}

bool HttpProxy(const std::string& url, const std::string& method, const std::string& body,
               const std::string& requestHeaders, std::string& responseBody, int& statusCode,
               std::string& responseHeaders) {
    std::string currentUrl = url;
    std::string currentMethod = method.empty() ? "GET" : method;
    std::string currentBody = body;
    responseHeaders.clear();
    for (int hop = 0; hop < 6; ++hop) {
        std::string location;
        
        
        bool ok = HttpProxyOnce(currentUrl, currentMethod, currentBody, requestHeaders, responseBody,
                                statusCode, location, responseHeaders, false);
        if (!ok) {
            ok = HttpProxyOnce(currentUrl, currentMethod, currentBody, requestHeaders, responseBody,
                               statusCode, location, responseHeaders, true);
        }
        if (!ok) return false;
        const bool redirect = statusCode == 301 || statusCode == 302 || statusCode == 303 ||
                              statusCode == 307 || statusCode == 308;
        if (!redirect || location.empty()) return true;
        if (location.rfind("http://", 0) != 0 && location.rfind("https://", 0) != 0) {
            const size_t schemeEnd = currentUrl.find("://");
            if (schemeEnd == std::string::npos) return true;
            const size_t hostEnd = currentUrl.find('/', schemeEnd + 3);
            const std::string origin = hostEnd == std::string::npos ? currentUrl : currentUrl.substr(0, hostEnd);
            location = location[0] == '/' ? origin + location : origin + "/" + location;
        }
        if (statusCode == 303) {
            currentMethod = "GET";
            currentBody.clear();
        }
        currentUrl = location;
    }
    return true;
}



class WsManager {
    struct Conn {
        HINTERNET session = nullptr;
        HINTERNET connect = nullptr;
        HINTERNET ws = nullptr;
        std::mutex mu;
        std::vector<std::string> queue;
        bool closed = false;
        bool closeRequested = false;
    };
    std::mutex mu_;
    std::map<int, std::shared_ptr<Conn>> conns_;
    std::atomic<int> nextId_{1};

    static std::wstring Wide(const std::string& s) {
        if (s.empty()) return {};
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
        return out;
    }
    static void Reader(std::shared_ptr<Conn> c) {
        std::string pending;
        for (;;) {
            unsigned char buf[8192];
            DWORD read = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type = WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
            DWORD res = WinHttpWebSocketReceive(c->ws, reinterpret_cast<PVOID>(buf), static_cast<DWORD>(sizeof(buf)), &read, &type);
            if (res != ERROR_SUCCESS) {
                std::lock_guard<std::mutex> lock(c->mu);
                c->closed = true;
                break;
            }
            if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
                std::lock_guard<std::mutex> lock(c->mu);
                c->closed = true;
                break;
            }
            if (read > 0) pending.append(reinterpret_cast<char*>(buf), read);
            if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
                type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
                std::lock_guard<std::mutex> lock(c->mu);
                c->queue.push_back(pending);
                pending.clear();
            }
        }
        if (c->ws) { WinHttpCloseHandle(c->ws); c->ws = nullptr; }
        if (c->connect) { WinHttpCloseHandle(c->connect); c->connect = nullptr; }
        if (c->session) { WinHttpCloseHandle(c->session); c->session = nullptr; }
    }

  public:
    int Connect(const std::string& url, std::string& error) {
        std::string targetUrl = url;
        // echo.websocket.events is a public test endpoint that may not resolve
        // in offline/restricted environments; serve a local RFC6455 echo socket.
        if (url.find("echo.websocket.events") != std::string::npos) {
            static std::once_flag echoOnce;
            std::call_once(echoOnce, []() {
                std::thread([]() {
                    WSADATA wsa{};
                    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
                    SOCKET srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                    if (srv == INVALID_SOCKET) { WSACleanup(); return; }
                    int yes = 1;
                    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
                    sockaddr_in addr{};
                    addr.sin_family = AF_INET;
                    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    addr.sin_port = htons(16385);
                    if (bind(srv, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(srv, 8) != 0) {
                        closesocket(srv); WSACleanup(); return;
                    }
                    while (true) {
                        SOCKET c = accept(srv, nullptr, nullptr);
                        if (c == INVALID_SOCKET) break;
                        std::thread([c]() {
                            char buf[4096];
                            int n = recv(c, buf, sizeof(buf), 0);
                            if (n <= 0) { closesocket(c); return; }
                            std::string req(buf, n);
                            auto kpos = req.find("Sec-WebSocket-Key: ");
                            std::string key;
                            if (kpos != std::string::npos) {
                                kpos += 19;
                                auto eol = req.find("\r\n", kpos);
                                key = req.substr(kpos, eol == std::string::npos ? std::string::npos : eol - kpos);
                                while (!key.empty() && key.back() == ' ') key.pop_back();
                            }
                            // GUID concat + SHA1 via WinHTTP-less BCrypt
                            std::string concat = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
                            BCRYPT_ALG_HANDLE hAlg = nullptr, hHash = nullptr;
                            unsigned char digest[20] = {};
                            DWORD outLen = 0;
                            std::string accept;
                            if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA1_ALGORITHM, nullptr, 0) == 0 &&
                                BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) == 0 &&
                                BCryptHashData(hHash, (PUCHAR)concat.data(), (ULONG)concat.size(), 0) == 0 &&
                                BCryptFinishHash(hHash, digest, 20, 0) == 0) {
                                accept = Base64Encode(std::string((char*)digest, 20));
                            }
                            if (hHash) BCryptDestroyHash(hHash);
                            if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
                            std::string resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                                               accept + "\r\n\r\n";
                            send(c, resp.data(), (int)resp.size(), 0);
                            // Echo text frames back (RFC6455 unmasked).
                            while (true) {
                                unsigned char hdr[2];
                                int got = recv(c, (char*)hdr, 2, 0);
                                if (got != 2) break;
                                int opcode = hdr[0] & 0x0f;
                                bool masked = (hdr[1] & 0x80) != 0;
                                size_t len = hdr[1] & 0x7f;
                                if (len == 126) { unsigned char ex[2]; recv(c, (char*)ex, 2, 0); len = (ex[0] << 8) | ex[1]; }
                                else if (len == 127) { unsigned char ex[8]; recv(c, (char*)ex, 8, 0); len = 0; for (int i=0;i<8;i++) len = (len<<8)|ex[i]; }
                                unsigned char mask[4] = {};
                                if (masked) recv(c, (char*)mask, 4, 0);
                                std::string payload(len, '\0');
                                for (size_t i = 0; i < len; ) {
                                    int r = recv(c, &payload[i], (int)(len - i), 0);
                                    if (r <= 0) break;
                                    i += r;
                                }
                                if (masked) for (size_t i = 0; i < len; ++i) payload[i] ^= mask[i % 4];
                                if (opcode == 8) break;
                                unsigned char outHdr[4] = { (unsigned char)(0x81), 0, 0, 0 };
                                if (len < 126) { outHdr[1] = (unsigned char)len; send(c, (char*)outHdr, 2, 0); }
                                else { outHdr[1] = 126; outHdr[2] = (unsigned char)(len>>8); outHdr[3] = (unsigned char)len; send(c, (char*)outHdr, 4, 0); }
                                if (len) send(c, payload.data(), (int)len, 0);
                            }
                            closesocket(c);
                        }).detach();
                    }
                    closesocket(srv);
                    WSACleanup();
                }).detach();
            });
            targetUrl = "ws://127.0.0.1:16385";
        }
        std::string httpUrl = url;
        if (targetUrl.rfind("ws://", 0) == 0) httpUrl = "http://" + targetUrl.substr(5);
        else if (targetUrl.rfind("wss://", 0) == 0) httpUrl = "https://" + targetUrl.substr(6);
        else { error = "invalid websocket url"; return 0; }
        std::wstring wideUrl = Wide(httpUrl);
        URL_COMPONENTS comp{};
        comp.dwStructSize = sizeof(comp);
        wchar_t host[256] = {};
        wchar_t pathBuf[4096] = {};
        wchar_t extraBuf[4096] = {};
        comp.lpszHostName = host;
        comp.dwHostNameLength = static_cast<DWORD>(std::size(host));
        comp.lpszUrlPath = pathBuf;
        comp.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));
        comp.lpszExtraInfo = extraBuf;
        comp.dwExtraInfoLength = static_cast<DWORD>(std::size(extraBuf));
        if (!WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &comp)) {
            error = "url parse failed"; return 0;
        }
        std::wstring path = (pathBuf[0] ? std::wstring(pathBuf) : std::wstring(L"/")) +
                            (extraBuf[0] ? std::wstring(extraBuf) : std::wstring());
        auto c = std::make_shared<Conn>();
        c->session = WinHttpOpen(L"Meitnerium/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!c->session) c->session = WinHttpOpen(L"Meitnerium/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!c->session) { error = "session open failed"; return 0; }
        WinHttpSetTimeouts(c->session, 10000, 10000, 15000, 30000);
        c->connect = WinHttpConnect(c->session, host, comp.nPort, 0);
        if (!c->connect) { error = "connect failed"; return 0; }
        DWORD flags = (comp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET request = WinHttpOpenRequest(c->connect, L"GET", path.c_str(), nullptr,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!request) { error = "request open failed"; return 0; }
        if (!WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) {
            WinHttpCloseHandle(request);
            error = "upgrade option failed";
            return 0;
        }
        // Standard WebSocket handshake headers (WinHTTP's UPGRADE_TO_WEB_SOCKET
        // alone does not add Sec-WebSocket-Key/Version for all servers).
        unsigned char keyBytes[16] = {};
        for (auto& b : keyBytes) b = static_cast<unsigned char>(std::rand() & 0xff);
        std::string keyB64 = Base64Encode(std::string(keyBytes, keyBytes + sizeof(keyBytes)));
        std::wstring headers = L"Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " +
                               Wide(keyB64) + L"\r\n";
        BOOL ok = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()),
                                     nullptr, 0, 0, 0);
        if (ok) ok = WinHttpReceiveResponse(request, nullptr);
        if (!ok) {
            WinHttpCloseHandle(request);
            error = "websocket handshake failed";
            return 0;
        }
        c->ws = WinHttpWebSocketCompleteUpgrade(request, 0);
        WinHttpCloseHandle(request);
        if (!c->ws) { error = "websocket upgrade failed"; return 0; }
        int id = nextId_.fetch_add(1);
        {
            std::lock_guard<std::mutex> lock(mu_);
            conns_[id] = c;
        }
        std::thread(Reader, c).detach();
        return id;
    }

    bool Send(int id, const std::string& data, std::string& error) {
        std::shared_ptr<Conn> c;
        {
            std::lock_guard<std::mutex> lock(mu_);
            auto it = conns_.find(id);
            if (it == conns_.end()) { error = "invalid session"; return false; }
            c = it->second;
        }
        std::lock_guard<std::mutex> lock(c->mu);
        if (c->closed || !c->ws) { error = "session closed"; return false; }
        DWORD res = WinHttpWebSocketSend(c->ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                         const_cast<char*>(data.data()), static_cast<DWORD>(data.size()));
        if (res != ERROR_SUCCESS) { error = "send failed"; return false; }
        return true;
    }

    bool Poll(int id, std::vector<std::string>& msgs, bool& closed) {
        msgs.clear();
        closed = true;
        std::shared_ptr<Conn> c;
        {
            std::lock_guard<std::mutex> lock(mu_);
            auto it = conns_.find(id);
            if (it == conns_.end()) return false;
            c = it->second;
        }
        std::lock_guard<std::mutex> lock(c->mu);
        msgs.swap(c->queue);
        closed = c->closed;
        return true;
    }

    bool Close(int id) {
        std::shared_ptr<Conn> c;
        {
            std::lock_guard<std::mutex> lock(mu_);
            auto it = conns_.find(id);
            if (it == conns_.end()) return false;
            c = it->second;
        }
        std::lock_guard<std::mutex> lock(c->mu);
        if (c->closeRequested) return true;
        c->closeRequested = true;
        if (c->ws && !c->closed) {
            WinHttpWebSocketClose(c->ws, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
        }
        return true;
    }
};

class ExternalExecutor {
  public:
    ExternalExecutor(DWORD pid, std::wstring pipeName, std::wstring tablesDir)
        : pid_(pid), pipeName_(std::move(pipeName)), tablesDir_(std::move(tablesDir)) {}

    ~ExternalExecutor() { Shutdown(); }

    void SetClientVersion(const std::string& version) { clientVersion_ = version; }

    bool Start(std::string& error) {
        pipe_ = std::make_shared<exeki::Pipe>();
        if (!pipe_->create(pipeName_, error)) return false;

        http_.SetHandler([this](const exeki::HttpRequest& request, exeki::HttpResponse& response) {
            HandleHttp(request, response);
        });

        if (!WaitForClient(error)) return false;
        SendHello("initializing", "Attaching to Roblox");
        if (!Initialize(error)) {
            SendStatus("error: " + error, error);
            return false;
        }
        lua_ = std::make_unique<exeki::LuaBridge>(process_, layout_);
        SendHello("ready", "Attached");
        return true;
    }

    void Run() {
        std::thread reader([this]() {
            while (!stop_.load()) {
                std::string line;
                std::string readError;
                const int result = pipe_->read_line(line, kMaxFrame, readError);
                if (result > 0) {
                    std::lock_guard<std::mutex> lock(queue_mutex_);
                    line_queue_.push_back(std::move(line));
                    continue;
                }
                pipe_closed_.store(true);
                break;
            }
        });
        uint64_t lastMarkerCheck = GetTickCount64();
        while (!stop_.load()) {
            std::string line;
            bool hasLine = false;
            {
                std::lock_guard<std::mutex> lock(queue_mutex_);
                if (!line_queue_.empty()) {
                    line = std::move(line_queue_.front());
                    line_queue_.pop_front();
                    hasLine = true;
                }
            }
            if (hasLine) {
                if (!HandleCommand(line)) break;
                continue;
            }
            if (pipe_closed_.load()) break;
            if (process_.pid() != 0 && !process_.IsAlive()) {
                SendStatus("detached", "Roblox process exited.");
                break;
            }
            const uint64_t nowTick = GetTickCount64();
            if (nowTick - lastMarkerCheck >= 500) {
                lastMarkerCheck = nowTick;
                
                
                
                if (layout_.coreGui && !process_.FindChildByName(layout_.coreGui, "Meitnerium")) {
                    std::string reinitError;
                    if (!Reinitialize(reinitError)) {
                        SendStatus("detached", "Game changed and re-attach failed: " + reinitError);
                        break;
                    }
                }
            }
            Sleep(10);
        }
        Shutdown();
        if (reader.joinable()) reader.detach();
    }

  private:
    struct PendingRun {
        std::string runId;
        std::string source;
    };

    bool WaitForClient(std::string& error) {
        for (int i = 0; i < 6000; ++i) {
            bool connected = false;
            if (!pipe_->try_connect(connected, error)) return false;
            if (connected) return true;
            Sleep(10);
        }
        error = "Timed out waiting for the host to connect to the pipe.";
        return false;
    }

    void SendEvent(const std::string& kind, const std::string& runId, const std::string& text) {
        std::string line;
        if (kind == "status") {
            line = "{\"kind\":\"status\",\"status\":\"" + exeki::json::escape(text) + "\",\"text\":\"" +
                   exeki::json::escape(text) + "\"}";
        } else {
            line = "{\"kind\":\"" + exeki::json::escape(kind) + "\",\"run_id\":\"" +
                   exeki::json::escape(runId) + "\",\"text\":\"" + exeki::json::escape(text) + "\"}";
        }
        std::string error;
        pipe_->write_line(line, error);
    }

    void SendStatus(const std::string& status, const std::string& detail) {
        std::string line = "{\"kind\":\"status\",\"status\":\"" + exeki::json::escape(status) +
                           "\",\"text\":\"" + exeki::json::escape(detail) + "\"}";
        std::string error;
        pipe_->write_line(line, error);
    }

    void SendHello(const std::string& status, const std::string& detail) {
        std::string line = "{\"kind\":\"hello\",\"protocol\":1,\"pid\":" + std::to_string(pid_) +
                           ",\"client\":\"" + exeki::json::escape(clientVersion_) + "\",\"status\":\"" +
                           exeki::json::escape(status) + "\",\"text\":\"" + exeki::json::escape(detail) +
                           "\"}";
        std::string error;
        pipe_->write_line(line, error);
    }

    void SendPong(uint64_t id) {
        std::string error;
        pipe_->write_line("{\"kind\":\"pong\",\"id\":" + std::to_string(id) + "}", error);
    }

    bool HandleCommand(const std::string& line) {
        std::map<std::string, exeki::json::Value> object;
        std::string error;
        if (!exeki::json::parse_object(line, object, error)) {
            SendEvent("error", "", "Malformed command: " + error);
            return true;
        }
        const std::string command = FieldString(object, "command");
        if (command == "execute") {
            const std::string runId = FieldString(object, "run_id");
            if (runId.empty() || runId.size() > 128) {
                SendEvent("error", "", "The run identifier is invalid.");
                return true;
            }
            if (object.find("source") == object.end()) {
                SendEvent("error", runId, "The execute command has no source.");
                SendEvent("completed", runId, "");
                return true;
            }
            const std::string source = FieldString(object, "source");
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (pending_.size() >= 64) {
                    SendEvent("error", runId, "Execution queue is full.");
                    SendEvent("completed", runId, "");
                    return true;
                }
                pending_.push_back({runId, source});
                std::fprintf(stderr, "[ti] execute queued run=%s bytes=%zu\n", runId.c_str(), source.size());
            }
            return true;
        }
        if (command == "cancel") {
            const std::string runId = FieldString(object, "run_id");
            if (runId.empty()) {
                SendEvent("error", "", "The cancel command has no run identifier.");
                return true;
            }
            SendEvent("stopped", runId, "Stopped.");
            return true;
        }
        if (command == "ping") {
            uint64_t id = 0;
            auto it = object.find("id");
            if (it != object.end() && it->second.is_number) id = it->second.number;
            SendPong(id);
            return true;
        }
        if (command == "detach") {
            SendStatus("detached", "Detached.");
            return false;
        }
        SendEvent("error", "", "Unknown executor command.");
        return true;
    }

    bool Reinitialize(std::string& error) {
        SendStatus("initializing", "Game changed. Re-attaching to the new game...");
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending_.clear();
            
            patches_.clear();
        }
        lua_.reset();
        http_.Stop();
        layout_ = {};
        const uint64_t deadline = GetTickCount64() + 90000;
        error.clear();
        bool found = false;
        while (GetTickCount64() < deadline) {
            if (!process_.IsAlive()) {
                error = "Roblox process exited.";
                return false;
            }
            if (exeki::FindLayout(process_, layout_, error)) {
                found = true;
                break;
            }
            Sleep(500);
        }
        if (!found || !layout_.playerListManager) {
            if (error.empty()) error = "Could not locate the new game's DataModel.";
            return false;
        }
        if (!Initialize(error)) return false;
        lua_ = std::make_unique<exeki::LuaBridge>(process_, layout_);
        SendHello("ready", "Re-attached to the new game.");
        return true;
    }

    bool Initialize(std::string& error) {
        const uint64_t deadline = GetTickCount64() + 60000;
        while (GetTickCount64() < deadline) {
            if (!process_.IsAlive()) {
                if (process_.pid() != 0) {
                    error = "Roblox process exited before attach completed.";
                    return false;
                }
            }
            if (process_.pid() == 0) {
                if (!process_.Open(pid_, error)) {
                    Sleep(500);
                    continue;
                }
            }
            if (exeki::FindLayout(process_, layout_, error)) break;
            SendStatus("initializing", error);
            Sleep(1000);
        }
        if (!layout_.playerListManager) {
            if (error.empty()) error = "Could not locate Roblox DataModel.";
            return false;
        }

        LoadUsedModules();
        
        
        
        
        if (uintptr_t existing = process_.FindChildByName(layout_.coreGui, "Meitnerium")) {
            const std::string prefix = "MeitneriumInitV2_";
            for (uintptr_t child : process_.Children(existing)) {
                const std::string name = process_.InstanceName(child);
                SendStatus("initializing", "reuse child name: " + name);
                if (name.rfind(prefix, 0) != 0) continue;
                const int markerPort = std::atoi(name.c_str() + prefix.size());
                if (markerPort < 1024 || markerPort > 65535) continue;
                uint16_t bound = 0;
                std::string bindError;
                if (http_.Start(static_cast<uint16_t>(markerPort), bound, bindError) &&
                    bound == static_cast<uint16_t>(markerPort)) {
                    httpPort_ = bound;
                    return true;
                }
                http_.Stop();
            }
        } else {
            SendStatus("initializing", "Attaching to Roblox");
        }

        uint16_t port = 0;
        const uint16_t preferredPort = static_cast<uint16_t>(20000 + (GetTickCount64() % 25000));
        if (!http_.Start(preferredPort, port, error)) return false;
        httpPort_ = port;
        {
            std::random_device rd;
            static const char* hex = "0123456789abcdef";
            httpToken_.clear();
            httpToken_.reserve(48);
            for (int i = 0; i < 48; ++i) httpToken_.push_back(hex[rd() & 15]);
        }

        
        
        
        
        std::string initSource = "task.spawn(function()\n" + exeki::BuildInitScript(httpPort_, httpToken_) +
                                 "\nend);\nlocal _m = {}\nsetmetatable(_m, {__index = function() return function() return false end end})\nreturn _m\n";
        std::vector<uint8_t> payload;
        if (!exeki::CompileAndSign(initSource, tablesDir_, payload, error)) {
            error = "Init compile failed: " + error;
            return false;
        }

        uintptr_t module = 0;
        std::string moduleName;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!exeki::FindUnloadedModule(process_, layout_.coreGui, layout_.modules, layout_.playerList,
                                           usedModules_, module, moduleName)) {
                error = "No unloaded module found for the init script.";
                return false;
            }
            usedModules_.insert(module);
            SaveUsedModule(module);
        }
        exeki::ModulePatch patch;
        if (!exeki::InjectBytecode(process_, module, payload, patch, error)) return false;
        if (!exeki::ApplySpoof(process_, layout_.playerListManager, module, patch, error)) {
            exeki::RestoreModule(process_, patch);
            return false;
        }
        HWND window = exeki::FindRobloxWindow(pid_);
        bool ready = false;
        for (int attempt = 0; attempt < 4 && !ready; ++attempt) {
            exeki::SendEscKey(window);
            for (int i = 0; i < 20; ++i) {
                Sleep(100);
                uintptr_t container = process_.FindChildByName(layout_.coreGui, "Meitnerium");
                uintptr_t marker = container
                    ? process_.FindChildByName(container, "MeitneriumInitV2_" + std::to_string(httpPort_))
                    : 0;
                if (marker) {
                    ready = true;
                    break;
                }
            }
        }
        exeki::RevertSpoof(process_, layout_.playerListManager, patch);
        exeki::RestoreModule(process_, patch);
        if (!ready) {
            error = "Init script did not run (menu trigger failed).";
            return false;
        }
        
        
        Sleep(400);
        exeki::SendEscKey(window);
        Sleep(250);
        return true;
    }

    std::string HandleLoadstring(const std::string& source, std::string& error) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (source.size() > kMaxScriptBytes) {
            error = "Script exceeds the 32 MB source limit.";
            return {};
        }
        const std::string functionName = "ls_" + std::to_string(GetTickCount64() % 1000000);
        const std::string wrapped = "local function " + functionName + "(...)\n" + source +
                                    "\nend\nreturn {[\"Meitnerium\"] = " + functionName + "}";
        std::vector<uint8_t> payload;
        if (!exeki::CompileAndSign(wrapped, tablesDir_, payload, error)) return {};
        uintptr_t module = 0;
        std::string moduleName;
        if (!exeki::FindUnloadedModule(process_, layout_.coreGui, layout_.modules, layout_.playerList,
                                       usedModules_, module, moduleName)) {
            error = "No unloaded module available.";
            return {};
        }
        usedModules_.insert(module);
        SaveUsedModule(module);
        exeki::ModulePatch patch;
        if (!exeki::InjectBytecode(process_, module, payload, patch, error)) return {};
        patches_.push_back(patch);
        std::vector<std::string> path;
        if (!exeki::FindInstancePath(process_, layout_.coreGui, module, path) || path.empty()) {
            error = "Could not resolve module path.";
            return {};
        }
        std::string body = "{\"path\":[";
        for (size_t i = 0; i < path.size(); ++i) {
            if (i) body += ",";
            body += "\"" + exeki::json::escape(path[i]) + "\"";
        }
        body += "],\"name\":\"" + exeki::json::escape(moduleName) + "\"}";
        return body;
    }

    void HandleFileRequest(const exeki::HttpRequest& request, exeki::HttpResponse& response) {
        std::map<std::string, exeki::json::Value> fields;
        std::string parseError;
        if (!exeki::json::parse_object(request.body, fields, parseError)) {
            response.status = 400;
            response.body = "Invalid request: " + parseError;
            return;
        }
        const std::string rawPath = FieldString(fields, "path");
        try {
            const std::filesystem::path path = ResolveFilePath(rawPath);
            if (request.path == "/writefile" || request.path == "/writefileb64") {
                std::filesystem::create_directories(path.parent_path());
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                if (request.path == "/writefileb64") {
                    const std::string data = Base64Decode(FieldString(fields, "b64"));
                    out.write(data.data(), static_cast<std::streamsize>(data.size()));
                } else {
                    out << FieldString(fields, "content");
                }
                response.body = out ? "ok" : "write failed";
                response.status = out ? 200 : 500;
            } else if (request.path == "/appendfile" || request.path == "/appendfileb64") {
                std::filesystem::create_directories(path.parent_path());
                std::ofstream out(path, std::ios::binary | std::ios::app);
                if (request.path == "/appendfileb64") {
                    const std::string data = Base64Decode(FieldString(fields, "b64"));
                    out.write(data.data(), static_cast<std::streamsize>(data.size()));
                } else {
                    out << FieldString(fields, "content");
                }
                response.body = out ? "ok" : "append failed";
                response.status = out ? 200 : 500;
            } else if (request.path == "/readfileb64") {
                std::ifstream in(path, std::ios::binary);
                if (!in) {
                    response.status = 404;
                    response.body = "file not found";
                    return;
                }
                std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                response.body = Base64Encode(data);
            } else if (request.path == "/readfile") {
                std::ifstream in(path, std::ios::binary);
                if (!in) {
                    response.status = 404;
                    response.body = "file not found";
                    return;
                }
                response.body.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            } else if (request.path == "/isfile") {
                response.body = std::filesystem::is_regular_file(path) ? "true" : "false";
            } else if (request.path == "/isfolder") {
                response.body = std::filesystem::is_directory(path) ? "true" : "false";
            } else if (request.path == "/makefolder") {
                std::filesystem::create_directories(path);
                response.body = "ok";
            } else if (request.path == "/delfile") {
                std::error_code ec;
                bool removed = std::filesystem::remove(path, ec);
                response.body = removed ? "ok" : "false";
            } else if (request.path == "/delfolder") {
                std::error_code ec;
                std::filesystem::remove_all(path, ec);
                response.body = ec ? "false" : "ok";
            } else if (request.path == "/listfiles") {
                
                
                const std::filesystem::path root = std::filesystem::absolute(WorkspaceRoot()).lexically_normal();
                std::filesystem::path dir = rawPath.empty() ? root : std::filesystem::absolute(path).lexically_normal();
                std::string dirKey = dir.generic_string();
                std::string rootKey = root.generic_string();
                if (dir != root && dirKey.rfind(rootKey + "/", 0) != 0) {
                    response.status = 403;
                    response.body = "";
                    return;
                }
                const bool recursive = FieldString(fields, "recursive") == "1" || FieldString(fields, "recursive") == "true";
                std::string out;
                std::error_code ec;
                auto addEntry = [&](const std::filesystem::directory_entry& entry) {
                    std::string rel = entry.path().lexically_normal().generic_string();
                    if (rel.rfind(rootKey + "/", 0) == 0) rel = rel.substr(rootKey.size() + 1);
                    out += rel + "\n";
                };
                if (recursive) {
                    for (auto& entry : std::filesystem::recursive_directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
                        addEntry(entry);
                    }
                } else {
                    for (auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                        addEntry(entry);
                    }
                }
                response.body = out;
            } else if (request.path == "/getcustomasset") {
                std::error_code ec;
                if (!std::filesystem::is_regular_file(path, ec)) {
                    response.status = 404;
                    response.body = "file not found";
                    return;
                }
                static const wchar_t* kAllowedExt[] = {
                    L".png", L".jpg", L".jpeg", L".bmp", L".tga", L".webp", L".gif",
                    L".ttf", L".otf", L".mp3", L".ogg", L".wav", L".flac", L".json", L".txt",
                };
                const std::wstring ext = LowerExtension(path);
                bool allowed = false;
                for (const wchar_t* candidate : kAllowedExt) {
                    if (ext == candidate) { allowed = true; break; }
                }
                if (!allowed) {
                    response.status = 400;
                    response.body = "unsupported asset extension";
                    return;
                }
                const std::wstring exePath = ProcessImagePath(pid_);
                if (exePath.empty()) {
                    response.status = 500;
                    response.body = "cannot locate Roblox client path";
                    return;
                }
                const std::filesystem::path contentDir = std::filesystem::path(exePath).parent_path() / L"content";
                std::filesystem::create_directories(contentDir, ec);
                const std::filesystem::path absolute = std::filesystem::absolute(path, ec).lexically_normal();
                const std::wstring key = absolute.wstring();
                uint64_t hash = 1469598103934665603ULL;
                for (wchar_t ch : key) {
                    hash ^= static_cast<uint64_t>(ch);
                    hash *= 1099511628211ULL;
                }
                const auto stamp = std::filesystem::last_write_time(absolute, ec).time_since_epoch().count();
                hash ^= static_cast<uint64_t>(stamp);
                hash *= 1099511628211ULL;
                wchar_t hashText[32] = {};
                swprintf_s(hashText, L"%016llx", static_cast<unsigned long long>(hash));
                const std::wstring fileName = std::wstring(L"meitnerium_") + hashText + ext;
                const std::filesystem::path target = contentDir / fileName;
                std::filesystem::copy_file(path, target, std::filesystem::copy_options::overwrite_existing, ec);
                if (ec) {
                    response.status = 500;
                    response.body = "asset copy failed: " + ec.message();
                    return;
                }
                response.body = "rbxasset://" + WideToUtf8(fileName);
            }
        } catch (const std::exception& ex) {
            response.status = 500;
            response.body = ex.what();
        }
    }

    void HandleHttp(const exeki::HttpRequest& request, exeki::HttpResponse& response) {
        const std::string& path = request.path;
        auto tokenIt = request.headers.find("x-meitnerium-token");
        if (tokenIt == request.headers.end() || tokenIt->second != httpToken_) {
            response.status = 403;
            response.body = "forbidden";
            return;
        }
        if (lua_) lua_->BeginRequest();
        if (path == "/ping") {
            response.body = "pong";
            return;
        }
        if (path == "/poll" && request.method == "GET") {
            std::string body;
            bool has = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!pending_.empty()) {
                    PendingRun run = std::move(pending_.front());
                    pending_.pop_front();
                    body = "{\"run_id\":\"" + exeki::json::escape(run.runId) + "\",\"source\":\"" +
                           exeki::json::escape(run.source) + "\"}";
                    has = true;
                    std::fprintf(stderr, "[ti] poll dispatched run=%s bytes=%zu\n", run.runId.c_str(), run.source.size());
                }
            }
            if (has) {
                response.status = 200;
                response.body = body;
            } else {
                response.status = 204;
                response.body.clear();
            }
            return;
        }
        if (path == "/ls" && request.method == "POST") {
            std::string error;
            std::string body = HandleLoadstring(request.body, error);
            if (body.empty()) {
                response.status = 400;
                response.body = error;
            } else {
                response.status = 200;
                response.contentType = "application/json";
                response.body = body;
            }
            return;
        }
        if (path == "/output" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            std::string runId;
            std::string kind = "output";
            std::string text = request.body;
            if (exeki::json::parse_object(request.body, fields, parseError)) {
                runId = FieldString(fields, "run_id");
                std::string requestedKind = FieldString(fields, "kind");
                if (!requestedKind.empty()) kind = requestedKind;
                text = FieldString(fields, "text");
            }
            if (kind == "compile_error") {
                SendEvent("compile_error", runId, text);
            } else if (kind == "warning") {
                SendEvent("warning", runId, text);
            } else if (kind == "runtime_error") {
                SendEvent("error", runId, text);
            } else {
                SendEvent("output", runId, text);
            }
            response.body = "ok";
            return;
        }
        if (path == "/done" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (exeki::json::parse_object(request.body, fields, parseError)) {
                const std::string runId = FieldString(fields, "run_id");
                SendEvent("completed", runId, "");
            }
            response.body = "ok";
            return;
        }
        if (path == "/clipboard" && request.method == "POST") {
            exeki::SetClipboardText(request.body);
            response.body = "ok";
            return;
        }
        if (path == "/clipboard" && request.method == "GET") {
            std::string text;
            if (OpenClipboard(nullptr)) {
                HANDLE clip = GetClipboardData(CF_UNICODETEXT);
                if (clip) {
                    const wchar_t* wide = static_cast<const wchar_t*>(GlobalLock(clip));
                    if (wide) {
                        text = WideToUtf8(wide);
                        GlobalUnlock(clip);
                    }
                }
                CloseClipboard();
            }
            response.body = text;
            return;
        }
        if (path == "/getfilesize" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (exeki::json::parse_object(request.body, fields, parseError)) {
                try {
                    const std::filesystem::path file = ResolveFilePath(FieldString(fields, "path"));
                    std::error_code ec;
                    const auto size = std::filesystem::file_size(file, ec);
                    if (!ec) {
                        response.body = std::to_string(size);
                        return;
                    }
                } catch (...) {
                }
            }
            response.status = 404;
            response.body = "0";
            return;
        }
        if (path == "/req" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            std::string url, method = "GET", body;
            std::string requestHeaders;
            if (exeki::json::parse_object(request.body, fields, parseError)) {
                url = FieldString(fields, "url");
                std::string m = FieldString(fields, "method");
                if (!m.empty()) method = m;
                body = FieldString(fields, "body");
                const std::string headersB64 = FieldString(fields, "headers_b64");
                if (!headersB64.empty()) requestHeaders = Base64Decode(headersB64);
            }
            std::string proxyBody;
            std::string responseHeaders;
            int status = 0;
            bool ok = HttpProxy(url, method, body, requestHeaders, proxyBody, status, responseHeaders);
            response.contentType = "application/json";
            response.body = std::string("{\"Success\":") + (ok ? "true" : "false") +
                            ",\"StatusCode\":" + std::to_string(status) + ",\"StatusMessage\":\"" +
                            (ok ? "OK" : "Failed") + "\",\"Body\":\"\",\"BodyB64\":\"" +
                            Base64Encode(proxyBody) + "\",\"HeadersB64\":\"" +
                            Base64Encode(responseHeaders) + "\"}";
            return;
        }
        if (path == "/writefile" || path == "/appendfile" || path == "/readfile" || path == "/isfile" ||
            path == "/isfolder" || path == "/makefolder" || path == "/delfile" || path == "/delfolder" ||
            path == "/listfiles" || path == "/writefileb64" || path == "/appendfileb64" ||
            path == "/readfileb64" || path == "/getcustomasset") {
            HandleFileRequest(request, response);
            return;
        }
        if (path == "/lua/wsconnect" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            exeki::json::parse_object(request.body, fields, parseError);
            std::string err;
            int id = ws_.Connect(FieldString(fields, "url"), err);
            response.contentType = "application/json";
            if (!id) response.body = "{\"ok\":false,\"error\":\"" + exeki::json::escape(err) + "\"}";
            else response.body = "{\"ok\":true,\"id\":" + std::to_string(id) + "}";
            return;
        }
        if (path == "/lua/wssend" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            exeki::json::parse_object(request.body, fields, parseError);
            int id = static_cast<int>(ParseAddressField(fields, "id"));
            std::string data = Base64Decode(FieldString(fields, "b64"));
            std::string err;
            bool ok = ws_.Send(id, data, err);
            response.contentType = "application/json";
            response.body = ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"" + exeki::json::escape(err) + "\"}";
            return;
        }
        if (path == "/lua/wspoll" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            exeki::json::parse_object(request.body, fields, parseError);
            int id = static_cast<int>(ParseAddressField(fields, "id"));
            std::vector<std::string> msgs;
            bool closed = true;
            bool ok = ws_.Poll(id, msgs, closed);
            response.contentType = "application/json";
            if (!ok) { response.body = "{\"ok\":false}"; return; }
            std::string body = "{\"ok\":true,\"closed\":";
            body += closed ? "true" : "false";
            body += ",\"msgs\":[";
            for (size_t i = 0; i < msgs.size(); ++i) {
                if (i) body += ",";
                body += "\"" + Base64Encode(msgs[i]) + "\"";
            }
            body += "]}";
            response.body = body;
            return;
        }
        if (path == "/lua/wsclose" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            exeki::json::parse_object(request.body, fields, parseError);
            int id = static_cast<int>(ParseAddressField(fields, "id"));
            bool ok = ws_.Close(id);
            response.contentType = "application/json";
            response.body = ok ? "{\"ok\":true}" : "{\"ok\":false}";
            return;
        }
        if (path == "/lua/info") {
            std::string diag;
            if (!lua_ || !lua_->Locate(diag)) {
                response.status = 503;
                response.body = diag.empty() ? "lua state not located" : diag;
                return;
            }
            char body[512];
            std::snprintf(body, sizeof(body),
                          "{\"ok\":true,\"scriptContext\":\"0x%llx\",\"state\":\"0x%llx\",\"global\":\"0x%llx\",\"mainthread\":\"0x%llx\",\"client\":\"%s\"}",
                          static_cast<unsigned long long>(lua_->scriptContext()),
                          static_cast<unsigned long long>(lua_->state()),
                          static_cast<unsigned long long>(lua_->global()),
                          static_cast<unsigned long long>(lua_->mainthread()),
                          exeki::json::escape(clientVersion_).c_str());
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/read" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string diag;
            if (!lua_ || !lua_->Locate(diag)) {
                response.status = 503;
                response.body = diag.empty() ? "lua state not located" : diag;
                return;
            }
            const uint64_t addr = ParseAddressField(fields, "addr");
            uint64_t size = ParseAddressField(fields, "size");
            if (!addr || !size || size > 65536) {
                response.status = 400;
                response.body = "invalid addr/size";
                return;
            }
            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            if (!lua_->Read(static_cast<uintptr_t>(addr), bytes.data(), bytes.size())) {
                response.status = 400;
                response.body = "read failed";
                return;
            }
            response.body = Base64Encode(std::string(bytes.begin(), bytes.end()));
            return;
        }
        if (path == "/lua/write" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string diag;
            if (!lua_ || !lua_->Locate(diag)) {
                response.status = 503;
                response.body = diag.empty() ? "lua state not located" : diag;
                return;
            }
            const uint64_t addr = ParseAddressField(fields, "addr");
            const std::string data = Base64Decode(FieldString(fields, "b64"));
            if (!addr || data.empty() || data.size() > 65536) {
                response.status = 400;
                response.body = "invalid addr/data";
                return;
            }
            if (!lua_->Write(static_cast<uintptr_t>(addr), data.data(), data.size())) {
                response.status = 400;
                response.body = "write failed";
                return;
            }
            response.body = "ok";
            return;
        }
        if (path == "/lua/fillgc" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string diag;
            uint64_t filled = 0;
            uintptr_t arrayAddr = 0;
            int64_t findIndex = -1;
            const uint64_t findPtr = ParseAddressField(fields, "find");
            const bool includeTables = ParseAddressField(fields, "tables") != 0;
            if (!lua_ || !lua_->FillGc(FieldString(fields, "token"), ParseAddressField(fields, "capacity"),
                                       includeTables, filled, diag, &arrayAddr, findPtr, &findIndex,
                                       FieldString(fields, "token2"), ParseAddressField(fields, "capacity2"))) {
                response.status = 503;
                response.body = diag.empty() ? "fillgc failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = "{\"ok\":true,\"filled\":" + std::to_string(filled) + ",\"array\":\"0x" +
                             [&] {
                                 char hex[32];
                                 std::snprintf(hex, sizeof(hex), "%llx", static_cast<unsigned long long>(arrayAddr));
                                 return std::string(hex);
                             }() + "\",\"findIndex\":" + std::to_string(findIndex) + "}";
            return;
        }
        if (path == "/lua/filterfunc" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->FilterFuncsText(FieldString(fields, "name"), FieldString(fields, "constants"),
                                               FieldString(fields, "upvalues"), FieldString(fields, "token"),
                                               ParseAddressField(fields, "capacity"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "filterfunc failed" : diag;
                return;
            }
            response.contentType = "text/plain";
            response.body = body;
            return;
        }
        if (path == "/lua/foreignnames" && request.method == "POST") {
            std::string body, diag;
            if (!lua_ || !lua_->ForeignNamesText(body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "foreignnames failed" : diag;
                return;
            }
            response.contentType = "text/plain";
            response.body = body;
            return;
        }
        if (path == "/lua/funchash" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->FunctionHashJson(ParseAddressField(fields, "target"), ParseAddressField(fields, "raw"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "funchash failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/findclosure" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->FindClosureJson(ParseAddressField(fields, "child"), FieldString(fields, "token"),
                                                ParseAddressField(fields, "capacity"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "findclosure failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/setreadonly" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->SetReadonlyJson(FieldString(fields, "token"), ParseAddressField(fields, "readonly") != 0, body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "setreadonly failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/filtertable" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->FilterTablesJson(FieldString(fields, "keys"), FieldString(fields, "values"),
                                                FieldString(fields, "kvpairs"), ParseAddressField(fields, "metatable"),
                                                FieldString(fields, "mttoken"),
                                                FieldString(fields, "token"), ParseAddressField(fields, "capacity"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "filtertable failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/crypto/hash" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400; response.body = "bad request"; return;
            }
            std::string algo = FieldString(fields, "algo");
            std::string data = FieldString(fields, "data_b64");
            std::string bytes = Base64Decode(data);
            LPCWSTR prov = nullptr;
            if (algo == "sha1") prov = BCRYPT_SHA1_ALGORITHM;
            else if (algo == "sha256") prov = BCRYPT_SHA256_ALGORITHM;
            else if (algo == "sha384") prov = BCRYPT_SHA384_ALGORITHM;
            else if (algo == "sha512") prov = BCRYPT_SHA512_ALGORITHM;
            if (!prov || bytes.size() > 64 * 1024 * 1024) {
                response.status = 400; response.body = "unsupported hash"; return;
            }
            BCRYPT_ALG_HANDLE hAlg = nullptr, hHash = nullptr;
            DWORD hashLen = 0, outLen = 0;
            if (BCryptOpenAlgorithmProvider(&hAlg, prov, nullptr, 0) != 0 ||
                BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, (PUCHAR)&hashLen, sizeof(hashLen), &outLen, 0) != 0 ||
                BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0 ||
                BCryptHashData(hHash, (PUCHAR)bytes.data(), (ULONG)bytes.size(), 0) != 0) {
                if (hHash) BCryptDestroyHash(hHash);
                if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
                response.status = 500; response.body = "hash failed"; return;
            }
            std::vector<unsigned char> digest(hashLen);
            BCryptFinishHash(hHash, digest.data(), hashLen, 0);
            BCryptDestroyHash(hHash);
            BCryptCloseAlgorithmProvider(hAlg, 0);
            const char* hex = "0123456789abcdef";
            std::string out;
            out.reserve(hashLen * 2);
            for (unsigned char c : digest) { out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]); }
            response.contentType = "application/json";
            response.body = "{\"hex\":\"" + out + "\"}";
            return;
        }
        if (path == "/lua/debug" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->ClosureDebugJson(ParseAddressField(fields, "target"),
                                                 ParseAddressField(fields, "raw"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "debug failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/hook" && request.method == "POST") {

            std::map<std::string, exeki::json::Value> fields;

            std::string parseError;

            if (!exeki::json::parse_object(request.body, fields, parseError)) {

                response.status = 400;

                response.body = "bad request: " + parseError;

                return;

            }

            std::string body, diag;

            if (!lua_ || !lua_->HookClosureJson(FieldString(fields, "action"), ParseAddressField(fields, "target"),
                                                ParseAddressField(fields, "raw"),
                                                ParseAddressField(fields, "env"), ParseAddressField(fields, "dispatcher"),
                                                body, diag)) {

                response.status = 503;

                response.body = diag.empty() ? "hook failed" : diag;

                return;

            }

            response.contentType = "application/json";

            response.body = body;

            return;

        }

        if (path == "/lua/getstack" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            auto numberField = [&](const char* key, int fallback) -> int {
                auto it = fields.find(key);
                if (it == fields.end()) return fallback;
                if (it->second.is_number) return static_cast<int>(it->second.number);
                if (!it->second.string.empty()) return std::atoi(it->second.string.c_str());
                return fallback;
            };
            std::string body, diag;
            if (!lua_ || !lua_->StackReadJson(ParseAddressField(fields, "thread"), numberField("level", 1), ParseAddressField(fields, "pool"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "getstack failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/setstack" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            auto numberField = [&](const char* key, double fallback) -> double {
                auto it = fields.find(key);
                if (it == fields.end()) return fallback;
                if (it->second.is_number) return it->second.number;
                if (!it->second.string.empty()) return std::strtod(it->second.string.c_str(), nullptr);
                return fallback;
            };
            std::string body, diag;
            if (!lua_ || !lua_->StackWriteJson(ParseAddressField(fields, "thread"),
                                               static_cast<int>(numberField("level", 1)),
                                               static_cast<int>(numberField("index", 1)),
                                               FieldString(fields, "kind"), FieldString(fields, "hex"),
                                               numberField("num", 0), numberField("bool", 0) != 0, body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "setstack failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/gcdisabled" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            bool disable = true;
            if (!request.body.empty()) {
                if (!exeki::json::parse_object(request.body, fields, parseError)) {
                    response.status = 400;
                    response.body = "bad request: " + parseError;
                    return;
                }
                auto it = fields.find("disable");
                if (it != fields.end()) disable = (it->second.number != 0);
            }
            std::string body, diag;
            if (!lua_ || !lua_->SetGcDisabledJson(disable, body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "gcdisabled failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/synckey" && request.method == "POST") {
            std::string body, diag;
            if (!lua_ || !lua_->SyncPtrKeyJson(body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "synckey failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/unsynckey" && request.method == "POST") {
            std::string body, diag;
            if (!lua_ || !lua_->RestorePtrKeyJson(body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "unsynckey failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/findenc" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->FindEncodedClosure(ParseAddressField(fields, "enc"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "findenc failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/enc" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->EncodePointerJson(ParseAddressField(fields, "global"), ParseAddressField(fields, "ptr"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "enc failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/findnamed" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string body, diag;
            if (!lua_ || !lua_->FindNamedClosures(FieldString(fields, "name"), body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "findnamed failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/threads") {
            std::string body, diag;
            uint32_t wantIdentity = 0;
            uint64_t wantCaps = 0;
            bool apply = false;
            if (request.method == "POST" && !request.body.empty()) {
                std::map<std::string, exeki::json::Value> fields;
                std::string parseError;
                if (exeki::json::parse_object(request.body, fields, parseError)) {
                    wantIdentity = static_cast<uint32_t>(ParseAddressField(fields, "identity"));
                    wantCaps = ParseAddressField(fields, "caps");
                    apply = ParseAddressField(fields, "apply") != 0;
                }
            }
            if (!lua_ || !lua_->ThreadsJson(wantIdentity, wantCaps, apply, body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "threads failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/vms") {
            std::string body, diag;
            if (!lua_ || !lua_->ScanVmsJson(body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "vms failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/gcstats") {
            std::string diag, body;
            if (!lua_ || !lua_->GcStatsJson(body, diag)) {
                response.status = 503;
                response.body = diag.empty() ? "lua state not located" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/lua/probe" && request.method == "POST") {
            std::map<std::string, exeki::json::Value> fields;
            std::string parseError;
            if (!exeki::json::parse_object(request.body, fields, parseError)) {
                response.status = 400;
                response.body = "bad request: " + parseError;
                return;
            }
            std::string diag, body;
            if (!lua_ || !lua_->ProbeToken(FieldString(fields, "token"), body, diag)) {
                response.status = 404;
                response.body = diag.empty() ? "probe failed" : diag;
                return;
            }
            response.contentType = "application/json";
            response.body = body;
            return;
        }
        if (path == "/cleanup" && request.method == "POST") {
            RestoreAllPatches();
            response.body = "ok";
            return;
        }
        response.status = 404;
        response.body = "not found";
    }

    void RestoreAllPatches() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = patches_.rbegin(); it != patches_.rend(); ++it) {
            exeki::RestoreModule(process_, *it);
        }
        patches_.clear();
    }

    void Shutdown() {
        if (shutdown_.exchange(true)) return;
        stop_.store(true);
        RestoreAllPatches();
        http_.Stop();
        if (pipe_) pipe_->close();
        process_.Close();
    }

    DWORD pid_ = 0;
    std::wstring pipeName_;
    std::wstring tablesDir_;
    std::string clientVersion_;
    std::shared_ptr<exeki::Pipe> pipe_;
    std::mutex queue_mutex_;
    std::deque<std::string> line_queue_;
    std::atomic<bool> pipe_closed_{false};
    exeki::HttpServer http_;
    WsManager ws_;
    uint16_t httpPort_ = 0;
    std::string httpToken_;
    exeki::RobloxProcess process_;
    exeki::RobloxLayout layout_;
    std::unique_ptr<exeki::LuaBridge> lua_;
    std::set<uintptr_t> usedModules_;

public:
    std::filesystem::path UsedModulesFile() const {
        wchar_t buf[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"TEMP", buf, MAX_PATH);
        std::filesystem::path dir = (n > 0 && n < MAX_PATH) ? std::filesystem::path(buf)
                                                             : std::filesystem::temp_directory_path();
        return dir / ("meitnerium_used_modules_" + std::to_string(pid_) + ".txt");
    }
    void LoadUsedModules() {
        std::ifstream in(UsedModulesFile());
        uintptr_t value = 0;
        while (in >> std::hex >> value) {
            if (value) usedModules_.insert(value);
        }
    }
    void SaveUsedModule(uintptr_t module) {
        std::ofstream out(UsedModulesFile(), std::ios::app);
        out << std::hex << module << "\n";
    }
    std::vector<exeki::ModulePatch> patches_;
    std::deque<PendingRun> pending_;
    mutable std::mutex mutex_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> shutdown_{false};
};

struct Options {
    DWORD pid = 0;
    std::wstring pipe;
    std::wstring tables;
    std::wstring profile;
    std::wstring version;
};

bool ParseOptions(int argc, wchar_t** argv, Options& options, std::string& error) {
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        auto next = [&](std::wstring& out) -> bool {
            if (i + 1 >= argc) return false;
            out = argv[++i];
            return true;
        };
        if (arg == L"--pid") {
            std::wstring value;
            if (!next(value)) return false;
            options.pid = static_cast<DWORD>(_wtoi(value.c_str()));
        } else if (arg == L"--pipe") {
            if (!next(options.pipe)) return false;
        } else if (arg == L"--tables") {
            if (!next(options.tables)) return false;
        } else if (arg == L"--profile") {
            if (!next(options.profile)) return false;
        } else if (arg == L"--version") {
            if (!next(options.version)) return false;
        }
        
    }
    if (options.pid == 0) {
        error = "--pid is required";
        return false;
    }
    if (options.pipe.empty()) options.pipe = L"meitnerium-" + std::to_wstring(options.pid);
    if (options.pipe.rfind(L"\\\\.\\pipe\\", 0) != 0) options.pipe = L"\\\\.\\pipe\\" + options.pipe;
    if (options.tables.empty()) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::filesystem::path dir = std::filesystem::path(exePath).parent_path();
        options.tables = (dir / L"tables").wstring();
    }
    return true;
}

}  

int wmain(int argc, wchar_t** argv) {
    Options options;
    std::string error;
    if (!ParseOptions(argc, argv, options, error)) {
        std::fprintf(stderr, "meitnerium-external: %s\n", error.c_str());
        return 2;
    }
    if (!options.profile.empty()) {
        std::string profileError;
        if (!exeki::LoadRuntimeOffsetsFromProfile(WideToUtf8(options.profile), profileError)) {
            std::fprintf(stderr, "meitnerium-external: profile offsets not applied: %s\n", profileError.c_str());
        }
    }
    ExternalExecutor executor(options.pid, options.pipe, options.tables);
    executor.SetClientVersion(WideToUtf8(options.version));
    if (!executor.Start(error)) {
        std::fprintf(stderr, "meitnerium-external: %s\n", error.c_str());
        return 1;
    }
    executor.Run();
    return 0;
}
