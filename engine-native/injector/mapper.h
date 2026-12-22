// Built by C-Master
#pragma once

#include <Windows.h>

#include <string>
#include <vector>

#include "exeki_launch.h"
#include "pe.h"
#include "process.h"

namespace exeki {

struct InjectOptions {
    std::wstring payload_path;
    std::wstring pipe_name;
    LaunchArgs args;
    bool suspend_all = false;
    bool erase_headers = true;
};




bool inject(HANDLE process, const std::vector<RemoteModule>& modules, const InjectOptions& options, std::string& error);

}  
