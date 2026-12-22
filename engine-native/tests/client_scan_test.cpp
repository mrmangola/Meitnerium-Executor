// Built by C-Master
#include "../payload/client_scan.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

std::wstring widen(const char* text) {
    if (!text || !*text) return std::wstring();
    const int needed = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    if (needed <= 1) return std::wstring();
    std::wstring result(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, result.data(), needed);
    return result;
}

const char* basename_of(const char* path) {
    const char* slash = std::strrchr(path, '\\');
    const char* forward = std::strrchr(path, '/');
    if (forward && (!slash || forward > slash)) slash = forward;
    return slash ? slash + 1 : path;
}

uint64_t parse_hex_after(const std::string& text, const char* marker) {
    const size_t at = text.find(marker);
    if (at == std::string::npos) return 0;
    return std::strtoull(text.c_str() + at + std::strlen(marker), nullptr, 16);
}

}  

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: exeki-client-scan-test <fake-client.dll>\n");
        return 2;
    }
    HMODULE module = LoadLibraryA(argv[1]);
    if (!module) {
        std::printf("FAIL: could not load %s (error %lu)\n", argv[1], GetLastError());
        return 1;
    }
    using Loader = const char* (*)(const char*);
    Loader loader = reinterpret_cast<Loader>(reinterpret_cast<void*>(GetProcAddress(module, "fake_client_loader")));
    if (!loader) {
        std::printf("FAIL: fake_client_loader not exported\n");
        return 1;
    }
    if (std::strcmp(loader("1"), "bytecode version mismatch") != 0 ||
        std::strcmp(loader("0"), "bytecode type version mismatch") != 0) {
        std::printf("FAIL: fake client literals are not as expected (test build folded them?)\n");
        return 1;
    }

    const std::wstring name = widen(basename_of(argv[1]));
    const std::string report = exeki_scan::resolve_client_luau_load_in(name.c_str());
    std::printf("scan: %s\n", report.c_str());

    const uint64_t expected = reinterpret_cast<uint64_t>(loader) - reinterpret_cast<uint64_t>(module);
    const uint64_t found = parse_hex_after(report, "candidate RVA 0x");
    int failures = 0;

    if (!found) {
        std::printf("FAIL: no candidate reported\n");
        ++failures;
    } else if (found != expected) {
        std::printf("FAIL: candidate RVA 0x%llX != expected 0x%llX\n", static_cast<unsigned long long>(found),
                    static_cast<unsigned long long>(expected));
        ++failures;
    }
    if (report.find("anchors=2") == std::string::npos) {
        std::printf("FAIL: candidate did not reference both anchors\n");
        ++failures;
    }

    if (!failures) std::printf("PASS: candidate matches fake_client_loader\n");
    return failures ? 1 : 0;
}
