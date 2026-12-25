# Development notes

A CPU- and memory-first Apple Silicon monitor with a terminal dashboard and a
Swift menu-bar app. Both use one Blood collector for CPU, memory, swap, and
processes. No sudo is required.

## Run

Put Blood 0.0.22 and Clang 16+ on `PATH`. `blood/package.lock` pins the terminal
UI dependencies. The supported configuration is the M5 Pro on macOS 27;
other Apple Silicon models and macOS releases have not been validated with this
collector. IOReport is a private Apple API. Intel Macs and VMs without the
native Apple Silicon channels cannot collect live data.

```sh
(cd blood && blood build mactop.main --release -o ../target/mactop)
./target/mactop
./target/mactop --demo
./target/mactop --sample
./target/mactop --demo --sample --json
```

Live data is the default. `--demo` selects synthetic fixtures. `--sample`
prints one indented JSON snapshot without opening the dashboard. The live
sample takes about one second; `--demo --sample` emits the first deterministic
fixture immediately. Add `--json` to put the same object on one line. Usage and
native read errors go to stderr with a nonzero status.

The JSON fields are `machine`, `cpu_percent`, `cpu`, `memory`, and `processes`.
Unavailable clocks are `null`, memory sizes are in bytes, and swap rates are in
bytes per second.

## Terminal dashboard

At 80×24, the dashboard fits CPU, memory, swap, and a scrollable process table.
Larger windows show more cores and process rows. The memory breakdown is in
`--sample` and in the menu-bar app.

| Key | Action |
| --- | --- |
| `p` | Toggle the dedicated process view |
| `c` / `m` | Sort processes by CPU / resident memory |
| `↑` / `↓`, `k` / `j` | Scroll processes |
| `space` | Freeze / resume the view; native counters keep sampling |
| `f` | Open update frequency: `+` faster, `-` slower, `x` closes |
| `d` | In `--demo`: cycle everyday, CPU load, and memory pressure fixtures |
| `t` | In `--demo`: cycle E+P+S, E+P, and P+S fixtures |
| `?` or click `? help` | Keys and metric definitions |
| `q` / `Ctrl-C` | Quit |

The dashboard wakes on readings, input, resize, or a freshness deadline.
Pause holds the displayed snapshot while collection and freshness tracking
continue. The last good snapshot stays visible if collection fails or stalls;
help shows collection errors. Startup failures retry every five seconds.
Quit interrupts the waits, joins the tasks, and restores the terminal.

## Measurement boundary

`blood/core/darwin/` wraps Apple SDK structs, native handles, and CF objects.
One worker per running frontend owns the `Sampler`, primes native counters, and
delivers owned snapshots through a latest-only slot. It skips missed deadlines
and applies rate changes without reopening handles. Counters advance per source
on successful reads. The worker retries failed reads on the same session.
Demo uses the same scheduler and delivery slot. `--sample` primes the same
sampler and reads once after the remainder of the first CPU interval.

Histories cover 60 seconds on a monotonic clock, regardless of the selected
frequency (0.2, 0.5, 1, 2, or 4 Hz, default 1 Hz). Samples expire by age; the
terminal retains a predecessor for clipping at the left edge. Terminal CPU and
swap preserve peaks in their measured intervals; RAM connects timestamped
readings. Errors, delayed or missed samples, and pauses leave gaps. Only
observed time is drawn.

- Tier CPU is active residency, 0–100%; total CPU is weighted by core count.
  Tiers/counts come from sysctl; per-core performance-state residencies come from
  a CPU-only IOReport subscription. Full channel names retain die/cluster/core
  identity. Core numbers in the UI are ordered positions within their tier,
  not Mach logical-CPU IDs.
- GHz is an active-residency-weighted interval average, not an instantaneous
  clock or frequency-scaled utilization. Maximums come from IORegistry SRAM
  DVFS tables. Idle/unavailable readings show `—`, not an invented clock. A
  missing or mismatched frequency table does not suppress valid CPU activity.
- Process CPU uses 100% per logical core, so it can exceed 100%.
  `proc_pidinfo` supplies resident bytes and cumulative Mach CPU time; deltas use
  the native timebase and actual elapsed time. New/reused PIDs and reset counters
  start at zero; exited or inaccessible processes leave the list. Only processes
  macOS permits the current user to inspect appear. Resident sizes can include
  shared pages and are not intended to add up to system app memory.
- In-use memory is app + wired + physically compressed memory, excluding
  reclaimable cache. Available memory is cache + free. Sizes use binary GiB/MiB.
- Mach VM statistics use the native page size. App memory is anonymous minus
  purgeable pages; cache is external/file-backed plus purgeable pages. Free
  excludes speculative pages already included in file cache. Compressed is
  physical compressor occupancy. Wired includes installed RAM outside those
  queues (system-reserved/unmanaged memory), so it can exceed `vm_stat`'s wired
  count. These disjoint categories sum to installed physical RAM without calling
  reserved memory free or reclaimable.
- The macOS pressure state is normal, elevated, or critical. The sampler also
  reads numeric pressure as 100 minus `kern.memorystatus_level`, the kernel's
  available-memory percentage. This is independent of RAM usage and OS pressure
  state. A higher percentage means less headroom.
- Swap usage and allocation are distinct from swap-in/out rates in bytes/sec.
  The dashboard shows usage and current rates, not allocation. Idle means no
  current paging, even with nonzero swap usage. Both histories share a scale;
  charts appear only if there was activity within the last 60 seconds and remain
  visible after the current rates return to zero.
  Rates use `swapins`/`swapouts` deltas × native page size ÷ elapsed seconds,
  not ordinary page-ins/page-outs or allocated swap. Counter resets produce no
  negative rates or wrapped spikes.
- The E+P+S fixture is illustrative, not a claim about a particular Mac model.

On three-tier chips the middle tier's GHz stays unavailable unless the native
data supplies a matching table. See [third-party notices](../THIRD_PARTY_NOTICES.md)
for macmon attribution.

## Native app

The SwiftPM package under `macos/` needs Swift 6.2+. It uses AppKit for the
menu-bar items and popovers, SwiftUI for the detail views, and Swift Charts for
CPU history.

```sh
./scripts/run-app             # build and open, live readings
./scripts/run-app --demo      # explicit synthetic E+P+S fixture
./scripts/build-app release   # build only
```

The build script links `target/blood-bridge/libmactop.a` into Swift and produces
an ad-hoc-signed `macos/.build/Mactop.app`. Left-click CPU or MEM for details;
right-click either to choose 0.2, 0.5, 1, 2, or 4 Hz, or Quit. The selection
controls the shared sampler, applies to both items, and lasts for the current
run (default: 1 Hz). MEM reports the same memory pressure percentage as the
popover, which also shows RAM in use.

The 312 pt popovers omit redundant titles and lead with CPU activity or in-use
memory percentage. CPU places its fixed 60-second trend beside the reading,
with 10 pt core cells below: green efficiency, blue performance, pink Super.
Cells wrap instead of stretching; interval/max clocks and individual core values
are available on hover. Memory places numeric pressure beside usage, both in
neutral text, above a compact capacity strip and three-column app/wired/compressed
key. Swap usage sits in a footer below the processes. Capacity, cache/free,
pressure definitions, swap allocation and paging rates are available on hover;
elevated or critical pressure also shows a warning, without a normal-state badge.
Both show four processes, with application icons where available. Quit stays in
the right-click menu.

Ownership and data flow:

- `blood/bridge/` exposes the shared worker through
  [`mactop.h`](../macos/Sources/CMactop/include/mactop.h). The handle retains the
  first reading for the first poll and owns the arrays and UTF-8 strings
  returned by subsequent polls. They borrow that storage until the next poll
  or destruction. Calls on one handle must be serialized. Unavailable clocks
  use NaN. The final Swift link supplies CoreFoundation, IOKit, and IOReport.
- `MetricsCore` copies those views into owned, immutable `Sendable` Swift
  values before polling again. It preserves monotonic timestamps, sequence,
  reset/delay flags, and unavailable frequencies. This is an internal interface,
  not a versioned SDK or a plugin API.
- `MonitorStore` owns one background Swift task for the sampler's complete
  lifetime. Only owned readings/errors cross to MainActor. Both status items
  share that store. Startup failures retry after five seconds; measurement
  errors retain the last good reading and retry on subsequent polls. Rate
  changes interrupt the current wait and reschedule collection without resetting
  counters. Rescheduling waits for the new collection deadline. A poll just ahead
  of collection retries once after 50 ms, then returns to the selected interval
  if no sample is ready. Delivery waits use monotonic deadlines so view
  updates do not add to the selected interval. No delivery for three intervals
  (at least three seconds) marks the reading stale. Unexpected worker termination
  is surfaced, but requires restarting the app rather than silently rebuilding it.
- Each reading, its history, and its error/staleness state publish together.
  Status items observe only their rounded percentage and staleness, updating
  their images and accessibility text synchronously when those values change.
- CPU history uses the sampler's monotonic timestamps, retaining the last
  minute and one left-edge predecessor. Errors, missed sequences and delayed
  samples break the line; restarts clear it. Rate changes preserve the time
  scale. Startup history is blank until measured, and stale history freezes.
- Quit cancels and awaits the task; bridge destruction joins the sampling
  worker before AppKit receives permission to terminate. Programmatic
  quit is scheduled outside the current Swift executor job so AppKit's nested
  termination loop cannot block that shutdown.

The popover host follows Veil's fitting-size update on every layout, including
loading → data → error → recovery while the same popover stays open. Debug builds
can capture the actual popover with ScreenCaptureKit (macOS 14.4+):

```sh
./scripts/build-app
macos/.build/Mactop.app/Contents/MacOS/Mactop \
  --capture /tmp/mactop-cpu.png --panel cpu --appearance light --capture-menu
```

Use `--panel memory` or `--appearance dark` for the other views. `--demo`
selects synthetic readings. `--check-transitions` injects a UI error and saves
loading, error, and recovery captures alongside the requested PNG. It checks
that the open window grows and shrinks. Add `--capture-menu` to exercise the
frequency menu's slow/fast actions and verify both items share the selection.
Add `--capture-history` to wait for a full minute of measured CPU history.
Capture tooling is excluded from release builds. The normal app needs neither
screen-recording nor Accessibility permissions.

## Check

```sh
(cd blood && blood test --engine native && blood check && blood lint)
./scripts/check-blood-bridge
./scripts/build-app
swift test --package-path macos
xcrun swift-format lint --strict --recursive macos/Sources macos/Tests
```

The command-line-only Swift 6.4 beta toolchain on the development host currently
requires its installed Testing macro plugin to be loaded explicitly. With that
toolchain, replace the `swift test` command with:

```sh
toolchain="$(dirname "$(dirname "$(xcrun --find swift)")")"
swift test --package-path macos \
  -Xswiftc -load-plugin-library \
  -Xswiftc "$toolchain/lib/swift/host/plugins/testing/libTestingMacros.dylib"
```

The native suite checks C record layouts, CPU residency, and process CPU
against `getrusage`. The Swift bridge check exercises live and demo snapshots,
cadence changes, process `exec`, and worker shutdown. On the M5 Pro, injected
IOReport stalls and read errors also exercised staleness and recovery in the
running app. The archive and Swift app retain a macOS 14 deployment target.
