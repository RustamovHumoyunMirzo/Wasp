// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "Environment.h"

#include <cstdlib>

namespace wasp {

bool SetEnvironmentIfUnset(const char* name, const std::string& value) {
    if (!name || !*name) return false;
#if defined(_WIN32)
    // _putenv_s updates the CRT's copy and the process environment, which is
    // what loaders (e.g. the Vulkan loader) read.
    std::size_t length = 0;
    if (::getenv_s(&length, nullptr, 0, name) == 0 && length > 0) return true;
    return ::_putenv_s(name, value.c_str()) == 0;
#else
    return ::setenv(name, value.c_str(), 0 /* do not overwrite */) == 0;
#endif
}

std::string GetEnvironment(const char* name) {
    if (!name || !*name) return {};
#if defined(_WIN32)
    std::size_t length = 0;
    if (::getenv_s(&length, nullptr, 0, name) != 0 || length == 0) return {};
    std::string value(length, '\0');
    if (::getenv_s(&length, value.data(), value.size(), name) != 0) return {};
    value.resize(length > 0 ? length - 1 : 0); // length includes the terminator
    return value;
#else
    const char* value = ::getenv(name);
    return value ? std::string(value) : std::string();
#endif
}

} // namespace wasp
