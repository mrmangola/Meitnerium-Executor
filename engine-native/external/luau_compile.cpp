// Built by C-Master
#include "luau_compile.h"

#include <algorithm>
#include <filesystem>
#include <span>

#include "Luau/BytecodeBuilder.h"
#include "Luau/BytecodeUtils.h"
#include "Luau/Compiler.h"
#include "signer.h"

namespace exeki {
namespace {

class BytecodeEncoder : public Luau::BytecodeEncoder {
    inline void encode(uint32_t* data, size_t count) override {
        for (auto i = 0u; i < count;) {
            auto& opcode = *reinterpret_cast<uint8_t*>(data + i);
            i += Luau::getOpLength(LuauOpcode(opcode));
            opcode *= 227;
        }
    }
};

constexpr uint8_t kWrapper[8] = {0x52, 0x7a, 0x10, 0x4a, 0x5b, 0x32, 0x09, 0xe0};

}  

bool CompileAndSign(const std::string& source, const std::wstring& tablesDir,
                    std::vector<uint8_t>& payload, std::string& error,
                    int optimizationLevel) {
    BytecodeEncoder encoder;
    Luau::CompileOptions options;
    options.optimizationLevel = optimizationLevel;
    options.debugLevel = 2;
    std::string bytecode = Luau::compile(source, options, {}, &encoder);
    if (bytecode.empty() || bytecode[0] == '\0') {
        error = bytecode;
        error.erase(std::remove(error.begin(), error.end(), '\0'), error.end());
        if (error.empty()) error = "compile failed";
        return false;
    }
    try {
        Testing::Signer signer{std::filesystem::path(tablesDir)};
        auto signedBytecode = signer.Sign(std::span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(bytecode.data()), bytecode.size()));
        payload.clear();
        payload.reserve(sizeof(kWrapper) + signedBytecode.size());
        payload.insert(payload.end(), kWrapper, kWrapper + sizeof(kWrapper));
        payload.insert(payload.end(), signedBytecode.begin(), signedBytecode.end());
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

}  
