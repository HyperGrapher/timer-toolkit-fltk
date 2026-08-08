# FLTK System Tray App Template

A Windows C++17 starter for a native FLTK system-tray application.

Included:

- Embedded multi-resolution application and tray icon
- Tray menu with Open and Exit actions
- SQLite database stored in `%LOCALAPPDATA%\SystemTrayAppTemplate\app.db`
- Settings database summary and reset-data action
- Per-user `Auto start on boot` setting via `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`
- High-DPI tray icon loading with a compatibility fallback

## Build

```powershell
cmake -S . -B build
cmake --build build --config Release
```

The executable is written to `build\Release\SystemTrayAppTemplate.exe`.

## Adapt it

Rename `SystemTrayAppTemplate`, `kApplicationName`, and `kApplicationId` first. Add your own tables and app behavior to `Database`, then replace the dashboard's placeholder content with your feature UI.
