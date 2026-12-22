// Built by C-Master
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace exeki {




bool CompileAndSign(const std::string& source, const std::wstring& tablesDir,
                    std::vector<uint8_t>& payload, std::string& error,
                    int optimizationLevel = 1);

}  
