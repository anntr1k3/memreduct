![Mem Reduct — Windows memory monitoring and cleanup by anntr1k3](images/fork.svg)

[Русский](README.md) · **English** · [Windows builds](https://github.com/anntr1k3/memreduct/actions/workflows/build.yml) · [Changelog](CHANGELOG.md) · [GPL v3](https://github.com/anntr1k3/memreduct/blob/master/LICENSE)

# Mem Reduct / anntr1k3

Monitor physical memory in the Windows tray, choose which regions to clean for each trigger and review the outcome in **Settings → Activity**.

**3.5.3-anntr1k3.rc1** is an independent release candidate based on [Mem Reduct by Henry++](https://github.com/henrypp/memreduct). Upstream updates for the program and language pack are disabled. Upstream signatures do not cover fork builds.

## Getting started

Sign in to GitHub and download the `memreduct-x64` artifact from a successful `master` build in [Actions](https://github.com/anntr1k3/memreduct/actions/workflows/build.yml), or [build locally](#build-and-test). Extract both archives and keep `memreduct.lng` beside the executable.

For isolated portable settings, create an empty `memreduct.ini` beside the executable before first launch. Otherwise the application shares the existing `%APPDATA%\Henry++\Mem Reduct` configuration. Press **F2** for settings or **F1** for build details. Cleanup requires elevation.

## View menu

Choose which of eight groups to display. The window adjusts its height and remembers your selection. Hide **Standby memory** and **Last cleanup** to restore the classic three groups.

- **System working set** shows current size, peak size and the ratio to that peak. Reaching 100% here does not indicate memory pressure.
- **Committed memory** shows usage, charge and the Windows commit limit. JSON includes `committed_bytes` and `commit_limit_bytes`. Pagefile usage is separate.
- **Standby memory** shows total standby bytes and the priority 0 subset, each as a percentage of physical RAM. The value after `/` is the threshold next to the monitored counter. Windows can reuse this memory.
- **Last cleanup** shows the result, elapsed time and triggers. A dash means no data is available.
- **Automatic cleanup** shows status (including active pause reason), RAM usage threshold, cooldown and the periodic countdown. The countdown excludes sleep and resets after each attempt.
- **Session statistics** counts attempts. Total and average reductions include only measured attempts with at least one successful region. The same memory can be released repeatedly. Clearing history hides the last cleanup but retains session totals until exit.

## Cleanup profiles

Under **Settings → Memory cleaning**, select Manual, Automatic or Hotkey before editing the region list. An empty selection disables that profile. Each profile initially inherits `ReductMask2` and saves edits to `ManualCleanupMask`, `AutomaticCleanupMask` or `HotkeyCleanupMask`. CLI cleanup uses separate masks.

Usage thresholds can fire on the first timer tick. Cooldown and the periodic interval exclude sleep. Committed and standby triggers rearm after a drop of at least five percentage points below the limit. Standby is measured against physical RAM. Legacy profiles retain the independent standby trigger. After editing Automatic, select the standby list to monitor. Full standby and modified pages require explicit permission. If only priority 0 is enabled, only those pages count. A standby-only trigger cleans the measured list. Simultaneous triggers combine their regions in one request.

## Activity

Automatic cleanup always excludes volume flushing (Modified file cache), including inherited profiles. Manual, hotkey and CLI cleanup keep their own masks.

Three optional controls are off by default:

- **Available RAM:** trigger the Automatic profile strictly below the configured threshold (default 1024 MiB). Values above installed RAM are ignored.
- **Combined interval and RAM threshold:** enable both triggers in Memory cleaning, then combine them in Activity. Each scheduled check requires RAM usage at or above the threshold and an expired cooldown. A missed check waits a full interval. Other triggers remain independent.
- **Adaptive cooldown:** RAM usage or low-memory cleanups count toward a streak if they fail completely or reduce observed usage by less than 16 MiB. The default sequence is 30, 60, 120, 240 and 480 seconds. After six consecutive low-yield attempts, pause these two triggers for up to one awake hour. Recovery, a further five percentage point increase in RAM usage during the hold, effective RAM cleanup, manual or hotkey cleanup reset the streak. An independent timer, commit and standby remain available.

Activity keeps the last 50 GUI cleanups in memory for the session: local completion time, triggers, RAM usage before and after, reduction or error, and elapsed milliseconds. Clearing history leaves the optional debug log intact. CLI processes have separate lifetimes. Other applications can affect the measurements, and clearing caches too often can slow them down.

## Exclusions, tray icon and region tooltips

- **Settings → Exclusions:** pause automatic cleanup automatically in fullscreen games/apps (`SHQueryUserNotificationState`) or while specified processes are running (including a running-process picker). Resuming resets cooldown and periodic timers so no burst fires immediately. Manual and hotkey cleanups remain available.
- **Settings → Tray icon:** choose whether the tray icon displays Physical memory, Committed memory, or Pagefile usage. The icon shows an active cleanup indicator (`...`) while a cleanup is running, uses contrast-aware text, and retries tray registration on startup with a fallback to showing the main window if the tray is unavailable.
- **Region tooltips:** hover any region in **Settings → Memory cleaning** to see what it cleans and whether it can cause brief freezes or disk flushes.

## Command line

`-status` prints a snapshot without elevation or GUI initialization. `-status -json` (or `-json`) returns integer byte counts and percentages. Unavailable commit or standby measurements are `null`. Status cannot be combined with `-clean` or `-silent`.

```powershell
$memory = .\memreduct.exe -status -json | ConvertFrom-Json
$memory.available_bytes / 1MB
```

`-clean` uses the default regions; `-clean:full` selects all supported regions. Add `-silent` for unattended cleanup from an elevated process. Interactive elevation waits for the child process. Silent mode never requests UAC.

| Cleanup exit code | Meaning |
|---|---|
| 0 | All attempted regions succeeded, including zero bytes released |
| 1 | Some regions failed |
| 2 | No region succeeded |
| 5 | Elevation required or cancelled |
| 87 | Invalid arguments |

## Build and test

Install Visual Studio C++ Build Tools and a Windows SDK. From the parent directory in PowerShell:

```powershell
git clone https://github.com/anntr1k3/memreduct.git
git clone https://github.com/henrypp/routine.git
git -C routine checkout f768aeaaf69b63819fe0500ed64f456b60ba02f7
cd memreduct
.\build_local.ps1
.\tests\run.ps1
.\tests\status.ps1 -Executable .\bin\64\memreduct.exe
.\tests\check_lng.ps1
```

The default target is x64. `.\build_local.ps1 -Platform ARM64` requires ARM64 C++ tools. Tests read memory counters, simulate scheduling, render tray icons off-screen and check hidden dialogs with a temporary portable INI. They do not purge memory.

Original software © 2011–2027 Henry++. Fork maintained by [anntr1k3](https://github.com/anntr1k3).
