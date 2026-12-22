#pragma once
#include <string>
#include <vector>
#include <Windows.h>
#include <algorithm>
#include "process/scanner.h"

namespace rblx {
    static std::string ReadRobloxString(HANDLE h, uintptr_t addr) {
        if (addr < 0x10000 || addr > 0x7FFFFFFFFFFF) return "";
        struct { union { char buf[16]; char* ptr; }; size_t length; size_t capacity; } s;
        if (!ProcessScanner::ReadMemory(h, addr, &s, sizeof(s))) return "";
        if (s.length == 0 || s.length > 200) return "";
        if (s.length < 16) {
            for (size_t i = 0; i < s.length; i++) if (s.buf[i] < 0x20 || s.buf[i] > 0x7E) return "";
            return std::string(s.buf, s.length);
        }
        uintptr_t dataAddr = reinterpret_cast<uintptr_t>(s.ptr);
        if (dataAddr < 0x10000 || dataAddr > 0x7FFFFFFFFFFF) return "";
        std::vector<char> buffer(s.length + 1, 0);
        if (ProcessScanner::ReadMemory(h, dataAddr, buffer.data(), s.length)) {
            for (size_t i = 0; i < s.length; i++) if (buffer[i] < 0x20 || buffer[i] > 0x7E) return "";
            return std::string(buffer.data(), s.length);
        }
        return "";
    }

    static std::string ReadInstanceName(HANDLE h, uintptr_t inst) {
        // Try all common variants of Instance::Name natively
        for (size_t off : {(size_t)offsets::Instance::Name, (size_t)0xB0, (size_t)0x60, (size_t)0x50, (size_t)0x48, (size_t)0x40}) {
            // First treat offset as an inline std::string object
            std::string inlineStr = ReadRobloxString(h, inst + off);
            if (!inlineStr.empty()) return inlineStr;

            // Then try treating it as a pointer to a std::string object
            uintptr_t ptr = ProcessScanner::Read<uintptr_t>(h, inst + off);
            std::string ptrStr = ReadRobloxString(h, ptr);
            if (!ptrStr.empty()) return ptrStr;
        }

        return "";
    }

    static std::string ReadClassName(HANDLE h, uintptr_t inst) {
        uintptr_t cd = ProcessScanner::Read<uintptr_t>(h, inst + 0x18);
        if (cd < 0x10000 || cd > 0x7FFFFFFFFFFF) return "";
        uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(h, cd + 0x8);
        return ReadRobloxString(h, namePtr);
    }

    static bool IsValidInstance(HANDLE h, uintptr_t ptr) {
        if (ptr < 0x10000 || ptr > 0x7FFFFFFFFFFF) return false;
        uintptr_t cd = ProcessScanner::Read<uintptr_t>(h, ptr + 0x18);
        return (cd >= 0x10000 && cd <= 0x7FFFFFFFFFFF);
    }

    static std::vector<uintptr_t> GetChildren(HANDLE h, uintptr_t instance) {
        std::vector<uintptr_t> children;
        if (!instance) return children;

        uintptr_t ptr1 = ProcessScanner::Read<uintptr_t>(h, instance + offsets::Instance::Children);
        if (ptr1 < 0x10000 || ptr1 > 0x7FFFFFFFFFFF) return children;

        // Try single deref
        uintptr_t start1 = ProcessScanner::Read<uintptr_t>(h, ptr1);
        uintptr_t end1 = ProcessScanner::Read<uintptr_t>(h, ptr1 + offsets::Instance::ChildrenEnd);
        
        // Try double deref
        uintptr_t ptr2 = ProcessScanner::Read<uintptr_t>(h, ptr1);
        uintptr_t start2 = 0, end2 = 0;
        if (ptr2 >= 0x10000 && ptr2 <= 0x7FFFFFFFFFFF) {
            start2 = ProcessScanner::Read<uintptr_t>(h, ptr2);
            end2 = ProcessScanner::Read<uintptr_t>(h, ptr2 + offsets::Instance::ChildrenEnd);
        }

        std::string instName = rblx::ReadInstanceName(h, instance);
        bool shouldLog = (instName == "Game" || instName == "App" || instName == "CoreGui");

        if (shouldLog) {
            std::cout << "[GetChildren] Scanning '" << instName << "' (0x" << std::hex << instance << ")" << std::endl;
            std::cout << "  -> ptr1 (0x70): 0x" << ptr1 << std::endl;
            std::cout << "  -> SINGLE DEREF: start=0x" << start1 << ", end=0x" << end1 << " (diff: 0x" << (end1 - start1) << ")" << std::endl;
            std::cout << "  -> ptr2 (Read(ptr1)): 0x" << ptr2 << std::endl;
            std::cout << "  -> DOUBLE DEREF: start=0x" << start2 << ", end=0x" << end2 << " (diff: 0x" << (end2 - start2) << ")" << std::endl;
        }

        // Detect correct configuration:
        uintptr_t startNode = 0;
        uintptr_t endNode = 0;

        // Validation heuristic: endNode >= startNode, diff < 0x100000, and is multiple of 8
        if (end1 >= start1 && (end1 - start1) < 0x100000 && (end1 - start1) % 8 == 0) {
            startNode = start1;
            endNode = end1;
            if (shouldLog) std::cout << "  => Selected SINGLE DEREF." << std::endl;
        } else if (end2 >= start2 && (end2 - start2) < 0x100000 && (end2 - start2) % 8 == 0) {
            startNode = start2;
            endNode = end2;
            if (shouldLog) std::cout << "  => Selected DOUBLE DEREF." << std::endl;
        } else {
            if (shouldLog) std::cout << "  => FAILED: No valid children array bounds found." << std::dec << std::endl;
            return children;
        }

        size_t byteRange = endNode - startNode;
        if (byteRange == 0) {
            if (shouldLog) std::cout << "  => Returning 0 children." << std::endl;
            return children;
        }

        size_t nodeCount16 = byteRange / 16;
        size_t nodeCount8 = byteRange / 8;
        
        int validCount16 = 0;
        int validCount8 = 0;

        for (size_t i = 0; i < std::min(nodeCount16, (size_t)4); i++) {
            uintptr_t childObj = ProcessScanner::Read<uintptr_t>(h, startNode + i * 16);
            if (IsValidInstance(h, childObj)) validCount16++;
        }

        for (size_t i = 0; i < std::min(nodeCount8, (size_t)4); i++) {
            uintptr_t childObj = ProcessScanner::Read<uintptr_t>(h, startNode + i * 8);
            if (IsValidInstance(h, childObj)) validCount8++;
        }

        if (shouldLog) {
            std::cout << "  => Validation score: 16-byte = " << validCount16 << ", 8-byte = " << validCount8 << std::endl;
        }

        size_t elemSize = 16;
        size_t nodeCount = nodeCount16;
        
        if (validCount8 > validCount16) {
            elemSize = 8;
            nodeCount = nodeCount8;
            if (shouldLog) std::cout << "  => Selected 8-byte elements." << std::endl;
        } else {
            if (shouldLog) std::cout << "  => Selected 16-byte elements." << std::endl;
        }

        for (size_t i = 0; i < nodeCount; i++) {
            uintptr_t childPtr = ProcessScanner::Read<uintptr_t>(h, startNode + i * elemSize);
            if (childPtr && IsValidInstance(h, childPtr)) {
                children.push_back(childPtr);
            }
        }
        
        if (shouldLog) {
            std::cout << "  => Returning " << std::dec << children.size() << " children." << std::endl;
        }
        return children;
    }

    static uintptr_t FindChildByName(HANDLE h, uintptr_t parent, const std::string& name) {
        for (auto child : GetChildren(h, parent))
            if (ReadInstanceName(h, child) == name) return child;
        return 0;
    }

    static uintptr_t FindChildByClassName(HANDLE h, uintptr_t parent, const std::string& cls) {
        for (auto child : GetChildren(h, parent))
            if (ReadClassName(h, child) == cls) return child;
        return 0;
    }

    static std::vector<std::string> GetFullInstancePath(HANDLE h, uintptr_t inst) {
        std::vector<std::string> path;
        path.push_back(ReadInstanceName(h, inst));
        uintptr_t current = inst;
        for (int i = 0; i < 20; i++) {
            uintptr_t parent = ProcessScanner::Read<uintptr_t>(h, current + 0x68);
            if (!parent || !IsValidInstance(h, parent)) break;

            // Stop if parent is the DataModel (its parent is null)
            uintptr_t parentOfParent = ProcessScanner::Read<uintptr_t>(h, parent + 0x68);
            if (!parentOfParent) break;

            std::string name = ReadInstanceName(h, parent);
            if (name == "Game" || name == "game" || name.empty()) break;
            
            path.insert(path.begin(), name);
            current = parent;
        }
        path.insert(path.begin(), "game");
        return path;
    }
}
