# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors

# Scripting-language plugins. Each subdirectory builds one WaspScript<Name>
# shared library with wasp_add_script_plugin(). See
# Docs/Guides/AddingAScriptingLanguage.md.

add_subdirectory(Example)

add_subdirectory(Lua)
