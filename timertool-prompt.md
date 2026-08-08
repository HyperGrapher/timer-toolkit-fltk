# TimerTool Implementation Specification

## Goal

Replace the generic system-tray template with TimerTool, a personal Windows alarm,
timer, and stopwatch application written in C++20 with FLTK.

This specification defines the first complete version. Do not retain obsolete
template APIs, placeholder data, branding, compatibility paths, or abstractions.

## Supported Environment

- Support Windows 10 22H2 and Windows 11 on x64 only.
- Use per-monitor DPI awareness.
- Do not support 32-bit Windows, older Windows versions, or other operating
  systems.
- Build a statically linked Release executable with no private runtime DLLs.
- Do not create an installer.

## Build and Dependencies

- Require CMake 3.25 or newer and C++20.
- Always configure and build in the repository's `build` directory.
- Use the `windows-release` configure, build, and test presets.
- Explicitly configure the Visual Studio generator for x64.
- Require `VCPKG_ROOT` when configuring a clean build.
- Fetch FLTK 1.4.5 from GitHub in `CMakeLists.txt`.
- Manage every other third-party dependency through the vcpkg manifest:
  - SQLite
  - Catch2
  - miniaudio
- Rename the vcpkg package to `timer-tool`.
- Remove unused `nlohmann-json` and `spdlog` dependencies.
- Compile `MINIAUDIO_IMPLEMENTATION` in exactly one source file.
- Enable CTest and register the automated test targets.

## Application Identity

- Rename the CMake project, targets, executable, visible labels, executable
  metadata, tray registration, storage paths, and auto-start entry to
  `TimerTool`.
- Store application data under `%LOCALAPPDATA%\TimerTool`.
- Keep the existing generic executable and tray icon for this pass.
- Do not read, migrate, or delete data belonging to `SystemTrayAppTemplate`.

## Architecture

Replace the monolithic template implementation with focused modules for:

- Domain types
- Scheduling and recurrence
- SQLite persistence
- Audio playback
- External-command launching
- Windows lifecycle, single-instance, tray, clock-change, and power events
- Main-window UI
- Completion-window UI
- Application coordination

Use composition and concrete components. Introduce only a small injectable clock
boundary needed by deterministic tests. Keep schedule state and SQLite mutations
on the FLTK UI thread; do not add a scheduler worker thread or shared mutable
domain state.

Use FLTK timeouts for the next relevant deadline and recompute scheduling after:

- Creating, editing, enabling, disabling, pausing, resuming, restarting, or
  deleting an item
- A completion
- System resume
- A wall-clock or time-zone change
- Application recovery

Use a named Windows mutex and a narrow hidden-window message for single-instance
activation. A second process must signal the existing process to show and center
its main window, then exit. Do not add sockets or general-purpose IPC.

Do not add a logging subsystem. Show actionable failures in the UI and use
debugger output for development diagnostics.

## Process and Tray Lifecycle

- A normal manual launch shows and centers the main window.
- Windows auto-start launches TimerTool hidden in the tray.
- A second manual launch activates the already-running instance.
- Hiding or closing the main window keeps TimerTool running and scheduling.
- Tray left-click shows the main window.
- The tray context menu contains:
  - **Open TimerTool**
  - A read-only summary of the next scheduled event
  - **Silence active notification**, only while applicable
  - **Exit**
- Exiting while an alarm or timer is active requires confirmation explaining
  that TimerTool cannot notify while closed.
- Explicit Exit does not disable the Launch at startup setting.
- Launched external processes continue running after TimerTool exits.

## Main Window

- Use a frameless, fixed-size window of approximately 460 x 620 logical pixels.
- Keep it out of the taskbar and Alt-Tab.
- Scale correctly at 100%, 125%, 150%, and 200% DPI without clipped controls.
- Use a draggable top header and an explicit Hide button.
- Pressing Escape hides the main window when no editor or dialog is active.
- Re-center the window every time it is shown:
  - Tray activation uses the monitor containing the mouse pointer.
  - Manual launch uses the foreground window's monitor.
  - Fall back to the primary monitor.
- Hide after focus leaves TimerTool's entire owned-window set.
- Use a short deferred focus check to avoid hiding during internal focus
  transfers.
- Do not hide while a TimerTool menu, file picker, confirmation, or completion
  notification owns focus.

## Navigation and General UI

Use an Android-style bottom navigation bar with four tabs:

1. Timer
2. Alarm
3. Stopwatch
4. Settings

- Preserve each tab's scroll position and transient UI state.
- Show active-item count badges on Timer and Alarm.
- Use stock FLTK widgets, stock symbols, or simple code-native icons.
- Give every icon button a textual tooltip.
- Make every action reachable through keyboard navigation.
- Support Tab, Shift+Tab, Enter, Space, arrow keys, and Escape where applicable.
- Draw visible keyboard-focus indicators.
- Do not add system-wide global hotkeys.
- Use ordinary scrollable lists and render all cards; do not virtualize them.
- Keep card positions stable while countdown text changes.
- When an Alarm or Timer list is empty, show a short explanation and one
  prominent **New Alarm** or **New Timer** button.

Creation and editing use a full editor view inside the current Alarm or Timer
tab. Back returns to the list. Back, tab switching, or automatic focus-loss
hiding preserves a modified draft. Explicit Cancel discards it. Keep at most one
draft at a time.

## Shared Item Fields

Every alarm and timer has:

- A stable identifier
- An optional name
- A sound selection
- An optional completion command
- Creation order used as a stable sorting tie-breaker

Names:

- Are limited to 80 Unicode characters after trimming surrounding whitespace.
- Do not need to be unique.
- Default to `Alarm`, `Alarm 2`, `Timer`, `Timer 2`, and so on when left blank.

## Time Input

Use independent Hour, Minute, and Second fields with typing, arrow-key,
mouse-wheel, and +/- controls.

- Do not allow pasting into time fields, including keyboard shortcuts and context
  menu paste.
- Alarm hours range from `00` through `23`.
- Timer hours range from `0` through `99`.
- Minutes and seconds range from `00` through `59`.
- Reject a timer duration of `00:00:00`.
- The maximum timer duration is `99:59:59`.
- Show validation errors inline and keep Save disabled while invalid.

## Timers

- Saving a new timer starts it immediately.
- Timer cards display:
  - Name
  - Large remaining time
  - Current status
  - Configured duration
  - Sound and command indicators
  - A compact progress bar
- Card actions are Pause/Resume, Restart, Edit, and Delete.
- Restart restores the configured duration and starts immediately.
- A metadata-only edit preserves current progress.
- Changing the configured duration resets to the new full duration and requires
  explicit confirmation before saving.
- Running timers sort by soonest completion, followed by paused timers, followed
  by completed timers. Creation order breaks ties.
- A completed timer remains as a stopped `00:00:00` card until restarted or
  deleted.
- Paused timers persist their exact remaining duration and restore paused.
- Running timers persist their deadline and may recover already completed.
- Running timers measure elapsed real duration, including system sleep, without
  jumping when the wall clock changes while TimerTool is running.
- Across an app or OS restart, recover from the persisted deadline and clamp
  negative remaining time to completed.
- Displayed countdowns must never show completion early.

## Alarms

An alarm is a local wall-clock schedule with one of three mutually exclusive
modes:

1. **Next occurrence**: the next future occurrence of the selected time
2. **Specific date**: the exact selected local date and time
3. **Selected weekdays**: recurrence on one or more selected weekdays

Use validated numeric year, month, and day fields for a specific date and seven
weekday toggle buttons for recurrence. Do not build a custom calendar widget.

- Seconds are supported.
- Keep Save disabled for a specific date and time that is already past.
- Saving a new alarm enables it immediately.
- Editing an existing alarm preserves its enabled state.
- A disabled alarm must be explicitly enabled from its card.
- Fired one-shot alarms remain as disabled cards for reuse.
- Recurring alarms remain enabled and advance to their next selected weekday.
- Alarm cards display:
  - Name
  - Next local date and time
  - Recurrence summary
  - Enabled state
  - Sound and command indicators
  - Relative time until occurrence
- Card actions are Enable/Disable, Edit, and Delete.
- Enabled alarms sort by next occurrence, followed by disabled alarms. Creation
  order breaks ties.

Local-time rules:

- For a nonexistent daylight-saving time, fire at the first valid local time
  afterward.
- For a repeated daylight-saving time, use the first occurrence.
- Persist an occurrence key and never fire the same local scheduled occurrence
  twice after a clock rollback.
- Recalculate alarms immediately after a manual clock or time-zone change.
- If such a change jumps past an alarm, do not fire it retroactively; calculate
  the next valid future occurrence.

## Sleep, Shutdown, and Recovery

- Do not wake the computer for alarms or timers.
- On resume or relaunch, surface missed completions in chronological order.
- A recurring alarm produces at most one missed notification for an offline
  interval, then advances to its next future occurrence.
- Genuine sleep or offline recovery creates missed notifications; a manual clock
  or time-zone jump does not.
- Persist pending completion records until dismissed.
- Restore undismissed notifications after a crash without relaunching commands
  already marked as processed.

## Stopwatch

Provide one session-only stopwatch with:

- Start
- Pause/Resume
- Reset
- Lap
- A scrollable lap list

Display `HH:MM:SS.hh` with hundredths and update the visual display at 30 Hz.
Derive elapsed time from a monotonic clock rather than accumulating UI ticks.

Each lap shows:

- Lap number
- Split time
- Total elapsed time

Keep at most 1,000 laps. Do not persist stopwatch elapsed time or laps across
Exit or crash. Hiding to the tray does not reset it. Do not add multiple
stopwatches or lap export.

## Sound

Use miniaudio for in-process WAV and MP3 decoding, looping, and volume. Playback
must never change Windows system volume.

Sound choices per item are:

- The inherited default sound path
- A referenced `.wav` or `.mp3` file
- **No sound**

Do not copy imported sound files. Store and use their external paths.

Default sound behavior:

1. Resolve `%WINDIR%\Media\Alarm01.wav` at runtime.
2. If absent, try `%WINDIR%\Media\Windows Notify Calendar.wav`.
3. If neither exists, use **No sound** and display a warning.

Do not copy or redistribute sounds from Windows Media.

Use the native Windows file picker filtered to WAV and MP3. Initially open it at
the last browsed directory, falling back to `%WINDIR%\Media`.

New items copy the current default-sound path when created. Existing items retain
their selected path if the default later changes.

Sound preview:

- Uses the global volume.
- Plays once rather than looping.
- Exposes a Stop button.
- Stops when leaving the editor or selecting another sound.
- Only one preview or completion sound may play at once.
- Completion playback takes priority over preview playback.

Completion playback:

- Loops until Silence or Dismiss.
- Applies the global volume.
- Stops automatically after 15 minutes while leaving the notification visible.
- Silence affects only the current queued completion; the next item starts its
  own sound.

If a referenced sound disappears, mark the item with a warning. Complete it
silently while still showing its notification and running its command. Never
substitute an unexpected sound.

If audio initialization fails or the output device disappears, keep the
completion visible, show a non-blocking error, and continue command execution.
Reinitialize after the default device changes, but do not repeatedly retry the
failed sound during the same completion.

## External Completion Commands

Each alarm or timer may optionally launch one of:

- `.exe`
- `.bat`
- `.cmd`
- `.ps1`

Store these fields separately:

- Target path
- Raw arguments string
- Optional working directory
- **Show launched program window** checkbox, off by default

Expand Windows environment variables in the target and working-directory fields.
Use the target directory as the default working directory. Select the appropriate
launcher for the target type. Do not accept arbitrary combined shell commands.
Never request elevation.

When command execution is enabled, require an existing supported target and
valid working directory before Save. Require a security acknowledgment whenever
execution is first enabled or its target or arguments change.

Execution behavior:

- Run once when a natural completion is first processed, including recovery
  after sleep, resume, or relaunch.
- Do not run on delete, reset, manual restart, or dismissal.
- Mark the command as processed before launch to favor at-most-once execution
  after a crash. Accept that a crash between this mark and process creation may
  skip execution.
- Launch asynchronously and advance the notification queue immediately.
- Allow concurrent launched processes.
- Do not impose a timeout, capture output, retry, or provide manual retry.
- Track launch success and eventual exit code while TimerTool remains running.
- Show a launch error or nonzero exit code on the notification and item card.
- Keep the card error until the command changes or a later natural completion
  succeeds.
- Do not terminate launched processes when TimerTool exits.

Do not add reusable command presets.

## Completion Notifications

Use one frameless, always-on-top completion window with a chronological queue.
Never create overlapping completion windows.

The window displays:

- Alarm or Timer type
- Item name
- Number of additional queued completions
- Sound, command-launch, and command-exit errors when applicable
- **Silence**, while audio is active
- **Dismiss**

Behavior:

- Center it on the monitor containing the foreground window.
- Show it without stealing keyboard focus; the first click activates it.
- Keep it out of the taskbar but visible in Alt-Tab while pending.
- Never auto-hide it because of focus changes.
- Keep silent and no-sound notifications open until explicit dismissal.
- Dismiss, Escape, and Alt+F4 all dismiss the current completion.
- Dismiss stops its sound and advances to the next queued item.
- Dismiss does not otherwise mutate the completed item beyond its already
  established post-completion state.
- Do not provide Snooze.

Deleting an item with a pending completion requires confirmation, stops its
current sound, removes its queued completion, and deletes the item. A command
already launched continues running.

Disabling an alarm affects future scheduling only and does not dismiss an
already-triggered completion.

## Settings

The Settings tab contains:

- Launch at startup
- Default sound
- Global volume
- Reset saved alarms and timers
- Exit TimerTool

Global volume is an integer from 0 through 100 with a default of 80. Zero mutes
playback without changing sound selections. Volume changes affect previews and
active/future completion playback immediately.

Treat the Windows per-user Run registry entry as the source of truth for Launch
at startup.

Do not provide theme or focus-loss settings.

## Persistence and Reset

Use SQLite for alarms, timers, pending completions, and required processing
state. Persist alarm and timer changes immediately and use transactions for
state transitions that must remain consistent across recovery.

Store persistent user settings separately so recreating scheduling data does not
erase settings. Do not introduce JSON storage.

Keep one current schema version but implement no migrations. If the scheduling
database schema is incompatible, close it, delete only TimerTool's scheduling
database files, and recreate the current schema. This is a personal app with no
important upgrade data.

**Reset saved alarms and timers** requires typed confirmation. On confirmation:

- Stop playback.
- Dismiss pending notifications.
- Clear editor drafts.
- Delete saved alarms, timers, and their completion-processing state.
- Preserve Launch at startup, default sound, and global volume.
- Never modify referenced sound or command files.

## Deletion Behavior

- Deleting a running timer or enabled alarm requires confirmation.
- Deleting an inactive individual item happens immediately and offers a brief
  Undo action.
- Completed timers and disabled alarms remain until explicitly deleted.
- Do not add history or automatic cleanup.
- Do not impose an artificial alarm or timer count limit.

## Timing Acceptance Criteria

Under normal system load while TimerTool is awake:

- Fire timers within 250 milliseconds of their deadlines.
- Fire alarms within one second of their wall-clock targets.
- Never display a countdown as completed before its deadline.

Do not use busy waiting.

## Testing

Add Catch2/CTest automated tests using injectable clocks for:

- Timer state transitions and ordering
- Alarm next-occurrence calculations
- Specific-date and weekday recurrence
- Daylight-saving gaps and repeated times
- Manual clock and time-zone changes
- Sleep/offline missed-completion recovery
- Duplicate recurrence suppression
- Pending-notification recovery
- At-most-once command-processing state
- SQLite persistence and reset boundaries
- Incompatible-schema recreation

Add focused SQLite integration tests for transactional state transitions.

Document and execute a manual Windows smoke-test checklist for:

- Tray lifecycle and Exit
- Single-instance activation
- Auto-start hidden launch
- Frameless focus-loss behavior
- Native file pickers and owned-window focus
- Multi-monitor placement
- DPI scaling at 100%, 125%, 150%, and 200%
- Taskbar and Alt-Tab visibility
- System suspend/resume, clock changes, and device changes
- Audio preview, looping, silence, and output-device failure
- External command visibility and error reporting

## Documentation

Rewrite the README to cover:

- Prerequisites and `VCPKG_ROOT`
- Configure, build, and test preset commands
- Tray and process lifecycle
- Alarm and timer scheduling semantics
- Recovery behavior and timing caveats
- Supported sound and command formats
- Application-data location
- Reset behavior
- Manual Windows smoke tests

## Explicitly Out of Scope

- Snooze
- Alarm or timer history
- Manual card ordering
- Multiple stopwatches
- Stopwatch persistence
- Lap export
- Command presets, retries, output capture, or manual retry
- Global system-wide hotkeys
- Themes
- Custom visual polish beyond clean stock-widget layout
- 32-bit builds
- Non-Windows platforms
- Installer creation
- Legacy template-data migration
- Database migrations
