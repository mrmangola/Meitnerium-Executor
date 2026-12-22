// Built by C-Master
#pragma once

#include <Windows.h>

#include <mutex>
#include <string>

namespace exeki {

class Pipe {
public:
    Pipe() = default;
    ~Pipe() { close(); }

    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;

    bool create(const std::wstring& name, std::string& error);
    bool connect(std::string& error);
    
    bool try_connect(bool& connected, std::string& error);
    void disconnect();
    void close();

    
    int read_line(std::string& line, size_t limit, std::string& error);
    
    int poll_line(std::string& line, size_t limit, std::string& error);
    bool write_line(const std::string& line, std::string& error);

private:
    bool fill(std::string& error);

    HANDLE handle_ = INVALID_HANDLE_VALUE;
    HANDLE connect_event_ = nullptr;
    OVERLAPPED connect_ov_{};
    bool connect_pending_ = false;
    std::string buffer_;
    std::mutex write_mutex_;
};

}  
