// Built by C-Master
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <atomic>

namespace exeki {

struct HttpRequest {
    std::string method;
    std::string path;
    std::string body;
    std::map<std::string, std::string> headers;
};

struct HttpResponse {
    int status = 200;
    std::string contentType = "text/plain";
    std::string body;
};

class HttpServer {
  public:
    using Handler = std::function<void(const HttpRequest&, HttpResponse&)>;

    HttpServer() = default;
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    bool Start(uint16_t preferredPort, uint16_t& actualPort, std::string& error);
    void Stop();
    void SetHandler(Handler handler);
    uint16_t port() const { return port_; }

  private:
    void AcceptLoop();
    void HandleConnection(uintptr_t socket);

    Handler handler_;
    uintptr_t listenSocket_ = static_cast<uintptr_t>(~0ULL);
    uint16_t port_ = 0;
    std::atomic<bool> running_{false};
    std::thread acceptThread_;
};

}  
