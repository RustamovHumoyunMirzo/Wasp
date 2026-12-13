// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "DynamicLibrary.h"

#if defined(_WIN32)
#    include <windows.h>
#else
#    include <dlfcn.h>
#endif

#include <cstring>
#include <filesystem>
#include <iterator>

namespace wasp {

namespace {
// Any symbol inside this module, used to find the module's own path.
void ModuleAnchor() {}

std::string DirectoryOf(const std::filesystem::path& file) {
    const std::u8string dir = file.parent_path().u8string();
    std::string out(dir.begin(), dir.end());
    if (!out.empty() && out.back() != '/' && out.back() != '\\') out += '/';
    return out;
}
} // namespace

#if defined(_WIN32)

std::string DynamicLibrary::ThisModuleDirectory() {
    HMODULE module = nullptr;
    void (*anchor)() = &ModuleAnchor;
    LPCWSTR address = nullptr;
    std::memcpy(&address, &anchor, sizeof(address));
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, address,
                              &module))
        return {};
    wchar_t buffer[MAX_PATH * 4];
    const DWORD length = ::GetModuleFileNameW(module, buffer, DWORD(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer)) return {};
    return DirectoryOf(std::filesystem::path(std::wstring(buffer, length)));
}

bool DynamicLibrary::Open(const std::string& utf8Path) {
    Close();
    const std::filesystem::path path(reinterpret_cast<const char8_t*>(utf8Path.c_str()));
    m_handle = reinterpret_cast<void*>(::LoadLibraryW(path.wstring().c_str()));
    return m_handle != nullptr;
}

void DynamicLibrary::Close() {
    if (m_handle) ::FreeLibrary(reinterpret_cast<HMODULE>(m_handle));
    m_handle = nullptr;
}

void* DynamicLibrary::Symbol(const char* name) const {
    if (!m_handle) return nullptr;
    const FARPROC proc = ::GetProcAddress(reinterpret_cast<HMODULE>(m_handle), name);
    void* symbol = nullptr;
    static_assert(sizeof(symbol) == sizeof(proc));
    std::memcpy(&symbol, &proc, sizeof(symbol)); // function -> object pointer without UB warnings
    return symbol;
}

const char* DynamicLibrary::Extension() { return ".dll"; }

std::string DynamicLibrary::LastError() { return "Win32 error " + std::to_string(::GetLastError()); }

#else

bool DynamicLibrary::Open(const std::string& utf8Path) {
    Close();
    // Plugins and game modules are files: a bare file name means the current
    // directory (dlopen would search the system library path instead; Windows'
    // LoadLibrary finds it next to the program or in the current directory).
    const std::string path = utf8Path.find('/') == std::string::npos ? "./" + utf8Path : utf8Path;
    m_handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    return m_handle != nullptr;
}

void DynamicLibrary::Close() {
    if (m_handle) ::dlclose(m_handle);
    m_handle = nullptr;
}

void* DynamicLibrary::Symbol(const char* name) const { return m_handle ? ::dlsym(m_handle, name) : nullptr; }

std::string DynamicLibrary::ThisModuleDirectory() {
    Dl_info info{};
    void (*anchor)() = &ModuleAnchor;
    void* address = nullptr;
    std::memcpy(&address, &anchor, sizeof(address));
    if (::dladdr(address, &info) == 0 || !info.dli_fname) return {};
    return DirectoryOf(std::filesystem::path(reinterpret_cast<const char8_t*>(info.dli_fname)));
}

const char* DynamicLibrary::Extension() {
#    if defined(__APPLE__)
    return ".dylib";
#    else
    return ".so";
#    endif
}

std::string DynamicLibrary::LastError() {
    const char* error = ::dlerror();
    return error ? error : "unknown error";
}

#endif

} // namespace wasp
