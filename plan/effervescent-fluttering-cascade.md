# Linux X11 Extras: App Exclusion + Gaming Mode (opt-in companion)

## Context

VietKi's Linux shell (`linux/src/{main.cpp,engine_ibus.cpp}`) is a pure IBus
engine — deliberately display-server-agnostic (only links `ibus-1.0`,
`glib-2.0`, `gobject-2.0`; see `CMakeLists.txt:127-137`). `docs/PHASE4.1.md` §7
dropped per-app exclusion from the Linux port because IBus doesn't reliably
expose which app is focused, though it notes X11 *can* detect this via
`_NET_ACTIVE_WINDOW`/`WM_CLASS` (best-effort) — just wasn't judged worth
building at the time. `docs/PHASE5.md` §J.4 separately sketched a Gaming Mode
for Linux built on the pre-4.1 X11 hook model (XRecord + XTest), flagged
experimental.

The user now wants both features, on the condition that the **currently
shipping `ibus-engine-vietki` binary must not be touched or put at risk**.
This plan adds them as a wholly separate, opt-in companion process so the
existing engine's build target, source, config file, and package are
byte-for-byte unchanged unless a user explicitly opts into the new piece.

A Plan-agent critique of this design (full transcript available) confirmed the
isolation strategy is sound but surfaced real runtime risks that this plan
folds in: GNOME's IBus panel indicator can desync from `set_global_engine`
calls made by a third process; Ubuntu 24.04+ defaults to a **Wayland** session
where the entire X11/XRecord/XTest mechanism is a no-op; and running the
exclusion watcher and the gaming hook as two independent processes creates a
double-composition race for games with a real IBus-aware chat widget. The
design below addresses each.

## Architecture

One new optional executable, **`vietki-x11-extras`**, with two independently
toggleable subsystems sharing one X11 connection and one focus tracker — not
two separate binaries — specifically to let the gaming subsystem reuse the
exclusion subsystem's "force IBus to English" mechanism and avoid the
double-composition race (see Milestone 2).

```
linux/x11-extras/
  main.cpp            entry point: connects X11 + IBus, runs the event loop,
                       exits cleanly (code 0) if no X11 display or if the
                       RECORD extension is unavailable — never crash-loops
  config_extras.h/.cpp load/save ~/.config/vietki/linux-extras.ini
  focus_tracker.h/.cpp shared _NET_ACTIVE_WINDOW / WM_CLASS watcher
                       (PropertyNotify on the root window, event-driven)
  ibus_switch.h/.cpp   wraps ibus_bus_set_global_engine_async, verifies the
                       target engine is actually preloaded first, tracks
                       "did we force this" so it never fights a manual switch
  exclusion.cpp        subsystem A: force-English for listed WM_CLASSes
  gaming_hook.cpp       subsystem B: XRecord observe + XTest inject/replay,
                       drives core Engine + GamingSession for listed apps
```

### Why one binary, not two
The critique flagged that a game with a real GTK/Qt chat widget will engage
IBus normally (through `ibus-engine-vietki`) at the same time an independent
XRecord-based gaming hook is also injecting via XTest into the same widget —
double-composition or duplicated characters. Sharing one process means the
gaming subsystem can call the exclusion subsystem's own
`ibus_switch::forceEnglish()`/`restore()` before/after a gaming session,
guaranteeing IBus can't compose in parallel, with no cross-process
coordination needed.

### Config isolation (why a separate file)
`engine_ibus.cpp`'s `saveCoreConfig()` (`linux/src/engine_ibus.cpp:112-126`)
truncates and rewrites `~/.config/vietki/config.ini` with only `[General]`
every time the user toggles Telex/VNI or VN/EN from the IBus panel menu.
Adding sections there would be silently destroyed on the next toggle. The new
features get their own file, `~/.config/vietki/linux-extras.ini`
(`[Exclusion]`, `[Gaming]` sections), read/written only by the new binary —
**zero changes to `engine_ibus.cpp`, `main.cpp`, or the existing config
format.**

### Build isolation (why the existing target is untouched)
A new CMake option, added as an additive block after the existing
`VIETKI_LINUX` section in `CMakeLists.txt`, default `OFF`:

```cmake
option(VIETKI_LINUX_X11_EXTRAS
    "Build the optional Linux X11 companion (app exclusion + gaming mode; X11/Xorg-session only, experimental)" OFF)
if(VIETKI_LINUX_X11_EXTRAS AND UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(IBUS REQUIRED ibus-1.0 glib-2.0 gobject-2.0)
    pkg_check_modules(X11EXTRAS REQUIRED x11 xtst)
    add_executable(vietki-x11-extras
        linux/x11-extras/main.cpp
        linux/x11-extras/config_extras.cpp
        linux/x11-extras/focus_tracker.cpp
        linux/x11-extras/ibus_switch.cpp
        linux/x11-extras/exclusion.cpp
        linux/x11-extras/gaming_hook.cpp
    )
    target_link_libraries(vietki-x11-extras PRIVATE vietki_core
        ${IBUS_LIBRARIES} ${X11EXTRAS_LIBRARIES})
    target_include_directories(vietki-x11-extras PRIVATE linux/x11-extras
        ${IBUS_INCLUDE_DIRS} ${X11EXTRAS_INCLUDE_DIRS})
endif()
```

This is purely additive; the existing `ibus-engine-vietki` target
(`CMakeLists.txt:127-137`) is not modified. `vietki_core` is already a clean
static library — no changes needed there either.

A brand-new script, `build-ubuntu-x11-extras.sh`, builds and packages this
opt-in target into a **separate** `.deb`
(`ibus-vietki-linux-extras_<version>_<arch>.deb`). `build-ubuntu.sh` itself is
**not edited** — it keeps producing exactly the same `ibus-vietki` package it
does today.

## Milestone 1 — Shared focus tracking + IBus switch helper

- `focus_tracker.cpp`: opens its own `Display*`, selects `PropertyNotify` on
  the root window, resolves `_NET_ACTIVE_WINDOW` → `WM_CLASS` on each change
  (with a `_NET_WM_PID` → `/proc/<pid>/comm` fallback for windows with empty/
  late `WM_CLASS`, per the critique's launch-race note). Exposes a callback
  `onActiveWindowChanged(wmClass)`.
- `ibus_switch.cpp`: opens its own `IBusBus*` (same pattern as
  `linux/src/main.cpp:61`, a separate connection from the engine process).
  Before ever switching, checks `gsettings get org.freedesktop.ibus.general
  preload-engines` for the configured "English" engine id (configurable,
  default `xkb:us::eng`) and disables itself with one log line if absent
  (fail closed, not silently broken — this was the critique's #1 finding).
  Exposes `forceEnglish()` / `restore()`, internally tracking whether *we*
  caused the last switch so a manual user switch is never fought.
- `config_extras.{h,cpp}`: parses `linux-extras.ini` — `[Exclusion]
  enabled=false`, `excludedWmClasses=...`; `[Gaming] enabled=false,
  apps=..., trigger=...`. Both features default OFF.
- `main.cpp`: at startup, try `XOpenDisplay(nullptr)`; if it fails (no X11 —
  the Ubuntu 24.04+ default Wayland session), log once and `exit(0)` — this
  must read as "nothing to do here," not a crash, so systemd never treats it
  as flapping.

## Milestone 2 — App exclusion (`exclusion.cpp`)

- Subscribes to the shared focus tracker. On transition into a WM_CLASS
  listed in `excludedWmClasses`, calls `ibus_switch::forceEnglish()`; on
  transition back out, calls `ibus_switch::restore()`. Only acts on
  transitions, never continuously enforces — a manual Super+Space by the user
  while inside an excluded app is left alone until the next focus change.
- Documented as **best-effort/experimental**, not a guaranteed mechanism:
  GNOME Shell's own `IBusManager` can leave its panel indicator showing the
  previous engine after an externally-triggered `set_global_engine` (a known
  class of upstream desync), so the top-bar label may not always match the
  actual active engine. This caveat goes in the README section, not buried in
  code comments.

## Milestone 3 — Gaming Mode (`gaming_hook.cpp`)

- Reuses the shared focus tracker: only arms when the focused WM_CLASS is in
  `[Gaming] apps=`.
- On becoming active for a listed app, calls the same
  `ibus_switch::forceEnglish()` used by exclusion (so IBus cannot also be
  composing in the same widget while XTest injection runs — closes the
  double-composition race identified in review) and calls `restore()` when
  focus leaves that app.
- Owns a private `vietki::Engine` + `vietki::GamingSession` (both already
  OS-independent, in `vietki_core` — no core changes). Mirrors
  `windows/src/hook.cpp:331-398`: match the trigger key, drive
  `onTriggerDown(isRepeat)` / `onTriggerUp()` / `onNonModifierKey()` /
  `onEnter()` / `onEscape()` / `onMouseDown()`, replay the physical trigger
  via `XTestFakeKeyEvent` for the double-trigger escape.
- Composition is delete+retype via `XTestFakeKeyEvent`/`XTestFakeButtonEvent`
  (no preedit channel outside IBus), matching the pre-4.1 X11 model
  `docs/README.md` used to describe. Because XRecord cannot swallow the
  original keystroke before it reaches the game (unlike the Windows/macOS
  hook), the first trigger key can leak — mitigated by sending an immediate
  XTest Backspace before replaying the composed syllable, and documented as a
  known, unavoidable limitation (`docs/PHASE5.md` §J.4/§L already anticipated
  this).
- **Hard precondition, stated prominently in the README and logged at
  startup, not just a footnote**: this subsystem only functions on an X11
  (Xorg) session. Ubuntu 24.04+ defaults to Wayland at login; on that default
  session `vietki-x11-extras` will detect no X11/XRecord support and exit
  cleanly, meaning Gaming Mode requires the user to deliberately pick "Ubuntu
  on Xorg" at the login screen.

## Milestone 4 — Packaging

- New script `build-ubuntu-x11-extras.sh` (mirrors `build-ubuntu.sh`'s
  structure but is a separate file): configures with
  `-DVIETKI_LINUX_X11_EXTRAS=ON`, builds `vietki-x11-extras`, and packages a
  **separate** Debian package `ibus-vietki-linux-extras` containing:
  - the binary, installed to `/usr/lib/ibus-vietki/vietki-x11-extras`;
  - a `systemd --user` unit, `vietki-extras.service`
    (`WantedBy=graphical-session.target`), installed to
    `/usr/lib/systemd/user/` — not an XDG `.desktop` autostart entry (systemd
    already auto-generates units from `.desktop` files; shipping both would
    double-start the process).
- `Recommends:`/`Suggests:` only on `ibus-vietki` (never `Depends:`) — the
  base package's install/upgrade path is completely unaffected.
- `postinst` does **not** auto-enable or auto-start the unit; it only runs
  `systemctl --user daemon-reload` best-effort. The user must explicitly run
  `systemctl --user enable --now vietki-extras.service` — nothing runs
  uninvited after a plain `apt install`.

## Milestone 5 — Docs

- Update `docs/PHASE4.1.md` §7 and `docs/PHASE5.md` §J.4 to point at this new
  opt-in companion instead of "not building this."
- Add a "Linux X11 Extras (experimental)" section to the top-level
  `README.md`: what it does, that it's a separate optional package, the
  Xorg-session-only precondition, the panel-indicator-desync caveat, and how
  to enable it (`systemctl --user enable --now vietki-extras.service`).

## Verification

- The existing regression net is unaffected and stays the safety check for
  the reused core: `cmake --build build --target vietki_tests && ctest
  --test-dir build --output-on-failure` (covers `GamingSession` and the
  engine — untouched by this work).
- Confirm isolation directly: `sh build-ubuntu.sh` before and after this work
  produces an identical `ibus-vietki_<version>_<arch>.deb` (same file list,
  same `ibus-engine-vietki` binary) — this is the concrete proof that the
  shipping engine was not put at risk.
- The new binary needs a real Ubuntu Xorg session to test end-to-end (XRecord/
  XTest/Xlib aren't available on this macOS dev machine): after building with
  `-DVIETKI_LINUX_X11_EXTRAS=ON` on an Ubuntu box, verify (a) it exits cleanly
  under a Wayland session, (b) exclusion switches the global engine when
  focusing/leaving a listed app (watch `ibus engine` output), (c) the gaming
  trigger arms/activates/replays correctly in a plain text editor first
  (matching the Windows test note in `docs/PHASE5.md` K.3: "test in Notepad
  simulating a game before a real game"), then in one real Xorg-session game.
- Any pure-logic pieces added (WM_CLASS matching, `linux-extras.ini` parsing)
  should get plain unit tests under `tests/` that don't require X11 libs, so
  at least that slice runs in the existing cross-platform test target.
