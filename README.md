# TrayLoom

**English** | [简体中文](README.zh-CN.md)

TrayLoom is a taskbar monitor for Windows 11 x64. Check CPU, GPU, memory, and network activity at a glance. Click a reading to see its history, inspect the busiest processes, or switch devices.

TrayLoom uses C++20 and Win32. GDI draws the strip, while detail panels load Direct2D and DirectWrite on demand. The layout draws inspiration from [Stats](https://github.com/exelban/stats) for macOS.

## Quick start

**[Download the Windows x64 portable ZIP](https://github.com/aqing520/TrayLoom/releases/latest)**, extract it to a writable folder, and run `TrayLoom.exe`. The release includes a SHA-256 checksum.

To build from source, install Visual Studio 2022 or Build Tools with the **Desktop development with C++** workload, a Windows SDK, and CMake 3.21 or later. The build script checks your PATH first, then looks for the CMake bundled with Visual Studio.

Run these commands in PowerShell from the repository root.

```powershell
.\build.ps1 -Test
.\bin\TrayLoom.exe
```

TrayLoom runs as a single unsigned executable with the C++ runtime linked statically. Normal use requires no administrator privileges. Portable copies save settings to `TrayLoom.ini` beside the executable. If the directory is read-only, changes last for the current session.

## Using TrayLoom

- **Language** — Open **Settings → Appearance** and select **ZH** or **EN** at the bottom. The change takes effect immediately. English is the default. Device, process, and Wi-Fi names retain their original spelling.
- **Taskbar** — The strip starts on the left of the primary taskbar. A red dot marks uploads and a blue dot marks downloads. New installations show CPU, GPU, memory and live upload and download speeds. Enable the battery in **Settings → Modules**.
- **Placement** — The docked strip runs as a child window of the taskbar, so it stays in place when Start opens. TrayLoom checks the available space about every three seconds and avoids system controls and the legacy monitor. If the left half is too crowded, the taskbar auto-hides, or docking is unavailable, the strip floats at the lower left of the work area. TrayLoom tries to hide during full-screen use. It injects no code into Explorer.
- **Selection menus** — Click a device, time range, group, or setting value to open its menu. A check mark identifies the current value. Use the arrow keys and Enter to select, or Esc to cancel.
- **Details** — Click a module to open it. Use the pin to keep the panel open, the home button for the overview, or the gear for settings. Click the same module again or press Esc to close. Unpinned panels also close when you click elsewhere.
- **Charts** — Hover over a chart for individual readings. Use the arrow keys to move between readings. Tab and Shift+Tab move between controls. Space and Enter activate them.
- **Overview** — See the last 30 minutes of activity for each enabled module in the order you chose. Click a row to open its details. If a single click opens the overview, Shift+click a module to go straight to its details. The overview skips per-process rankings.
- **System tray** — Left-click the tray icon to open settings. Right-click the icon or strip to open any module, pause sampling, hide the strip, or quit. Hiding keeps sampling active. Pausing freezes the latest snapshot. Launching the executable again opens settings.

Each of the eight modules keeps its latest detail view in memory. When you reopen a panel, it can show cached readings while new data arrives. Rankings that need two samples may briefly show previous results. Switching devices clears the relevant cache. These cached views stay out of the history file.

### Settings

All temperatures use °C. Local history is off by default.

| Page | Options |
| --- | --- |
| Modules | Click a name to enable or disable it. Choose directly from the supported styles for each module, including numbers, lines, bars, icons, alternate readings, rings, and labels. Adjust width, order, and sampling intervals with a live preview. At least one module stays enabled. |
| Appearance | Follow the system theme or select light or dark. Configure floating mode, overview behavior, separators, spacing, full-battery visibility, hotkeys, and launch at sign-in. The transparent strip follows the taskbar theme. Your theme choice applies to panels and the floating strip. |
| Sampling | Choose a default interval of 1, 2, or 5 seconds. Individual modules can use 1, 2, 5, 10, 15, 30, or 60 seconds. Sensors have a 2-second minimum and Bluetooth a 15-second minimum. Toggle CPU and GPU temperatures, logical processor bars, rankings, gateway latency checks, public IP lookup, and optional 24-hour history. |
| About | View the installed version, author and license. Check for stable releases and install an update. |

Global hotkeys are off by default. When enabled, **Ctrl+Alt+0** opens the overview. **Ctrl+Alt+1** through **Ctrl+Alt+8** open CPU, GPU, memory, network, disk, battery, sensors, and Bluetooth in that order, regardless of strip order.

### Updates

Choose **Settings → About → Check for updates** to contact GitHub. TrayLoom skips previews and older versions. **Update and restart** downloads the x64 executable and verifies its size, GitHub SHA-256 digest, product name and version. The project distributes unsigned binaries. The digest checks integrity and relies on the GitHub release account.

Update a portable copy as a regular user in a writable directory. Protected installations require an administrator running the protected copy. The updater keeps a versioned `.bak` beside the executable and attempts to restore it if the new executable fails to launch. Before replacing the executable, TrayLoom retries unsaved settings and checks that the INI matches the active preferences. If the check fails, the update stops. Check write access or restart to load an externally restored INI. History and sign-in paths stay in place. Versions without the About tab require a manual first upgrade.

Release builds use `.\build.ps1 -Package`. Default source builds show `-dev` and can upgrade to the stable release of the same version.

### Optional administrator startup

Administrator startup is off by default. To use it, place `TrayLoom.exe` or the versioned x64 release executable in a protected folder such as `C:\Program Files\TrayLoom`. Exit any running copy, launch the protected copy and turn on **Settings → Appearance → Start as administrator at sign-in**. Confirm the change and approve UAC if prompted. Only enable this for an executable you trust.

- TrayLoom registers a visible `TrayLoom-<user SID>` task for your own interactive Windows sign-in. The task runs the entire monitor with elevated privileges, including on battery power. No password is stored. This requires an administrator account. Ordinary monitoring and TCP connection counts work without elevation.
- The executable and folder must be protected against replacement by standard users. Writable directories, redirected paths and unexpected task definitions are rejected. TrayLoom never changes folder permissions for you.
- If a previous version added a Windows Run entry, the switch offers to migrate or remove it. Migration verifies the scheduled task before removing the old entry. Cancelling keeps the old entry.
- Replace the executable at the same path to update. To move it, exit the old copy, open the new protected copy and use the switch to repair the task. Disable the switch before deleting the executable. Repair and removal may require UAC.
- Copies under Program Files use `%LOCALAPPDATA%\TrayLoom` for settings and optional history. To keep existing portable data, exit TrayLoom and copy `TrayLoom.ini` and, if needed, `TrayLoom.history` there before starting the protected copy.

### FPS and the game overlay

In **Settings → Modules**, enable **GPU** and choose **FPS** as its widget. This is opt-in. The taskbar shows the foreground app's frame rate when available and GPU usage otherwise. Open GPU details for a 30-minute chart, current FPS, average FPS and 1% low over the last 60 seconds (the reciprocal of the mean of the slowest 1% of frame intervals), and mean frame time. FPS refreshes once per second independently of GPU usage.

For a full-screen foreground window with sustained frame activity, a click-through overlay appears in the top left. A 30-minute sparkline beside the FPS counter marks the latest reading with a dot and leaves gaps when samples are missing. **Fullscreen overlay** on the same tab offers all four corners or **Off**. CPU and RAM appear if enabled. Switching away, hiding the strip or pausing sampling hides the overlay. The last trace stays in memory for up to 30 minutes after a game closes. Pausing, hiding or disabling FPS stops capture and clears it.

TrayLoom uses real-time Windows ETW to count successful DXGI Present calls on one active swap chain. These are application submissions. Dropped frames and driver-generated frames can make displayed FPS different. TrayLoom does not inject code, install a service, or save FPS or game names to history. Capture may require Performance Log Users membership or administrator rights. Some full-screen apps may be mistaken for games. Exclusive fullscreen, games rendering in a different process, Vulkan and OpenGL may not work.

## History and privacy

Charts default to the last **30 minutes** across the taskbar, overview, details and game overlay. The 30-minute view groups samples into 10-second averages and shows the latest reading at the right edge. The time selector on detail charts also offers 1, 2, 3, 5 or 10 minutes of live samples and 1, 6, 12 or 24 hours of minute averages. Gaps indicate missing samples, for example when a counter needs a second reading or a device reports no value.

Switching GPUs, volumes, or network adapters resets the corresponding chart. Both live and historical buffers have fixed limits. CPU, GPU, memory, network, and disk rankings run on demand in their detail panels. Processes with the same name are grouped by default. In **Settings → Sampling**, you can disable grouping, choose 0, 3, 5, or 8 rows, and adjust the refresh interval. Setting the row count to zero disables ranking queries.

**End a process** — Click a live ranking row to select a process. For a group, choose a PID from the list sorted by usage. The selected row shows that instance’s usage. Click the red **×** on the left to force it to exit immediately. Unsaved work may be lost. Press Esc or click the row again to cancel. The action is limited to the selected instance in your own Windows session. It is disabled for cached and paused rankings. TrayLoom checks the process start time and refuses to end itself or critical processes.

By default, history stays in memory and TrayLoom uploads no monitoring data. If you enable 24-hour history, TrayLoom writes minute summaries to `TrayLoom.history` in the settings folder every minute and on normal exit. This includes summaries already in memory. The file excludes process names, device names, SSIDs, IP addresses, and MAC addresses. After a restart, saved minute summaries populate the 30-minute and hourly charts. Disabling storage clears the saved records and leaves the file header.

The history file is unencrypted. When sharing TrayLoom, include the executable and the [license](LICENSE). Leave out your settings and history files.

Public IP and region lookup via Cloudflare is on by default. Gateway latency testing is off by default. Both run only while network details are open. Saved preferences take precedence.

- **Gateway latency** sends one ICMP request to the active interface's default gateway at most once every five seconds. Latency is the round-trip time. Jitter is the absolute difference between successive successful measurements. A gateway can ignore requests while internet access still works. Click the chart title to view latency history.
- **Public IP lookup** in **Settings → Sampling** offers **Off**, **IP only** (ipify at `https://api64.ipify.org/`), and **IP and region** (Cloudflare at `https://www.cloudflare.com/cdn-cgi/trace`). Existing ipify settings stay unchanged. Only the selected service receives the request and sees your outgoing IP. Cloudflare returns the address and an approximate country or region code together. The badge (for example, **JP**) reflects the network exit point, which can change with a VPN. If the code is unavailable, only the address appears. TrayLoom disables redirects, authentication, and cookies. Successful results stay in memory for five minutes. Closing the panel allows an outstanding request to finish and stops further queries. Failed requests wait at least a minute before retrying. Switching adapters, changing networks, or changing the lookup mode clears the cache.

### Network process ranking

Open Network with at least one ranking row enabled. This ranking covers all adapters, even when the chart shows a single adapter.

- With permission to start a real-time Windows kernel network trace, TrayLoom ranks processes by combined TCP and UDP traffic and shows download and upload separately. The collector counts bytes by process ID in memory. It writes no trace file and sends no test traffic. Event buffering, loopback traffic, and short-lived processes can make rates differ from interface counters.
- If tracing is unavailable, the panel ranks processes by established IPv4 and IPv6 TCP connections. The number is a connection count. A process with many connections can be idle. TrayLoom never requests elevation automatically.
- Closing the panel, switching modules, pausing sampling, or setting ranking rows to zero stops collection.

## Understanding the readings

| Module | What the readings mean |
| --- | --- |
| CPU | Usage comes from differences in logical processor run times. Hover over a bar for its logical processor and physical core. Windows CPU sets supply core and thread counts. On hybrid CPUs, blue and orange show the highest performance class and the remaining classes. Each average uses the available logical processors in that group. If the mapping is ambiguous, core labels are omitted. Frequency is an estimate from Windows power management. The 1-, 5-, and 15-minute values average available utilization samples. Process percentages are relative to total machine capacity. |
| GPU | Click the device name to select a hardware adapter. Automatic selection prefers NVIDIA. WDDM usage reflects the busiest engine. The engine breakdown shows the busiest node in each of 3D, compute, copy, encode, decode, and other. A dash means no distinct reading is available. Some drivers report compute workloads through 3D. Dedicated memory measures resident bytes and may differ from physical capacity. Click the chart title to switch to VRAM history. Each process uses its busiest engine on the selected adapter. Grouped totals can exceed 100%. |
| Memory | Shows physical usage, available memory, commit and limit, system cache, paged and nonpaged pools, and page file usage. Compressed memory uses the Windows Memory Compression working set when process queries are enabled. Categories overlap. The 80% and 90% color thresholds are visual cues. |
| Network | By default, TrayLoom calculates deltas per active physical interface and sums them. Select a single adapter to include a virtual interface. View live traffic, link speed, and hardware addresses in the panel. The red dot shows upload above the blue download dot. Rates use B/s, KB/s, MB/s, or GB/s. |
| Disk | The strip shows reads (R) above writes (W) in both languages. Default rates and totals come from PDH counters for all physical disks. Capacity and health refer to the selected volume, initially the system volume. Click the volume name to choose a fixed or removable drive. Counter totals cover the monitoring period, not lifetime SSD writes. Process I/O is system-wide and can include non-disk operations. |
| Battery | Choose **Icon only** to hide the percentage on the strip or **Icon + %** to restore it. The strip hides the battery if none is installed. The icon shows charge level, turns green while charging and red at 20% or less when not charging. Windows provides charge level, power source, and runtime estimates. The first battery may also report model, capacity, cycles, voltage, current, temperature, and power. Health compares full-charge and design capacity. Current is estimated from power and voltage. Charging slows near full, so time estimates can change. Power refers to the battery terminals. The Windows battery usage link opens system settings. |
| Sensors | Choose temperature, fan speed, or power. The strip centers a single reading and omits unavailable sensors. Fan speeds are in RPM. The chart tracks the highest available CPU or GPU temperature. CPU readings prefer a running LibreHardwareMonitor or OpenHardwareMonitor WMI provider. Some Lenovo models expose additional temperature, fan, and power readings. See the hardware notes below. |
| Bluetooth | Lists connected devices only, with device icons and battery percentages when available. The strip shows the lowest reported battery level, or the connection count if none report a level. Bluetooth readings are excluded from history. TrayLoom performs no active scans or connection attempts. |

### Hardware and network notes

- **GPU** — NVML devices are matched by PCI address. A temporary instance of the same executable with `--gpu-detail` handles detailed queries, driver fallback, and GPU process counters. Queries may wake a discrete GPU. Missing driver interfaces can leave readings unavailable.
- **Network** — Wi-Fi details include the network name, access point BSSID, channel, protocol, and signal quality. Windows location permissions may limit access. Aggregate mode shows the first readable Wi-Fi connection. The panel shows local IPv4, gateway, DNS, and the public IPv4 or IPv6 address when lookup is enabled. Use the IPs menu to choose between multiple local entries.
- **Storage and sensors** — Storage health, temperature, and wear refresh about every 30 seconds when supported. Lenovo `GetCPUTemp`, probe 4, and fan channels 0 and 1 are model-specific. The third candidate temperature probe is a fallback and may differ from calibrated Tctl/Tdie readings. CPU 0 power estimates the first package's RAPL energy delta over two readings. If a Lenovo interface denies access, you can exit TrayLoom and run it as administrator to check that reading. TrayLoom installs no driver, requests no automatic elevation, and leaves BIOS and fan settings unchanged.

## Project layout

| Path | Purpose |
| --- | --- |
| `include/trayloom/` | Shared configuration, snapshots, device types, and formatting |
| `src/main.cpp` | Single-instance startup, GPU helper and sign-in task management entry points |
| `src/app/` | Window lifecycle, messages, menus, and preference changes |
| `src/core/` | Sampling schedule, settings, history, and detail cache |
| `src/monitors/` | Hardware and network data, process rankings, and GPU helper |
| `src/platform/` | Windows taskbar placement, protected paths and sign-in task management |
| `src/ui/` | Strip, detail panels, charts, and settings |
| `resources/` | Icon, application manifest, and version resource template. CMake supplies the version. |
| `tests/` | Unit tests, desktop interaction tests, and optional comparisons with the legacy monitor |

Shared types live in `device_data.h` and `network_data.h`. The corresponding probes in `src/monitors/` populate them. For a new setting, define its choices in `src/ui/selection.cpp`, apply the selection in `src/app/preference_actions.cpp`, and handle persistence in `src/core/config.cpp`. Window operations stay in `src/app/`.

The app and unit tests link the same internal static library, `trayloom_runtime`. Each panel page compiles separately and shares the drawing helpers in `painter.h` and `panel_view.h`.

## Building and testing

`build.ps1` builds an x64 Release executable with CMake and installs it in `bin`. Use `-Test` to run unit tests before installation. If TrayLoom is running, add `-Staging` to write to `build\TrayLoom.exe` and leave your installed copy and settings untouched.

If CMake and CTest are on your PATH, you can run the equivalent commands directly. Git ignores build output and local settings.

```powershell
cmake -S . -B build/dev -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build/dev --config Release --parallel
ctest --test-dir build/dev -C Release --output-on-failure
cmake --install build/dev --config Release --prefix bin
```

Optional live FPS test (requires a D3D11 device and ETW access, with no other TrayLoom FPS capture running):

```powershell
cmake --build build/dev --config Release --target trayloom_fps_test
.\build\dev\Release\trayloom_fps_test.exe
```

Interactive desktop tests are off by default. Exit TrayLoom and use an unlocked desktop with no full-screen apps. Tests run a temporary copy with separate settings. Add `-DTRAYLOOM_SMOKE_TESTS=ON` to the CMake configure command, rebuild, and run CTest. To measure background resource use separately, run the following commands.

```powershell
.\build.ps1 -Staging -Test
.\tests\Smoke.ps1 -Staging -MeasureSeconds 30
```

Add `-Capture build\preview` to the smoke test to save screenshots. Check them for addresses, device names, and process names before sharing. Short benchmarks reflect the current hardware and settings.

C++ files use UTF-8 and four-space indentation. With clang-format on your PATH, check the repository's `.clang-format` rules with the following commands.

```powershell
$files = (Get-ChildItem include,src,tests -Recurse -File | Where-Object Extension -in '.cpp','.h').FullName
clang-format --dry-run --Werror $files
```

## License

TrayLoom is available under the [MIT License](LICENSE).

Copyright (c) 2026 Ziyang Wang
