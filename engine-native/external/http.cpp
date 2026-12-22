// Built by C-Master
#include "http.h"

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

namespace exeki {
namespace {

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

std::string Trim(std::string value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(value.begin());
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\r')) value.pop_back();
    return value;
}

bool SendAll(SOCKET socket, const char* data, size_t size) {
    size_t sent = 0;
    while (sent < size) {
        int result = send(socket, data + sent, static_cast<int>(size - sent), 0);
        if (result <= 0) return false;
        sent += static_cast<size_t>(result);
    }
    return true;
}

std::string ReasonPhrase(int status) {
    switch (status) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 500: return "Internal Server Error";
        default: return "OK";
    }
}

}  

HttpServer::~HttpServer() { Stop(); }

void HttpServer::SetHandler(Handler handler) { handler_ = std::move(handler); }

bool HttpServer::Start(uint16_t preferredPort, uint16_t& actualPort, std::string& error) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        error = "WSAStartup failed.";
        return false;
    }
    SOCKET listener = INVALID_SOCKET;
    uint16_t port = preferredPort;
    for (int attempt = 0; attempt < 20; ++attempt, ++port) {
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) continue;
        BOOL exclusive = TRUE;
        setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
                   sizeof(exclusive));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
        if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 &&
            listen(listener, SOMAXCONN) == 0) {
            break;
        }
        closesocket(listener);
        listener = INVALID_SOCKET;
    }
    if (listener == INVALID_SOCKET) {
        error = "Could not bind a local HTTP port.";
        WSACleanup();
        return false;
    }
    listenSocket_ = static_cast<uintptr_t>(listener);
    port_ = port;
    actualPort = port;
    running_.store(true);
    acceptThread_ = std::thread(&HttpServer::AcceptLoop, this);
    return true;
}

void HttpServer::Stop() {
    running_.store(false);
    if (listenSocket_ != static_cast<uintptr_t>(~0ULL)) {
        closesocket(static_cast<SOCKET>(listenSocket_));
        listenSocket_ = static_cast<uintptr_t>(~0ULL);
    }
    if (acceptThread_.joinable()) acceptThread_.join();
    WSACleanup();
}

void HttpServer::AcceptLoop() {
    SOCKET listener = static_cast<SOCKET>(listenSocket_);
    while (running_.load()) {
        sockaddr_in client{};
        int clientSize = sizeof(client);
        SOCKET socket = accept(listener, reinterpret_cast<sockaddr*>(&client), &clientSize);
        if (socket == INVALID_SOCKET) {
            if (!running_.load()) break;
            Sleep(10);
            continue;
        }
        std::thread([this, socket]() {
            HandleConnection(static_cast<uintptr_t>(socket));
        }).detach();
    }
}

void HttpServer::HandleConnection(uintptr_t socketValue) {
    SOCKET socket = static_cast<SOCKET>(socketValue);
    std::string buffer;
    char chunk[4096];
    size_t headerEnd = std::string::npos;
    while (buffer.size() < 64 * 1024) {
        int received = recv(socket, chunk, sizeof(chunk), 0);
        if (received <= 0) break;
        buffer.append(chunk, static_cast<size_t>(received));
        headerEnd = buffer.find("\r\n\r\n");
        if (headerEnd != std::string::npos) break;
    }
    if (headerEnd == std::string::npos) {
        closesocket(socket);
        return;
    }

    std::string headerBlock = buffer.substr(0, headerEnd);
    std::string body = buffer.substr(headerEnd + 4);
    size_t lineEnd = headerBlock.find("\r\n");
    std::string requestLine = headerBlock.substr(0, lineEnd == std::string::npos ? headerBlock.size() : lineEnd);
    size_t firstSpace = requestLine.find(' ');
    size_t secondSpace = firstSpace == std::string::npos ? std::string::npos : requestLine.find(' ', firstSpace + 1);
    HttpRequest request;
    if (firstSpace != std::string::npos && secondSpace != std::string::npos) {
        request.method = requestLine.substr(0, firstSpace);
        request.path = requestLine.substr(firstSpace + 1, secondSpace - firstSpace - 1);
    }
    size_t query = request.path.find('?');
    if (query != std::string::npos) request.path.erase(query);

    size_t contentLength = 0;
    bool expectContinue = false;
    size_t pos = lineEnd == std::string::npos ? headerBlock.size() : lineEnd + 2;
    while (pos < headerBlock.size()) {
        size_t next = headerBlock.find("\r\n", pos);
        std::string line = headerBlock.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string key = Lower(Trim(line.substr(0, colon)));
            std::string value = Trim(line.substr(colon + 1));
            request.headers[key] = value;
            if (key == "content-length") {
                try {
                    contentLength = static_cast<size_t>(std::stoull(value));
                } catch (...) {
                    contentLength = 0;
                }
            } else if (key == "expect" && Lower(value).find("100-continue") != std::string::npos) {
                expectContinue = true;
            }
        }
        if (next == std::string::npos) break;
        pos = next + 2;
    }
    if (expectContinue) {
        const char* cont = "HTTP/1.1 100 Continue\r\n\r\n";
        SendAll(socket, cont, std::strlen(cont));
    }
    if (contentLength > 64 * 1024 * 1024) contentLength = 64 * 1024 * 1024;
    while (body.size() < contentLength) {
        int received = recv(socket, chunk, sizeof(chunk), 0);
        if (received <= 0) break;
        body.append(chunk, static_cast<size_t>(received));
    }
    if (body.size() > contentLength) body.resize(contentLength);
    request.body = std::move(body);

    HttpResponse response;
    if (handler_) {
        handler_(request, response);
    } else {
        response.status = 404;
        response.body = "not found";
    }

    std::string header;
    header += "HTTP/1.1 " + std::to_string(response.status) + " " + ReasonPhrase(response.status) + "\r\n";
    header += "Content-Type: " + response.contentType + "\r\n";
    header += "Content-Length: " + std::to_string(response.body.size()) + "\r\n";
    header += "Connection: close\r\n\r\n";
    SendAll(socket, header.data(), header.size());
    if (!response.body.empty()) SendAll(socket, response.body.data(), response.body.size());
    shutdown(socket, SD_SEND);
    closesocket(socket);
}

}  
