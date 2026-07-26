# PRD: Lua Config Core & Session Ecosystem Integration

**Date:** 2026-07-18
**Status:** Draft
**Related:** `SCOPE.md`, `docs/roadmap.md` (Phase 4), `docs/ipc.md`, `docs/architecture.md`

## Problem Statement

Shale's config today is a flat string key-value store (`src/config.c`) driven
entirely by POSIX shell calling `shalec`, and keybinds are sourced from an
external `~/.config/sxhkd/sxhkdrc` via a separate `shale-hkd` daemon. This
works but caps out fast: binds, rules, effect profiles, and monitor profiles
are all "stringly" (`shalec rule -a Firefox desktop=^2 corner=0`), with no
loops, no data structures, and no reuse across similar entries. There is also
no defined story for what makes a freshly installed shale session usable
(autostart of a polkit agent, notification daemon, etc.), or for idle-driven
screen dim/lock/suspend — daily-driver-necessary behavior every comparable
compositor (sway, hyprland) has to solve.

This PRD defines a Lua configuration core, linked directly into the shale
compositor process, that becomes the primary way users configure binds,
rules, effect/animation profiles, monitor profiles, scoped config, autostart,
and idle policy — replacing the sxhkdrc/`shale-hkd` path entirely.

## SCOPE.md Amendment (prerequisite, must land before Phase 4 code)

`SCOPE.md`'s "Never" list currently reads: *"Plugin system, Lua or any
non-shell config runtime, any config file format that isn't a POSIX shell
script calling `shalec`."* This is superseded by explicit user decision on
2026-07-18. `SCOPE.md` must be edited (as its own change, ahead of/alongside
this PRD, following the file's own documented exception process) to:

- Remove Lua from the "Never" list.
- Add a dated entry to "Core" noting: Lua config core (binds/rules/profiles/
  autostart/idle policy), linked into shale, replacing sxhkdrc/`shale-hkd`
  entirely (not layered alongside it).
- Note that `shalerc`/direct `shalec` shell scripting remains fully
  supported as a live/runtime/scripting interface — this change is about
  the *declarative startup config* path, not a removal of the IPC/shell
  surface itself.

## Goals

1. Replace `shale-hkd` and sxhkdrc parsing with a Lua configuration core
   linked directly into the `shale` compositor binary.
2. Let users declare binds, rules, effect/animation profiles, easymotion
   config, scoped config, monitor profiles, autostart lists, and idle
   policy as Lua data structures and code (loops, conditionals, functions),
   evaluated at startup and reapplied live on `SIGUSR1`.
3. Ship a default `init.lua` so a fresh install is immediately usable
   without the user writing any config.
4. Define shale's autostart and idle (dim/lock/suspend) responsibilities so
   a full session (auth agent, notifications, screen lock) works day one,
   documenting (not building) the external pieces that don't belong in
   shale itself.
5. Keep the existing IPC/`shalec`/`shalerc` surface (`docs/ipc.md`) as the
   stable live/runtime interface — Lua is a startup/reload-time layer on
   top of it, not a replacement for it.

## Non-Goals (Out of Scope)

- Building a first-party polkit auth agent, notification daemon, or
  clipboard manager. Shale documents/recommends external tools
  (`hyprpolkitagent` for auth; any layer-shell notification daemon;
  `wl-clipboard`/cliphist-style tools for clipboard) and autostarts them via
  `autostart{}` — it does not implement them.
- A custom `xdg-desktop-portal` backend beyond the `xdg-desktop-portal-wlr`
  protocol support already scoped for Phase 6 (`docs/roadmap.md`).
- `shalec clipboard` / `shalec screenshot` convenience commands — unchanged,
  remain `SCOPE.md` later-stage items, not pulled forward by this PRD.
- systemd `--user` / `graphical-session.target` integration — considered and
  explicitly deferred; not in this PRD's scope.
- Any sxhkdrc back-compat or one-time conversion tooling — sxhkdrc support
  is dropped outright, not migrated.
- Sandboxing or restricting the Lua environment (no io/os stripping) — full
  stdlib access, matching the trust level of a shell script the user
  already runs as themselves.
- Multi-session / login-manager work beyond the existing Phase 7 `greetd`
  session file.
- Fractional scaling, touchpad gestures, non-BSP layouts — unaffected,
  remain `SCOPE.md` later-stage per existing entries.

## Functional Requirements

### A. Lua runtime & file structure

1. Shale MUST link LuaJIT via a vendored Meson wrap/subproject (matching
   the existing wlroots/scenefx subproject pattern), not a system
   pkg-config dependency.
2. Shale MUST look for `~/.config/shale/init.lua` (respecting `$XDG_CONFIG_HOME`)
   as the single entry point.
3. `init.lua` MUST be able to `require()` other `.lua` files in
   `~/.config/shale/` using ordinary Lua module semantics — no
   shale-specific include/import mechanism.
4. If no `init.lua` exists, shale MUST fall back to a built-in default
   `init.lua`, shipped/installed as a real file (e.g. `/etc/xdg/shale/init.lua`
   or package-data equivalent — exact install path is an implementation
   decision for the build system, not fixed by this PRD) containing a
   minimal usable bind set (terminal, kill, focus movement, desktop
   switching) and a documented `autostart{}` block referencing the
   recommended auth-agent/notification-daemon tools.
5. The Lua environment MUST expose the full Lua/LuaJIT standard library
   (`io`, `os`, etc.) with no sandboxing or function stripping.
6. `shale-hkd` and all sxhkdrc parsing code MUST be removed from the tree
   (not deprecated, not kept as a fallback).

### B. Lua API surface

7. Shale MUST expose these top-level Lua functions/tables, each mapping to
   an existing or new IPC subject area from `docs/ipc.md`:
   - `bind(combo, action_or_table)` — keybind registration, replacing
     `wm --bind`.
   - `rule(selector, opts_table)` — rule registration, replacing `rule -a`.
   - `config(key, value)` and/or `config{ key = value, ... }` — global
     config keys, replacing `config -set`.
   - `config_for(scope_selector, key, value)` (or table form) — scoped
     config (`config -m`/`config -d` equivalent).
   - `profile(kind, opts_table)` — effect/animation/easymotion profile
     definitions (`kind` one of `"easymotion"`, `"animation"`, or future
     profile kinds).
   - `monitor(identity_selector, opts_table)` — monitor identity profiles
     per `docs/ipc.md` §11 (position, mode, desktop ring, scoped config).
   - `autostart{ ... }` — list of commands to spawn once per session start
     (not re-run on `SIGUSR1` reload).
   - `idle{ { timeout = N, action = "dim"|"lock"|"suspend"|command_string }, ... }`
     — ordered idle policy (see section D).
8. `shale.monitors()` MUST be available during `init.lua` evaluation,
   returning the currently enumerated output list, to support
   identity-based per-monitor configuration.
9. Startup order MUST be: enumerate outputs → run `init.lua` (with
   `shale.monitors()` populated) → apply all resulting config/binds/rules/
   profiles/autostart in one batch.

### C. Reload semantics

10. `SIGUSR1` MUST re-run `init.lua` (and any `require()`d files) from
    scratch.
11. All state previously created by a Lua run (binds, rules, profiles,
    Lua-set config keys, monitor profiles) MUST be tracked as "Lua-owned."
    A reload MUST fully clear Lua-owned state and re-apply the fresh
    evaluation result (full-replace, not additive/diffed).
12. State set live via direct `shalec` calls (not originating from Lua)
    MUST NOT be touched by a Lua reload.
13. `autostart{}` MUST NOT re-run on `SIGUSR1` reload — it only fires once,
    at initial process startup.
14. If `init.lua` (or a required file) fails to parse or throws a runtime
    error during evaluation — at startup or on reload — the entire
    candidate config MUST be rejected (all-or-nothing). Shale MUST continue
    running on whichever config was last successfully applied (or the
    built-in default, if this was the first load and it also failed).
15. A rejected reload MUST emit a `config_reload_error` IPC event (new,
    added to `docs/ipc.md`'s event catalogue) carrying the Lua error
    message and line number, and MUST also log it to shale's normal
    stderr/log output.

### D. Idle policy

16. Shale MUST own `ext-idle-notify-v1` timers directly, configured via the
    `idle{}` table's ordered `{ timeout, action }` entries.
17. The `"dim"` action MUST be a shale-internal scene-wide darkening
    overlay requiring no external dependency or protocol.
18. `"lock"` and `"suspend"` actions (and any other string action) MUST be
    executed by shelling out to a user-configured command (e.g.
    `idle{ { timeout = 600, action = "hyprlock" } }`), the same spawn
    mechanism already used for `scratchpad.spawn_command`. Shale is not
    itself an `ext-session-lock-v1` client for this purpose.
19. Idle state transitions (entering dim, entering lock, entering suspend,
    and returning to active on input) MUST emit an `idle_state` IPC event
    (new, added to `docs/ipc.md`).

### E. Roadmap/docs updates (part of this PRD's deliverable, not just code)

20. `docs/roadmap.md` Phase 4 MUST be rewritten to describe: Lua VM
    integration, the full API surface (section B), reload semantics
    (section C), idle policy (section D), and the default `init.lua`
    deliverable — replacing all `shale-hkd`/sxhkdrc content. Phases 5-7
    MUST be checked for now-stale references to `shale-hkd`/sxhkdrc and
    updated (e.g. Phase 5's monitor profile deliverable already references
    "declared in `shalerc`" — MUST be corrected to reference `init.lua`'s
    `monitor()` function instead).
21. `docs/ipc.md` MUST gain: the `config_reload_error` and `idle_state`
    events, and a new section documenting how the Lua API's functions map
    to existing IPC subjects/verbs (so the frozen IPC spec and the Lua
    layer stay traceably in sync).
22. `docs/architecture.md` MUST document the Lua evaluation lifecycle
    (startup order, reload/full-replace model, Lua-owned vs.
    directly-`shalec`-set state) as an architectural invariant, same
    treatment as the existing BSP tree invariants.
23. SCOPE.md amendment (see prerequisite section above) MUST land as part
    of this work.

## Non-Functional Requirements

- **Startup cost:** `init.lua` evaluation (including a default-sized config
  with tens of binds/rules) MUST NOT add more than ~50ms to compositor
  startup on reference hardware — config eval is one-shot, not per-frame,
  so this is a generous bound, not a tight optimization target.
- **Reload atomicity:** a failed reload (requirement 14) MUST leave zero
  partially-applied binds/rules/config visible via `shalec` at any point —
  the old state or the new state, never a mix.
- **Crash isolation:** a Lua runtime error MUST NOT crash or hang the
  `shale` process, at startup or on reload (caught via `lua_pcall`/
  equivalent protected calls).
- **No new external runtime dependencies** beyond the vendored LuaJIT
  subproject — no libuv, no additional IPC brokers.

## User Workflows

**Fresh install, no config:**
1. User installs shale, logs in via `greetd`.
2. No `~/.config/shale/init.lua` exists.
3. Shale loads the built-in default `init.lua`.
4. Default binds (terminal, kill, focus movement, desktop switch) work
   immediately; default `autostart{}` spawns `hyprpolkitagent` and a
   documented notification daemon if installed.

**User customizes binds/rules:**
1. User copies the default `init.lua` to `~/.config/shale/init.lua` (or
   writes their own from `docs/architecture.md`'s Lua API reference).
2. User edits it — e.g. adds a loop generating `bind("super+" .. i, ...)`
   for desktops 1-9, or a table-driven `rule()` call per app class.
3. User sends `SIGUSR1` to shale (or restarts).
4. New binds/rules apply; old Lua-owned binds not present in the new file
   disappear; anything set live via `shalec` in the meantime is untouched.

**Broken config on reload:**
1. User edits `init.lua`, introduces a syntax error, sends `SIGUSR1`.
2. Shale rejects the candidate config wholesale, keeps running on the
   previous good state, emits `config_reload_error` (visible via
   `shalec subscribe config_reload_error` and shale's logs).
3. User fixes the typo, sends `SIGUSR1` again — new config applies cleanly.

**Idle → dim → lock → suspend:**
1. User is inactive for the first configured `idle{}` timeout.
2. Shale's internal dim overlay fades the screen.
3. At the next timeout, shale runs the configured lock command (e.g.
   `hyprlock`).
4. At the final timeout, shale runs the configured suspend command (e.g.
   `systemctl suspend`).
5. Any input at any stage returns to active state immediately and emits
   `idle_state`.

## Integration Points

- **`docs/ipc.md`**: new events `config_reload_error`, `idle_state`; new
  documentation section mapping Lua API → IPC subjects/verbs. Existing
  frozen command surface (`config`, `rule`, `wm --bind`, `monitor`, etc.)
  is the mechanism the Lua layer applies its results through, in-process
  (no socket round-trip, since it's the same process — requirement 9).
- **`src/config.c`**: existing flat key-value store remains the runtime
  representation `config()`/`config_for()` write into; no schema change
  required.
- **`src/keybind.c`**: existing bind table remains the runtime
  representation `bind()` writes into.
- **`ext-idle-notify-v1`** (Phase 6 protocol): consumed directly by the new
  idle policy engine (requirement 16), pulling this piece of Phase 6
  forward into Phase 4's dependency graph — flag for roadmap sequencing
  (see Open Questions).
- **External tools** (not shale's to build): `hyprpolkitagent` (documented
  default auth agent), any layer-shell notification daemon, `xdg-desktop-
  portal-wlr` (Phase 6, unchanged), `wl-clipboard`/cliphist-style tools —
  all invoked via `autostart{}`, none are shale dependencies at build time.

## Acceptance Criteria

1. Given no `~/.config/shale/init.lua`, when shale starts, then the
   built-in default binds are live and `shalec wm --binds` lists them.
2. Given a user `init.lua` with a `for` loop generating 9 desktop-switch
   binds, when shale starts, then all 9 binds are registered and reachable
   via `shalec wm --binds`.
3. Given a live shale session, when `init.lua` is edited to remove a
   previously-Lua-set bind and `SIGUSR1` is sent, then that bind no longer
   fires and is absent from `shalec wm --binds`.
4. Given a bind set live via `shalec wm --bind` (not from Lua), when
   `SIGUSR1` triggers a Lua reload, then that live bind is still present
   afterward.
5. Given an `init.lua` with a syntax error, when `SIGUSR1` is sent, then
   shale keeps running on the prior config, `shalec subscribe
   config_reload_error` receives one event with the error message/line,
   and no bind/rule/config state is partially applied.
6. Given a `monitor()` call keyed to a connected monitor's identity, when
   shale starts, then `query -M` reflects the position/mode/desktop-ring
   from that profile.
7. Given an `idle{}` table with dim/lock/suspend timeouts, when the
   configured input-idle duration elapses at each threshold, then the dim
   overlay appears, then the configured lock command runs, then the
   configured suspend command runs, each accompanied by an `idle_state`
   event.
8. Given any input event during an idle state, then shale returns to
   active immediately and emits `idle_state` reflecting the return.
9. `shale-hkd` binary and sxhkdrc parsing code are absent from the built
   tree (`meson.build` no longer references them); no test in
   `test/contract/` exercises sxhkdrc.
10. `docs/roadmap.md` Phase 4, `docs/ipc.md`, `docs/architecture.md`, and
    `SCOPE.md` are updated per requirements 20-23 before any Phase 4 code
    is merged.

## Open Questions

- **Idle policy pulls `ext-idle-notify-v1` from Phase 6 into Phase 4's
  dependency graph.** This PRD doesn't resolve whether Phase 4 now
  literally depends on part of Phase 6, or whether idle policy should be
  its own later phase after Phase 4's core (Lua VM + bind/rule/config)
  ships. Needs a decision before `docs/roadmap.md` Phase 4 is finalized.
- **Built-in default `init.lua` install path** (package data dir vs.
  compiled-in string constant) is left to implementation — needs a call
  during Phase 4 detailed design, not blocking this PRD.
- **Exact default bind set contents** (which keys, which terminal/launcher
  assumptions) not specified here — should be drafted alongside the
  default `init.lua` file itself, referencing what the current hardcoded
  Phase 2 binds and the real `0mega24/bspwm`-fork `sxhkdrc` already proved
  useful.
- **`profile()` interaction with existing `animation.profile` config key**:
  whether `profile("animation", {...})` fully replaces the flat
  `animation.profile`/`animation.curve` keys in `src/config.c`'s defaults
  table, or layers on top, needs to be settled during detailed design —
  flagged here so it isn't silently decided in code.
- **LuaJIT vs. wlroots/scenefx version pinning interactions** (subproject
  wrap version compatibility with the existing pinned wlroots/scenefx
  subprojects) should be verified early in Phase 4 implementation, not
  assumed.
