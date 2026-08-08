# TimerTool

TimerTool is a Windows x64 alarm, timer, and stopwatch tray application built
with C++20 and FLTK. See [timertool-prompt.md](timertool-prompt.md) for the full
implementation specification.

## Prerequisites

- Windows 10 22H2 or Windows 11
- Visual Studio 2022 with Desktop development with C++
- CMake 3.25 or newer
- Git
- vcpkg with `VCPKG_ROOT` set to its installation directory

FLTK 1.4.5 is fetched from GitHub during configuration. SQLite, Catch2, and
miniaudio are installed through the vcpkg manifest.

## Configure, Build, and Test

The presets always use the repository's `build` directory and the static x64
vcpkg triplet.

```powershell
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release
```

The Release executable is written to `build\Release\TimerTool.exe`.
