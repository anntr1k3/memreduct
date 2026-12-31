<h1 align="center">Mem Reduct</h1>

<p align="center">
	<a href="https://github.com/henrypp/memreduct/releases"><img src="https://img.shields.io/github/v/release/henrypp/memreduct?style=flat-square&include_prereleases&label=version" /></a>
	<a href="https://github.com/henrypp/memreduct/releases"><img src="https://img.shields.io/github/downloads/henrypp/memreduct/total.svg?style=flat-square" /></a>
	<a href="https://github.com/henrypp/memreduct/issues"><img src="https://img.shields.io/github/issues-raw/henrypp/memreduct.svg?style=flat-square&label=issues" /></a>
	<a href="https://github.com/henrypp/memreduct/graphs/contributors"><img src="https://img.shields.io/github/contributors/henrypp/memreduct?style=flat-square" /></a>
	<a href="https://github.com/henrypp/memreduct/blob/master/LICENSE"><img src="https://img.shields.io/github/license/henrypp/memreduct?style=flat-square" /></a>
</p>

-------

<p align="center">
	<img src="/images/memreduct.png?cachefix" />
</p>

### Fork: anntr1k3/memreduct

This fork disables upstream update checks for both the program and language pack.
Download builds from [this repository](https://github.com/anntr1k3/memreduct/releases).
The upstream signature information below applies only to original Henry++ builds.

**Build and test:** place `henrypp/routine` at commit `f768aeaaf69b63819fe0500ed64f456b60ba02f7`
beside the `memreduct` directory. With Visual Studio C++ Build Tools installed, run
`.\build_local.ps1` and `.\tests\run.ps1` in PowerShell. Tests read Windows memory
counters, exercise the scheduler with synthetic inputs, render tray icons off-screen
and check a hidden settings dialog with a temporary portable INI. They do not purge memory.

**Cleanup profiles:** in Settings → Memory cleaning, select Manual, Automatic or Hotkey
above the region list. A checkbox change affects just that profile. Each profile initially
inherits `ReductMask2` and saves edits to `ManualCleanupMask`, `AutomaticCleanupMask`
or `HotkeyCleanupMask`. An empty selection disables cleanup for that profile.
CLI commands keep their own default and full masks.

**Automatic cleanup:** usage thresholds can fire on the first timer tick. Cooldown and
the independent periodic interval exclude sleep. Committed and standby triggers
fire once and rearm after a drop of at least five percentage points below the limit.
The standby percentage uses physical RAM as its denominator. Legacy profiles keep
the independent standby trigger. After editing Automatic, select the standby list
to monitor in that profile. Full standby and modified pages also require explicit
permission. If only priority 0 is enabled, only those pages count towards the threshold.
A standby-only trigger cleans the measured list. Simultaneous triggers combine
their regions in one request.

**Settings → Activity** adds two opt-in controls. Both are off by default.

- Set the available RAM threshold in MiB (default 1024). A sample strictly below
  this threshold can trigger the Automatic profile. Thresholds larger than the
  installed RAM are ignored.
- Adaptive cooldown counts repeated RAM or available-memory cleanups that fail
  completely or reduce observed RAM usage by less than 16 MiB. Starting with the
  second consecutive low-yield attempt, the pause doubles up to 16 times the base
  or one hour, whichever is shorter. At the default this is 30, 60, 120, 240 and
  480 seconds. The pause returns to the base when pressure clears, a RAM-triggered
  cleanup is effective, or a manual or hotkey cleanup runs. Periodic cleanup
  continues to use its own interval.

The Activity page keeps the last 50 GUI cleanups in memory for the current
session. It shows local completion time, triggers, physical RAM usage before and
after, the observed reduction or error, and elapsed milliseconds. Other processes
also affect the RAM difference. Clear history removes these rows; it does not
change the separate optional debug log. Standalone CLI processes do not share
this history.

**Read-only status:** `memreduct.exe -status` writes a text snapshot to stdout.
`-status -json` (or `-json`) returns integer byte counts and percentages; unavailable
commit or standby measurements are `null`. Status runs without elevation or GUI
initialization and cannot be combined with `-clean` or `-silent`. In PowerShell:

```powershell
$memory = .\memreduct.exe -status -json | ConvertFrom-Json
$memory.available_bytes / 1MB
```

**CLI:** `memreduct.exe -clean` uses the default regions; `-clean:full` selects all
supported regions. Add `-silent` for unattended use from an elevated process.
Interactive elevation waits for the child process. Silent mode never requests UAC.

| Exit code | Meaning |
|---|---|
| 0 | All attempted regions succeeded, including zero bytes released |
| 1 | Some regions failed |
| 2 | No region succeeded |
| 5 | Elevation required or cancelled |
| 87 | Invalid cleanup arguments |

### Description:
Lightweight real-time memory management application to monitor
and clean system memory on your computer.

The program used undocumented internal system features (Native API) to clear system cache (system working set, working set, standby page lists, modified page lists) with variable result ~10-50%. Application it is compatible with <s>Windows XP SP3</s> Windows 7 SP1 and higher operating systems.

You can download either the installer or portable version. For correct working you are require administrator rights.

```
To activate portable mode, create "memreduct.ini" in application folder, or move it from "%APPDATA%\Henry++\Mem Reduct".
```

### System requirements:
- Windows 7, 8, 8.1, 10, 11 (64-bit/ARM64)
- An SSE2-capable CPU
- <s>KB2533623</s> [KB3063858](https://www.microsoft.com/en-us/download/details.aspx?id=47442) update for Windows 7 was required

### Donate:
- [Bitcoin](https://www.blockchain.com/btc/address/1LrRTXPsvHcQWCNZotA9RcwjsGcRghG96c) (BTC)
- [Ethereum](https://www.blockchain.com/explorer/addresses/eth/0xe2C84A62eb2a4EF154b19bec0c1c106734B95960) (ETH)
- [Yandex Money](https://yoomoney.ru/to/4100115776040583) (RUB)
- [Paypal](https://paypal.me/henrypp) (USD)

### GPG Signature:
Binaries have GPG signature `memreduct.exe.sig` in application folder.

- Public key: [pubkey.asc](https://raw.githubusercontent.com/henrypp/builder/master/pubkey.asc) ([pgpkeys.eu](https://pgpkeys.eu/pks/lookup?op=index&fingerprint=on&search=0x5635B5FD))
- Key ID: 0x5635B5FD
- Fingerprint: D985 2361 1524 AB29 BE73 30AC 2881 20A7 5635 B5FD
---
- Website: [github.com/henrypp](https://github.com/henrypp)
- Support: sforce5@mail.ru
---
(c) 2011-2027 Henry++
