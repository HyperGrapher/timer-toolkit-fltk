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

## Behavior

- A normal launch opens the frameless TimerTool window; `--autostart` launches
  directly to the tray.
- Closing the main window or moving focus to another application hides it while
  alarms and timers continue running.
- A second launch activates the existing instance.
- Timer, alarm, completion, and command-processing state is stored in
  `%LOCALAPPDATA%\TimerTool\scheduling.db`.
- Volume and default-sound settings are stored separately in
  `%LOCALAPPDATA%\TimerTool\settings.db`.
- Reset removes scheduling data without changing settings or the Windows startup
  entry.

## Supported Completion Actions

- Sounds: referenced WAV and MP3 files, played through miniaudio
- Commands: `.exe`, `.bat`, `.cmd`, and `.ps1` targets with separate arguments
  and working-directory fields

The default sound is resolved from `%WINDIR%\Media\Alarm01.wav`, falling back to
`Windows Notify Calendar.wav` and then silent notification.

## Manual Smoke Checks

After a Release build, verify the following on Windows:

1. Launch normally and confirm the 460 x 620 frameless window appears centered.
2. Hide it, then reopen it from the tray icon.
3. Launch a second copy and confirm the existing window appears.
4. Create, pause, resume, restart, and complete a timer.
5. Create next-occurrence, specific-date, and weekday alarms.
6. Preview WAV and MP3 files and verify Silence and Dismiss behavior.
7. Suspend and resume Windows with a short timer active.
8. Verify scaling and placement on each monitor and configured DPI level.
