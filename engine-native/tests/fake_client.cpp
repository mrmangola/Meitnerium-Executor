// Built by C-Master
extern "C" __declspec(dllexport) const char* fake_client_loader(const char* mode) {
    if (mode && mode[0] == '1') return "bytecode version mismatch";
    return "bytecode type version mismatch";
}
