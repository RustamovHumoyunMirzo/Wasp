# CLAUDE.md

@AGENTS.md

## Claude-specific notes

- The shell is Windows (PowerShell / Git Bash). Use the CMake presets above. When
  running binaries, start them from `Build/<preset>/bin` so plugins and runtime DLLs
  are found.
- When a task touches the C ABI, read `Engine/Include/wasp/wasp.h` in full first.
  Its header comment defines the conventions.
- Before finishing, run the full build and `ctest`, and say what you verified.
