// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Internal: minimal cross-platform shared-library loading.
#include <cstring>
#include <string>

namespace wasp {

class DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary() { Close(); }
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;
    DynamicLibrary(DynamicLibrary&& other) noexcept : m_handle(other.m_handle) { other.m_handle = nullptr; }
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept {
        if (this != &other) {
            Close();
            m_handle = other.m_handle;
            other.m_handle = nullptr;
        }
        return *this;
    }

    bool Open(const std::string& utf8Path);
    void Close();
    void* Symbol(const char* name) const;

    // Typed symbol lookup for function pointers.
    template <class Fn>
    Fn Function(const char* name) const {
        void* symbol = Symbol(name);
        Fn fn = nullptr;
        static_assert(sizeof(fn) == sizeof(symbol));
        std::memcpy(&fn, &symbol, sizeof(fn));
        return fn;
    }
    bool IsOpen() const { return m_handle != nullptr; }

    static const char* Extension(); // ".dll", ".so" or ".dylib"
    static std::string LastError();
    // UTF-8 directory (with trailing separator) of the binary that contains Wasp3D:
    // the DLL/.so/.dylib when shared, the executable when linked statically.
    static std::string ThisModuleDirectory();

private:
    void* m_handle = nullptr;
};

} // namespace wasp
