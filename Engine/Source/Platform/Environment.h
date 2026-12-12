// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <string>

namespace wasp {

// Process environment variables, UTF-8.
// Sets name=value unless the variable already exists (the user's setting wins).
// Returns true if the variable is set afterwards.
bool SetEnvironmentIfUnset(const char* name, const std::string& value);

// Value of the variable, or an empty string if it is not set.
std::string GetEnvironment(const char* name);

} // namespace wasp
