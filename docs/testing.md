# Testing

Run from the repository root on macOS with CMake 3.25 or newer, Ninja and a
clang toolchain. Builds stay under `build/<preset>`.

```sh
cmake --preset debug
cmake --build --preset debug --parallel
ctest --preset debug
```

`debug` turns compiler warnings into errors. The other presets only print
them, because a newer compiler may add some.

`release` uses the same tests with the makefile's optimised flags
(`-O3 -ffast-math`, assertions kept). Configure with
`-DSKETCHYBAR_LINK_COMPILE_COMMANDS=OFF` to leave the editor's root
`compile_commands.json` symlink alone. The upstream `makefile` still builds
the same sources into `bin/`. Its default target runs cleanup before the
universal build, including when invoked with `make -j`.

The CMake binary is universal like the makefile's, but both architectures
target macOS 11; the makefile targets 10.13 for x86_64. The sanitizer and
fuzz presets target macOS 14, the target of the Nix clang runtimes.

## CTest and sanitizers

None of the tests opens a window or contacts the running bar. The message
tests reach WindowServer only through read-only CoreGraphics queries, and the
scripts the tests run write only to a temporary directory.

- `version` runs `sketchybar --version`, which exits before the client or
  daemon starts.
- `display_layout_tests` checks the display reconciliation decisions in
  `src/core/display_layout.h`, including the sequence recorded while two external
  displays woke from sleep.
- `display_reconcile_tests` runs `src/core/display_reconcile.c` on the main dispatch
  queue against counting stubs of the bar manager and simulated displays:
  coalesced bursts, the quiet period, the wake settle period, the lock screen,
  unlock and sleep. The build shortens the quiet period to 50 ms and the
  settle period to 2 s. The checks wait for each reconciliation instead of
  fixed times, so a slow runner passes them.
- `bar_level_tests` checks the bar background level against the item,
  desktop, normal window and menu bar levels for every `topmost` setting.
- `native_menu_switch_tests` checks the built-in display's edge transition,
  menu popup hold, delayed return and unchanged external-display level.
- `window_deferred_tests` replays a captured post-decode callback after an
  embedded window is cleared and freed, including storage reuse and a heap
  window removed while a callback is pending. ASan reports a use after free
  without the callback guard; WindowServer calls are stubbed.
- `mach_server_tests` sends client, native-provider, inline, unterminated and
  descriptorless messages to the receive callback of `src/ipc/mach.c` on a private
  port. The native-provider and empty SbarLua transaction cases check that
  one trailing NUL gains an empty token before parsing. A message from another
  user, simulated by a stub, must not reach the handler. Messages that wait
  together must be handled in order and in one turn.
- `mach_send_tests` sends events and a client message to a full queue, which
  must time out and release the rights of the undelivered messages.
- `script_tests` runs scripts through `src/ipc/script.c`: the environment, spaced
  configuration paths, the default signals and the alarm, shortened to one
  second.
- `reload_gate_tests` reproduces a burst of configuration reloads against
  counting stubs. It checks one launch per burst, a queued reload after
  event-port registration, and release of the barrier when a short-lived
  config process exits. The first assertion failed before the gate.
- `animator_lifetime_tests` destroys the bar manager before the first frame, as
  a reload right after startup does, and checks that each display link is
  released. It then destroys it during an animation, which ASan reported as a
  use after free. It also animates properties to their end and cancels the
  animation of a fraction, which ended on a wrong value. The display link is stubbed, so no display thread starts.
- `message_*_tests` send commands to the daemon's message handlers through
  `tests/message/harness.h`, which links every source but `main` and creates
  no bar, so items never get windows. Without a WindowServer connection every
  SkyLight query fails, as it may during a wake. They cover property
  animations, out-of-range numbers and indices, names that are not UTF-8,
  WindowServer failures, item memory, the bar of a display, brackets and
  removal during animations.
- `mouse_global_tests` moves a simulated pointer through items that cover the
  bar and a popup, and expects one global mouse event when it enters or leaves.
- `refused_window_tests` draws a bar, an item and a popup while a stub refuses
  every window. Drawing must skip them and ask for them again.
- `mask_bounds_tests` exercises display associations at indices 31 and 32 and
  space associations up to 64 through the bar and bar manager; UBSan catches signed and
  out-of-range shifts before the guarded-mask fix.
- `port_lifetime_tests` checks that a clone retains its own Mach send right,
  reload sends one stop to the shared port, and destruction releases both
  references.
- `space_snapshot_tests` stubs the managed-space and display lists to check
  one copy per space-item update, two-display association, unchanged explicit
  associations, safe fallback when WindowServer has no answer, and reuse of
  the space snapshot across two bars. The earlier paths fail the call-count
  assertions.
- `space_notifications_tests` posts three `SPACE_CHANGED` events without a
  bar or WindowServer connection, waits for one update, then verifies that a
  later event and a forced update still run. It fails before the 16 ms burst
  coalescer.
- `event_thread_tests` posts events from a foreign thread while the main thread
  waits for it. Each event must keep a copy of its data, and posting must not
  wait.
- `message_protocol_tests` splits messages into requests (`src/protocol/protocol.c`)
  without a bar.
- `volume_listener_tests` calls the CoreAudio listeners on a foreign thread
  while the main thread waits for them. They must hand over the volume without
  waiting; the earlier listeners hang the test.
- `workspace_observer_tests` registers a distributed notification three times,
  as reloads do, posts it once and expects one event.
- `app_window_registration_tests` simulates a full scan of 11 Desktops and
  checks that the window notification list is registered once afterward,
  that the spaces are read once for all of its events, and that a scan with no
  displays does not register. The full-scan assertion fails on the earlier
  per-Desktop registration path.
- `layers` runs `tools/check-layers.sh`, which fails when a source folder
  includes a header of a layer above it (see `docs/fork.md`).
- `sanitize` instruments sketchybar and the tests with ASan and UBSan.
- `thread-sanitize` uses TSan and UBSan instead. Run it separately from ASan.
  Both stop at the first undefined behaviour.

```sh
cmake --preset sanitize
cmake --build --preset sanitize --parallel
ctest --preset sanitize
```

Passing these tests does not verify live display, wake or window ordering
behaviour.

## Static analyzer

`tools/analyze.sh` runs the clang static analyzer over every translation unit
and fails when a finding is new or more frequent than in
`tools/analyzer-baseline.txt`, which records the findings of upstream 2.24.0
by file, message and checker. After fixing a finding, lower the baseline with
`tools/analyze.sh --update-baseline`. The findings depend on the analyzer:
the baseline uses Apple clang, as CI does. Newer LLVM releases find more, such
as uninitialised `memcpy` sources:
`CLANG=/path/to/clang tools/analyze.sh` reports them as new findings, and
the baseline stays with Apple clang.

## Continuous integration

`.github/workflows/ci.yml` runs on every push and pull request to `dev`: the
universal release build with CTest and the upstream makefile build, the
`sanitize` and `thread-sanitize` presets, 60 seconds of each fuzz target with
Homebrew LLVM, and the analyzer. Fuzz failure inputs are uploaded as an
artifact. Tags build, sign and publish the release described in
[fork.md](fork.md).

## Fuzzing

The `fuzz` preset needs a clang that ships libFuzzer, such as the Nix clang
toolchain or Homebrew LLVM; Apple clang does not. Select both C and
Objective-C compilers on the first configure when the default compiler lacks
it:

```sh
CC=/path/to/clang OBJC=/path/to/clang cmake --preset fuzz -DSKETCHYBAR_FUZZ_SECONDS=60
cmake --build --preset fuzz --parallel
ctest --preset fuzz
```

CMake caches the compiler: use a fresh build directory when switching
toolchains. The targets use libFuzzer, ASan and UBSan:

- `fuzz_tokens`: the tokenizer every command goes through
  (`src/base/helpers.h`), on inputs framed like client messages: tokens,
  key-value pairs as `--set` packs them, comma separated lists, numbers and
  boolean states.
- `fuzz_message`: the checks of `src/ipc/mach_validate.h` on messages with any
  complex bit, descriptor count and type, followed by the tokenizer on every
  accepted descriptor.
- `fuzz_domains`: the daemon's `--add item`, `--set` and safe `--query`
  handlers through `tests/message/harness.c`. Each input creates and destroys
  an isolated bar manager without bar windows. Script execution, Mach
  bootstrap lookups and the display link are stubbed; the selected domain
  cannot become `--exit`. It fuzzes item names and selected property values
  with printable ASCII, and sequences of `--add`, `--clone`, `--move`,
  `--rename` and `--remove` on items, brackets and popups that share names.

Each target runs for `SKETCHYBAR_FUZZ_SECONDS` (default 30) with a 10-second
limit per input. Seeds live in `tests/fuzz/corpus/`; generated inputs go to
`build/fuzz/fuzz/corpus/` and failure inputs to `build/fuzz/fuzz/`. Replay one
with its executable, for example
`build/fuzz/fuzz/fuzz_tokens build/fuzz/fuzz/crash-<hash>`.

## Live checks

`tools/window_order` (built with `SKETCHYBAR_BUILD_TOOLS`, the default) reads
the on-screen window list and exits with 1 when an item window of the running
bar sits behind the bar background, 0 when none does and 2 when the check is
inconclusive. Run it after clicking an application and then an empty area of
the bar.

Launching a local build replaces the running bar; the VS Code launch
configurations stop and restart the installed service around it.
