# TimerTool — Alarm / Timer / Stopwatch App (C++, FLTK)

## App Behavior
- Tray app: no window frame, no title bar, no app bar.
- Click tray icon → window appears centered on screen.
- Window loses focus → hides back to tray.

## Navigation
- Bottom tab bar (Android-style) with 4 tabs: **Timer**, **Alarm**, **Stopwatch**, **Settings**.

## Alarms & Timers

### Creation
- Hour / Minute / Second fields, each independently adjustable.
- Custom name per alarm/timer.
- Sound picker per alarm/timer, with a test/preview button.
- Optional: run a script or .exe on completion.

### Management
- Multiple alarms/timers, each shown as a card in a list.
- Card actions: Edit, Delete, and (timers only) Restart.

## Completion Notification
- Frameless, always-on-top window.
- Shows type (Alarm/Timer) and name.
- Dismiss button.

## Scope Notes
- Use generic/stock FLTK widgets with icons for now — visual polish is a later pass. Layout should still be clean and properly structured.
- This is currently a generic FLTK template — rename the app to **TimerTool**.
