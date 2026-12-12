// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "FileSystem.h"

#include <wasp/wasp_platform.h>

#include <cstdio>

#if defined(WASP_PLATFORM_WINDOWS)
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace wasp {
namespace {

#if defined(WASP_PLATFORM_WINDOWS)
std::wstring Widen(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), int(utf8.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring wide(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), int(utf8.size()), wide.data(), n);
    return wide;
}

FILE* Open(const std::string& path, const wchar_t* mode) {
    const std::wstring wide = Widen(path);
    if (wide.empty()) return nullptr;
    FILE* file = nullptr;
    return _wfopen_s(&file, wide.c_str(), mode) == 0 ? file : nullptr;
}

bool Replace(const std::string& from, const std::string& to) {
    const std::wstring wfrom = Widen(from), wto = Widen(to);
    return !wfrom.empty() && !wto.empty() && MoveFileExW(wfrom.c_str(), wto.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

void Remove(const std::string& path) {
    const std::wstring wide = Widen(path);
    if (!wide.empty()) DeleteFileW(wide.c_str());
}
#    define WASP_FILE_MODE(m) L##m
#else
FILE* Open(const std::string& path, const char* mode) { return std::fopen(path.c_str(), mode); }
bool Replace(const std::string& from, const std::string& to) { return std::rename(from.c_str(), to.c_str()) == 0; }
void Remove(const std::string& path) { std::remove(path.c_str()); }
#    define WASP_FILE_MODE(m) m
#endif

} // namespace

Result ReadFile(const char* utf8Path, std::string& out) {
    if (!utf8Path || !*utf8Path) return {ErrorCode::InvalidArgument, "file path is empty"};
    FILE* file = Open(utf8Path, WASP_FILE_MODE("rb"));
    if (!file) return {ErrorCode::NotFound, "cannot open file for reading"};
    out.clear();
    char buffer[64 * 1024];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0) out.append(buffer, n);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    return failed ? Result{ErrorCode::Internal, "error while reading file"} : Result::Ok();
}

Result WriteFileAtomic(const char* utf8Path, std::string_view contents) {
    if (!utf8Path || !*utf8Path) return {ErrorCode::InvalidArgument, "file path is empty"};
    const std::string path = utf8Path;
    const std::string temp = path + ".tmp";
    FILE* file = Open(temp, WASP_FILE_MODE("wb"));
    if (!file) return {ErrorCode::NotFound, "cannot open file for writing (does the folder exist?)"};
    const bool written = std::fwrite(contents.data(), 1, contents.size(), file) == contents.size();
    const bool closed = std::fclose(file) == 0;
    if (!written || !closed) {
        Remove(temp);
        return {ErrorCode::Internal, "error while writing file"};
    }
    if (!Replace(temp, path)) {
        Remove(temp);
        return {ErrorCode::Internal, "cannot replace the target file"};
    }
    return Result::Ok();
}

} // namespace wasp
