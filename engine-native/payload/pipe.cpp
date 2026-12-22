// Built by C-Master
#include "pipe.h"

#include <cstring>
#include <vector>

namespace exeki {
namespace {

std::string win32_message(const char* prefix) {
    return std::string(prefix) + " failed with error " + std::to_string(GetLastError()) + ".";
}

}  

bool Pipe::create(const std::wstring& name, std::string& error) {
    close();
    
    
    
    handle_ = CreateNamedPipeW(
        name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1,
        1024 * 1024,
        1024 * 1024,
        0,
        nullptr);
    if (handle_ == INVALID_HANDLE_VALUE) {
        error = win32_message("CreateNamedPipeW");
        return false;
    }
    buffer_.clear();
    return true;
}

bool Pipe::connect(std::string& error) {
    if (handle_ == INVALID_HANDLE_VALUE) {
        error = "Pipe is not open.";
        return false;
    }
    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!overlapped.hEvent) {
        error = win32_message("CreateEventW(connect)");
        return false;
    }
    if (ConnectNamedPipe(handle_, &overlapped)) {
        CloseHandle(overlapped.hEvent);
        return true;
    }
    const DWORD code = GetLastError();
    if (code == ERROR_PIPE_CONNECTED) {
        CloseHandle(overlapped.hEvent);
        return true;
    }
    if (code != ERROR_IO_PENDING) {
        CloseHandle(overlapped.hEvent);
        error = win32_message("ConnectNamedPipe");
        return false;
    }
    
    
    WaitForSingleObject(overlapped.hEvent, INFINITE);
    CloseHandle(overlapped.hEvent);
    return true;
}


bool Pipe::try_connect(bool& connected, std::string& error) {
    connected = false;
    if (handle_ == INVALID_HANDLE_VALUE) {
        error = "Pipe is not open.";
        return false;
    }
    if (!connect_pending_) {
        connect_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!connect_event_) {
            error = win32_message("CreateEventW(connect)");
            return false;
        }
        std::memset(&connect_ov_, 0, sizeof(connect_ov_));
        connect_ov_.hEvent = connect_event_;
        const BOOL ok = ConnectNamedPipe(handle_, &connect_ov_);
        const DWORD code = ok ? ERROR_SUCCESS : GetLastError();
        if (ok || code == ERROR_PIPE_CONNECTED) {
            CloseHandle(connect_event_);
            connect_event_ = nullptr;
            connected = true;
            return true;
        }
        if (code != ERROR_IO_PENDING) {
            CloseHandle(connect_event_);
            connect_event_ = nullptr;
            error = win32_message("ConnectNamedPipe");
            return false;
        }
        connect_pending_ = true;
        return true;
    }
    if (WaitForSingleObject(connect_event_, 0) != WAIT_OBJECT_0) return true;
    DWORD ignored = 0;
    const BOOL ok = GetOverlappedResult(handle_, &connect_ov_, &ignored, FALSE);
    CloseHandle(connect_event_);
    connect_event_ = nullptr;
    connect_pending_ = false;
    if (!ok) {
        error = win32_message("ConnectNamedPipe(result)");
        return false;
    }
    connected = true;
    return true;
}

int Pipe::poll_line(std::string& line, size_t limit, std::string& error) {
    for (;;) {
        const size_t newline = buffer_.find('\n');
        if (newline != std::string::npos) {
            line.assign(buffer_.data(), newline);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            buffer_.erase(0, newline + 1);
            return 1;
        }
        if (buffer_.size() > limit) {
            error = "Pipe frame exceeded the configured limit.";
            return -1;
        }
        DWORD available = 0;
        if (!PeekNamedPipe(handle_, nullptr, 0, nullptr, &available, nullptr)) {
            const DWORD code = GetLastError();
            if (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED ||
                code == ERROR_PIPE_LISTENING || code == ERROR_OPERATION_ABORTED) {
                error.clear();
            } else {
                error = win32_message("PeekNamedPipe");
            }
            return -1;
        }
        if (available == 0) return 0;
        char chunk[4096];
        DWORD read = 0;
        OVERLAPPED ov{};
        HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ev) {
            error = win32_message("CreateEventW(read)");
            return -1;
        }
        ov.hEvent = ev;
        BOOL ok = ReadFile(handle_, chunk, sizeof(chunk), &read, &ov);
        DWORD code = ok ? ERROR_SUCCESS : GetLastError();
        if (!ok && code == ERROR_IO_PENDING) {
            if (WaitForSingleObject(ev, 300) != WAIT_OBJECT_0) {
                CancelIoEx(handle_, &ov);
                CloseHandle(ev);
                return 0;
            }
            ok = GetOverlappedResult(handle_, &ov, &read, FALSE);
            code = ok ? ERROR_SUCCESS : GetLastError();
        }
        CloseHandle(ev);
        if (!ok) {
            error = "Client disconnected.";
            error.clear();
            return -1;
        }
        if (read == 0) {
            error.clear();
            return -1;
        }
        buffer_.append(chunk, read);
    }
}

void Pipe::disconnect() {
    if (connect_event_) {
        if (handle_ != INVALID_HANDLE_VALUE) CancelIoEx(handle_, &connect_ov_);
        CloseHandle(connect_event_);
        connect_event_ = nullptr;
    }
    connect_pending_ = false;
    if (handle_ != INVALID_HANDLE_VALUE) DisconnectNamedPipe(handle_);
    buffer_.clear();
}

void Pipe::close() {
    if (handle_ != INVALID_HANDLE_VALUE) {
        DisconnectNamedPipe(handle_);
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
    buffer_.clear();
}

bool Pipe::fill(std::string& error) {
    char chunk[4096];
    DWORD read = 0;
    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!overlapped.hEvent) {
        error = win32_message("CreateEventW(read)");
        return false;
    }
    BOOL ok = ReadFile(handle_, chunk, sizeof(chunk), &read, &overlapped);
    DWORD code = ok ? ERROR_SUCCESS : GetLastError();
    if (!ok && code == ERROR_IO_PENDING) {
        WaitForSingleObject(overlapped.hEvent, INFINITE);
        ok = GetOverlappedResult(handle_, &overlapped, &read, FALSE);
        code = ok ? ERROR_SUCCESS : GetLastError();
    }
    CloseHandle(overlapped.hEvent);
    if (!ok) {
        if (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED) return false;
        error = win32_message("ReadFile(pipe)");
        return false;
    }
    if (read == 0) return false;
    buffer_.append(chunk, read);
    return true;
}

int Pipe::read_line(std::string& line, size_t limit, std::string& error) {
    for (;;) {
        const size_t newline = buffer_.find('\n');
        if (newline != std::string::npos) {
            line.assign(buffer_.data(), newline);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            buffer_.erase(0, newline + 1);
            return 1;
        }
        if (buffer_.size() > limit) {
            error = "Pipe frame exceeded the configured limit.";
            return -1;
        }
        if (!fill(error)) {
            if (!error.empty()) return -1;
            return 0;
        }
    }
}

bool Pipe::write_line(const std::string& line, std::string& error) {
    std::lock_guard<std::mutex> lock(write_mutex_);
    std::string frame = line;
    frame.push_back('\n');
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!event) {
        error = win32_message("CreateEventW(write)");
        return false;
    }
    size_t written = 0;
    bool success = true;
    while (written < frame.size()) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = event;
        DWORD chunk = 0;
        BOOL ok = WriteFile(handle_, frame.data() + written,
                            static_cast<DWORD>(frame.size() - written), &chunk, &overlapped);
        DWORD code = ok ? ERROR_SUCCESS : GetLastError();
        if (!ok && code == ERROR_IO_PENDING) {
            
            
            
            
            if (WaitForSingleObject(event, 5000) != WAIT_OBJECT_0) {
                CancelIoEx(handle_, &overlapped);
                WaitForSingleObject(event, 250);
                error = "Pipe write timed out.";
                success = false;
                break;
            }
            ok = GetOverlappedResult(handle_, &overlapped, &chunk, FALSE);
            code = ok ? ERROR_SUCCESS : GetLastError();
        }
        if (!ok) {
            if (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED) {
                error = "Client disconnected.";
            } else {
                error = win32_message("WriteFile(pipe)");
            }
            success = false;
            break;
        }
        if (chunk == 0) {
            error = "Pipe write returned zero bytes.";
            success = false;
            break;
        }
        written += chunk;
        ResetEvent(event);
    }
    CloseHandle(event);
    return success;
}

}  
