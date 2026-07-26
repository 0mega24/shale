# Plan: Lua Config Core & Session Ecosystem Integration

**Date:** 2026-07-18
**Source PRD:** `prd-lua-config-core.md`
**Related:** `SCOPE.md`, `docs/roadmap.md` (Phase 4), `docs/ipc.md`, `docs/architecture.md`

## Context

`shale` is a bspwm-shaped Wayland compositor built on wlroots + scenefx. Config
today is a flat key/value store (`src/config.c`) with no provenance tracking;
binds live in a `wl_list` (`src/keybind.c`); rules in another `wl_list`
(`src/rule.c`); animation profiles are a hardcoded C array indexed by a
compiled-in enum (`src/animation_profile.c`); monitor identity (EDID-keyed
profiles, `docs/ipc.md` §11) is fully unimplemented — `docs/ipc.md` documents
it, but `src/monitor.c` has no identity field at all. There is no SIGUSR1
handler anywhere in `main.c` today — "reload" as a concept doesn't exist
outside `wm -R`'s indiscriminate full reset.

Codebase exploration (this pass) established:

- **Build pattern**: `wlroots`/`scenefx` are `dependency(name, fallback:
  [subproject, subproject_dep_var])` with `[wrap-git]` + `[provide]` wrap
  files pinning a tag and declaring the pkg-config name they satisfy
  (`meson.build:21-25`, `subprojects/wlroots.wrap`,
  `subprojects/scenefx.wrap`). All logic except `main.c` compiles into
  `shale_lib` (a static lib); `main.c` alone becomes the `shale` executable;
  every unit test links only against `shale_lib_dep`
  (`test/meson.build:1-41`) — a new dependency added to `shale_deps` in
  `src/meson.build` propagates to every test automatically.
- **Config store** (`src/shale.h:295-303`, `src/config.c`): `struct
  shale_config_entry { char key[128]; char value[256]; wl_list link; }` in a
  flat `wl_list`. Scoping is a *key-naming convention*
  (`"monitor:<id>:<key>"`/`"desktop:<id>:<key>"`, `scoped_key`,
  `config.c:83-86`), not a separate store. Lookup order: desktop → monitor →
  global (`shale_config_get_for_desktop`, `config.c:133-145`). No provenance
  field.
- **Binds** (`src/keybind.c`, `shale.h:388-408`): `struct shale_binding` in a
  `wl_list` on `server->hkd.bindings`. `shale_bindings_add` replaces
  same-combo binds; `shale_bindings_remove_all` (bulk clear, `keybind.c:297`)
  already exists — used today only by `WM_RESTART`.
- **Rules** (`src/rule.c`, `shale.h:308-312`): `struct shale_rule` in a
  `wl_list`, monotonic index. `shale_rule_remove_all` (bulk clear,
  `rule.c:33`) already exists, same `WM_RESTART`-only usage.
- **Animation profiles** (`src/animation_profile.c:20-153`): `static const
  struct shale_anim_profile_def profiles[]`, indexed by a compiled-in `enum
  shale_anim_profile`. No runtime registration mechanism exists.
- **Monitor** (`src/monitor.c`, `shale.h` `struct shale_monitor`): sequential
  `id` + free-form `name`, no `make`/`model`/`serial` fields, no
  pending-profile storage. Greenfield work.
- **Spawn mechanism**: `src/scratchpad.c:206-213` does raw `fork()` +
  `setsid()` + `execl("/bin/sh", "sh", "-c", cmd, NULL)` +
  `shale_child_watch(server, pid)`, inline, not factored into a helper.
  `src/child.c` only tracks/reaps already-spawned children
  (`shale_child_watch`/`shale_child_reap`/`shale_child_terminate_all`) — it
  is not itself a spawn helper today.
- **IPC handler shape** (`src/ipc/dispatch.c`): `static struct ipc_response
  exec_<subject>(server, cmd)` returning `resp_ok()`/`resp_err()`. Events are
  a flat `enum shale_event_type` (`shale.h:317-334`) + one fixed-shape
  `struct shale_event` (`shale.h:337-350`) with generic fields reused across
  event kinds (`str_val[64]` too small for a Lua traceback).
- **Test harness**: hand-rolled, no external framework. Unit tests use a
  `CHECK(cond)` macro (`test_selector.c:9-14`) building in-memory
  `shale_server` fixtures with no live Wayland session. Contract tests
  (`test/contract/*.sh`) are sourced shell fragments driving a real headless
  `shale`/`shalec` pair, call-and-assert style, restoring any state they
  mutate (`test/contract/config.sh`).
- **`docs/architecture.md`** style: `##` headers, bolded-name bullets, each
  with mechanism + `docs/ipc.md` cross-reference (e.g. "**Monitor identity is
  EDID-keyed, not connector-keyed.**").

## Requirements

Numbering preserves PRD priorities (all are MUST unless noted). See PRD for
full text; summarized here with plan-specific resolutions from the
clarifying-question rounds.

1. SCOPE.md amendment lands first, as its own commit (PRD prerequisite
   section): remove Lua from "Never", add dated Core entry, note
   `shalerc`/`shalec` remain the live/runtime surface.
2. LuaJIT vendored via meson wrap, `dependency('luajit', fallback:
   ['luajit', 'luajit_dep'])` — matches the existing wlroots/scenefx
   `dependency()`-with-fallback style (decision: consistency over
   pkg-config-avoidance paranoia; no system `luajit.pc` is expected to exist
   on target systems in practice).
3. `~/.config/shale/init.lua` (respecting `$XDG_CONFIG_HOME`) is the entry
   point; ordinary `require()` semantics for other `.lua` files in that
   directory.
4. No sandboxing — full stdlib (`io`, `os`, etc.).
5. `shale-hkd` and sxhkdrc parsing removed from the tree outright.
6. Lua API surface: `bind()`, `rule()`, `config()`/`config{}`,
   `config_for()`, `profile()`, `monitor()`, `autostart{}`, `idle{}`,
   `shale.monitors()`.
7. Startup order: enumerate outputs → run `init.lua` → apply all results in
   one batch.
8. SIGUSR1 re-runs `init.lua` from scratch; full-replace of Lua-owned state
   only; live-`shalec`-set state untouched; `autostart{}` never re-runs;
   parse/runtime errors reject the whole candidate config, keep last-good
   state, emit `config_reload_error` (IPC event + stderr log).
9. Idle policy: shale owns `ext-idle-notify-v1` timers directly; `"dim"` is
   an internal scene-wide overlay; `"lock"`/`"suspend"`/any other string
   shell out via the same spawn mechanism as `scratchpad.spawn_command`;
   transitions emit `idle_state`. **Decision: build now**, pulling
   `ext-idle-notify-v1` forward out of Phase 6 into this work (user
   confirmed pulling the protocol forward rather than deferring).
10. Monitor identity: EDID `make`/`model`/`serial` capture, identity
    selector, pending-profile-on-connect. **Decision: build the full
    subsystem now** (greenfield — not deferred), since `monitor()`/
    `shale.monitors()` are meaningless without it.
11. Provenance tracking: **add an origin field** (`bool from_lua` or
    equivalent) directly to `shale_config_entry`, `shale_binding`,
    `shale_rule` (user-selected option), not a separate side-table.
12. Animation profiles: **new named-profile table**, seeded from the 6
    existing built-ins, Lua `profile("animation", {name=..., ...})` can
    override a built-in by name or add a new one; `animation.profile`
    config key resolves against this table instead of the fixed enum.
13. `docs/roadmap.md` Phase 4, `docs/ipc.md`, `docs/architecture.md`,
    `SCOPE.md` updates are deliverables of this work, not deferred
    documentation.
14. Default `init.lua`: **installed file** at `/etc/xdg/shale/init.lua`
    (via meson `install_data`), with a concrete pinned default bind set
    (below), not a compiled-in string constant.
15. Default terminal: **foot** (`super+Return` spawns `foot`).
16. `config_reload_error` payload: **widen the event struct** — add a
    dedicated `char lua_error[512]` field to `struct shale_event`, used only
    by this event, rather than truncating into `str_val[64]`.
17. Testing: **full coverage** — a unit test per Lua API function
    (`test/test_lua_config.c`) and a contract test per PRD acceptance
    criterion (`test/contract/lua_config.sh`).

Out of scope (per PRD Non-Goals, unchanged): first-party polkit/notification/
clipboard daemons, custom `xdg-desktop-portal` backend, `shalec
clipboard`/`screenshot`, systemd `--user` integration, sxhkdrc migration
tooling, Lua sandboxing, multi-session/login-manager work beyond `greetd`,
fractional scaling/touchpad gestures/non-BSP layouts.

## Approach

**Staged implementation** (user-selected), three stages, each with its own
exit test in the roadmap style:

- **Stage 4a — Lua VM core**: LuaJIT wrap, `init.lua` loading/`require()`,
  `bind()`/`rule()`/`config()`/`config_for()`, provenance tagging, SIGUSR1
  full-replace reload, `config_reload_error`, crash isolation. This is the
  smallest slice that makes `shale-hkd`/sxhkdrc removal safe to do in the
  same stage (nothing else depends on sxhkdrc once binds/rules move to
  Lua), so sxhkdrc removal happens in 4a, not deferred.
- **Stage 4b — profile()/monitor()/autostart{}**: named animation-profile
  table, EDID identity + pending-profile subsystem, `shale.monitors()`,
  autostart-once-at-startup.
- **Stage 4c — idle{}**: `ext-idle-notify-v1` consumption, dim overlay,
  lock/suspend spawn, `idle_state` event.

Rationale: 4a is independently shippable and de-risks the highest-uncertainty
piece (reload/provenance semantics, crash isolation) before building profile/
monitor/idle on top of it. 4b and 4c are both greenfield subsystems
(monitor identity, idle timers) that don't block each other and can be
built/tested in either order, but idle is sequenced last since it pulls in
a Phase 6 protocol and is the most self-contained of the three (doesn't
change the Lua-owned-state-tracking model at all — it's pure new IPC/timer
code plus one new Lua table).

Alternative considered: one combined pass. Rejected per user's staging
choice — a single PR covering VM+reload+EDID+idle-protocol-pulled-forward
is large enough that per-stage exit tests materially reduce risk of a
broken intermediate state.

## Style Guide Notes

No `~/repos/STYLEGUIDE.md` exists for this repo (checked, permission denied
at the path and not present in the shale tree), and no `AGENTS.md` exists in
`/data/omega24/projects/shale` either. Style is derived from the existing
codebase instead:

- Match existing struct/function naming: `shale_<noun>_<verb>` (e.g.
  `shale_config_set`, `shale_bindings_add`, `shale_rule_add`). New Lua-facing
  functions should follow: `shale_lua_init`, `shale_lua_reload`,
  `shale_lua_eval_bind`, etc.
- IPC handlers follow the `exec_<subject>` / `resp_ok()`/`resp_err()`
  pattern in `src/ipc/dispatch.c` exactly — new `config_reload_error`/
  `idle_state` emission should reuse `emit_node_event`-style wrapper
  helpers, not ad hoc `shale_ipc_emit` calls scattered around.
- Spawn logic: extract `scratchpad.c`'s inline fork/setsid/execl block into
  a shared helper (new function in `src/child.c`, since that file already
  owns the process-lifecycle domain) — `autostart{}`, idle `lock`/
  `suspend`, and the existing `scratchpad.spawn_command` should all call
  the same `shale_spawn_command(server, const char *cmd)`.
- Bulk-clear precedent: `shale_bindings_remove_all`/`shale_rule_remove_all`
  already exist and are used by `WM_RESTART` — the new Lua-owned-only clear
  variants should sit next to them in the same files
  (`keybind.c`/`rule.c`), not in a new Lua-specific file, to keep the
  data-owning module in control of its own invariants.
- Test style: `CHECK(cond)` macro, `failures` counter, plain `main()`
  sequencing test functions — `test_lua_config.c` copies this shape exactly
  from `test_selector.c`.
- `docs/architecture.md` invariant-bullet style (bolded name, mechanism,
  cross-reference) is the template for the new "Lua evaluation lifecycle"
  section.

## Detailed Implementation Steps

### Stage 4a — Lua VM core, binds/rules/config, reload

**1. `SCOPE.md` amendment** (own commit, ahead of code)
- Remove the "Plugin system, Lua or any non-shell config runtime..." line
  from "Never".
- Add a dated (2026-07-18) entry to "Core": "Lua config core (binds/rules/
  profiles/autostart/idle policy), linked into shale, replacing
  sxhkdrc/`shale-hkd` entirely."
- Add a note that `shalerc`/direct `shalec` scripting remains the live/
  runtime interface, unaffected.

**2. LuaJIT subproject wiring**
- `subprojects/luajit.wrap`: `[wrap-git]` pointing at LuaJIT upstream (or a
  meson-friendly fork/mirror — LuaJIT's own build is Makefile-based;
  investigate whether a meson-wrapped LuaJIT project already exists
  community-side to reuse, matching the wlroots/scenefx precedent of
  wrapping upstream projects as-is rather than hand-rolling a meson port).
  `[provide] dependency_names = luajit`.
- `meson.build`: add `luajit = dependency('luajit', fallback: ['luajit',
  'luajit_dep'])` alongside the existing `wlroots`/`scenefx` lines
  (`meson.build:21-25`), add `luajit` to `shale_deps` in `src/meson.build`.
- No `meson_options.txt` exists yet; none needed for this — Lua has no
  build-time toggle per requirement 4 (no sandboxing option to expose).

**3. `src/config_lua.c` (new) — Lua VM lifecycle**
- `shale_lua_init(server)`: create `lua_State*`, stash on `server` (new
  field `struct lua_State *L` in `shale_server`, `shale.h`).
- `shale_lua_register_api(L, server)`: register `bind`, `rule`, `config`,
  `config_for`, `profile`, `monitor`, `autostart`, `idle`, and the `shale`
  table (`shale.monitors()`) as C functions via `lua_pushcfunction` +
  `lua_setglobal`/nested table, following LuaJIT's standard C-API
  registration pattern (no existing shale precedent to match — this is the
  first embedded-language integration in the tree).
- `shale_lua_load(server, path, err, errlen)`: resolve
  `$XDG_CONFIG_HOME/shale/init.lua` (default `~/.config/shale/init.lua`),
  fall back to `/etc/xdg/shale/init.lua` if absent; `luaL_loadfile` +
  `lua_pcall` wrapped so any load/runtime error is caught, formatted into
  `err`/`errlen` (message + `luaL_where`-derived line number), and returns a
  status code rather than propagating a Lua panic into the compositor
  (satisfies requirement/NFR "Crash isolation").
- Batching (requirement 7/NFR "Reload atomicity"): the registered `bind()`/
  `rule()`/`config()`/etc. C functions **do not** call
  `shale_bindings_add`/`shale_rule_add`/`shale_config_set` directly during
  evaluation. Instead they append to a staging structure (e.g. `struct
  shale_lua_pending { wl_list binds; wl_list rules; wl_list config_entries;
  ...; }`) built up during one `lua_pcall` of the whole `init.lua`. Only
  after the full script evaluates without error does
  `shale_lua_apply_pending(server, &pending)` clear prior Lua-owned state
  and apply the new staged state in one pass — this is what makes a
  mid-script error leave zero partially-applied state (NFR requirement),
  since nothing touches the live stores until the whole script has
  succeeded.

**4. Provenance field additions**
- `shale.h`: add `bool from_lua` to `struct shale_config_entry`, `struct
  shale_binding`, `struct shale_rule`.
- `src/config.c`: `shale_config_set`/`_for_monitor`/`_for_desktop` gain a
  `bool from_lua` parameter (or a `_lua` suffixed variant) so
  `shale_lua_apply_pending` can mark entries; existing `shalec`-driven call
  sites in `src/ipc/dispatch.c` pass `false`.
- `src/keybind.c` / `src/rule.c`: same pattern for `shale_bindings_add`/
  `shale_rule_add`.
- New bulk-clear-by-origin functions next to the existing bulk-clear
  functions: `shale_config_clear_lua_owned(server)` (walks the flat list,
  removes entries with `from_lua == true`), `shale_bindings_remove_lua_owned`
  (`keybind.c`, next to `shale_bindings_remove_all` at line 297),
  `shale_rule_remove_lua_owned` (`rule.c`, next to `shale_rule_remove_all`
  at line 33).

**5. SIGUSR1 handler**
- `src/main.c`: register via `wl_event_loop_add_signal(SIGUSR1, ...)`,
  matching the existing `SIGCHLD`/`SIGTERM` pattern (`main.c:94-99`).
- Handler calls `shale_lua_reload(server)`: load+eval into a fresh
  `shale_lua_pending` (per step 3); on success, clear-lua-owned +
  apply-pending + trigger the same relayout/effects-reapply `WM_RESTART`
  already does; on failure, leave all live state untouched, emit
  `config_reload_error` (step 7), log to stderr.
- First-load-at-startup failure case: if `init.lua` fails to parse on the
  very first load (no prior "last good" state exists), fall back to the
  built-in default `init.lua` (`/etc/xdg/shale/init.lua`) per requirement
  14; if *that* also fails, shale continues with no Lua-owned config at all
  (compiled-in `defaults[]` table from `config.c:12-71` still applies,
  since that's independent of Lua).

**6. `bind()`/`rule()`/`config()`/`config_for()` Lua bindings**
- `bind(combo, action_or_table)`: accepts either a string (shell command,
  same shape as `wm --bind COMBO -- CMD`) or a table (structured, if the
  API wants richer future extension — for v1, string form is sufficient
  and matches PRD wording "replacing `wm --bind`"). Stages into
  `pending.binds`.
- `rule(selector, opts_table)`: iterate the Lua table's key/value pairs,
  build the same `options` string format `shale_rule_add` already expects
  (space-separated `key=value`), stage into `pending.rules`.
- `config(key, value)` and `config{key=value,...}`: detect single-string
  vs. table argument via `lua_type`, stage into `pending.config_entries`.
- `config_for(scope_selector, key, value)`: resolve `scope_selector`
  against currently-known monitors/desktops using the **same resolution
  logic** `src/ipc/selector.c`'s `ipc_selector_resolve_monitor`/`_desktop`
  already implement (do not duplicate selector parsing — factor the
  resolve-by-name/identity call so both IPC and Lua call the same
  function).

**7. `config_reload_error` / `idle_state` event plumbing**
- `shale.h`: append `EVENT_CONFIG_RELOAD_ERROR`, `EVENT_IDLE_STATE` to
  `enum shale_event_type` before `SHALE_EVENT_TYPE_COUNT`; add a dedicated
  `char lua_error[512]` field to `struct shale_event` (used only by
  `config_reload_error`).
- Add both names to `ipc_event_type_name`'s switch and to `is_event_type_word`
  in `src/ipc/parse.c` (the subscribable-event-name whitelist).
- `docs/ipc.md` §6 event catalogue gains both events' terse + JSON shapes.

**8. `shale-hkd`/sxhkdrc removal**
- Delete `shale-hkd/` directory entirely (per `docs/audit.md`'s prior KEEP
  classification — now superseded; this PRD explicitly drops it).
- Remove `shale-hkd` from `meson.build` (top-level subdir/executable
  registration) and any `test/contract/*.sh` fragments exercising sxhkdrc.
- Update `docs/audit.md`'s `shale-hkd/`/`expand.c` rows to reflect removal
  (historical record, not silently deleted — add a note referencing this
  PRD as the reason, consistent with the file's own stated practice of
  recording *why* something moved).

### Stage 4b — profile()/monitor()/autostart{}

**9. Named animation-profile table**
- `src/animation_profile.c`: replace the fixed `profiles[]` C array lookup
  with a runtime `wl_list`/hash-keyed-by-name table, seeded at
  `shale_animation_profile_init(server)` from the existing 6 built-in
  definitions (verbatim values, same struct shape).
- `profile("animation", {name=..., open={...}, close={...}, ...})` Lua
  binding: if `name` matches an existing entry, overwrite its fields
  (override semantics, per user's clarifying-question decision); else
  insert a new named profile.
- `animation.profile` config key resolution (`animation_profile.c:203-205`
  area) changes from `shale_anim_profile_parse(name)` (enum lookup) to a
  table lookup by name string; unknown names fall back to `"default"`
  (preserve current UX of "silently sane" over "config error").
- This table is **not** provenance-tagged/reload-cleared the same way as
  binds/rules/config — Lua-defined profiles are additive/overriding
  data, not something a reload needs to diff against live IPC state (no
  IPC surface sets animation profiles today), so a reload simply
  re-seeds from built-ins and re-applies whatever the fresh `init.lua`
  run's `profile()` calls declare (same full-replace model, simpler
  because there's no "live-set" counterpart to preserve).

**10. Monitor EDID identity subsystem**
- `shale.h`: add `char make[64]`, `char model[64]`, `char serial[64]` to
  `struct shale_monitor`.
- `src/output.c` (or wherever `wlr_output` binds happen —
  `shale_monitor_bind_output`, `monitor.c:77-94`): populate identity from
  `wlr_output`'s `make`/`model`/`serial` fields; fall back to
  `"unknown:unknown:<connector-name>"` per `docs/ipc.md` §11 when EDID
  fields are empty.
- New pending-profile store: `struct shale_monitor_profile { char
  identity[192]; /* staged position/mode/desktop-ring/scoped-config
  commands */ wl_list link; }` on `server`, keyed by the
  `make:model:serial` identity string.
- On output connect (`shale_monitor_bind_output` or its caller), after
  identity is populated: look up any pending profile matching this
  identity and apply it (position/mode/desktop ring/scoped config) before
  first relayout, per requirement 8/PRD §11 semantics.
- IPC selector grammar (`src/ipc/selector.c`): extend monitor selector
  resolution to accept `<MAKE>:<MODEL>:<SERIAL>` form (docs/ipc.md §4
  already specifies the grammar; this is the first real implementation of
  it) — targeting a not-yet-connected identity stores into the new
  pending-profile list instead of erroring.
- `query -M` (`src/ipc/query.c`): add the `"identity"` object to the
  monitor JSON shape per `docs/ipc.md` §6's documented (but currently
  unimplemented) example.
- `monitor()` Lua binding: same shape as `config_for`, resolves/targets by
  identity selector, stages into `pending.monitor_profiles`, applied via
  the same apply-on-connect path so Lua-declared and `shalec`-declared
  monitor profiles share one mechanism (Lua's `monitor()` calls literally
  are pending-profile writes, same as a `shalec monitor "MAKE:MODEL:SERIAL"
  ...` from `shalerc` would produce).
- `shale.monitors()`: walk `server->mon_head`/`->next` (already-connected
  monitors), return a Lua table of `{name, connector, identity={make,
  model, serial}, rectangle={...}}` per monitor — available during
  `init.lua` evaluation per requirement 8, since output enumeration
  happens before `shale_lua_load` per the startup-order requirement.

**11. `autostart{}`**
- `src/child.c`: extract `scratchpad.c:206-213`'s inline
  fork/setsid/execl block into `pid_t shale_spawn_command(struct
  shale_server *server, const char *cmd)` (fork+setsid+execl+
  `shale_child_watch`, returns child pid or -1). Update
  `scratchpad.c` to call this instead of its inline block.
- `autostart{ "cmd1", "cmd2", ... }` Lua binding: stages into
  `pending.autostart_commands` **only during the first load** (a flag on
  `server`, e.g. `bool lua_ever_loaded`, gates this — subsequent
  `shale_lua_reload` calls skip populating `pending.autostart_commands`
  entirely, satisfying requirement "autostart{} MUST NOT re-run on
  SIGUSR1").
- `shale_lua_apply_pending`: after binds/rules/config/monitor profiles
  apply, iterate `pending.autostart_commands` (first load only) calling
  `shale_spawn_command` for each.
- Default `init.lua`'s `autostart{}` block documents (per requirement 4)
  `hyprpolkitagent` and a placeholder comment for a notification daemon —
  commands are attempted unconditionally; a missing binary just fails
  that one `execl` (child exits 1, reaped normally by
  `shale_child_reap`), consistent with shale not validating tool presence
  today anywhere else.

### Stage 4c — idle{}

**12. `ext-idle-notify-v1` consumption**
- New `src/idle.c`: bind the protocol, create one `wlr_idle_notifier_v1`
  timer per configured `idle{}` entry (ordered by ascending `timeout`),
  matching the pattern other protocol-wiring files use
  (`output_management.c` is the closest existing precedent for "wire a
  wlroots protocol, react to its listener callbacks").
- On each timer firing in order: dim → lock → suspend, each transition
  calling `shale_spawn_command` for string actions (`"lock"`/`"suspend"`/
  arbitrary command strings) or triggering the internal dim overlay for
  `"dim"`.
- Any input event (`wlr_idle_notifier_v1`'s activity signal, already
  fired by wlroots on real input) resets to active state immediately;
  hook into the existing input-handling path in `src/input.c` /
  `src/seat.c` to call `shale_idle_reset(server)`.
- Each transition emits `idle_state` (step 7's event) with the new state
  name.

**13. Dim overlay**
- Scene-wide darkening: an `fx_scene_rect`-style full-output overlay node
  (semi-transparent black) created lazily on first dim, shown/hidden via
  scenefx opacity setters — same mechanism class as existing effect
  application (`docs/ipc.md` §9), not a new shader (per SCOPE.md "Never").
- No external protocol/dependency required, per requirement 17.

**14. `idle{}` Lua binding**
- `idle{ {timeout=N, action="dim"|"lock"|"suspend"|cmd}, ... }`: stages an
  ordered list into `pending.idle_policy`; `shale_lua_apply_pending`
  replaces the live timer set (tear down old `wlr_idle_notifier_v1`
  timers, create new ones from the fresh list) — full-replace, same model
  as binds/rules/config.

### Documentation (all stages — land alongside the code that implements them, not as a final catch-up commit)

**15. `docs/roadmap.md`**: rewrite Phase 4 to describe the Lua VM
integration, full API surface, reload semantics, idle policy, default
`init.lua` deliverable — remove all `shale-hkd`/sxhkdrc content. Check
Phases 5-7 for stale references (Phase 5's "declared in `shalerc`" for
monitor profiles → correct to reference `init.lua`'s `monitor()`).

**16. `docs/ipc.md`**: add `config_reload_error`/`idle_state` to the event
catalogue (§6); add a new section mapping the Lua API's functions to
existing IPC subjects/verbs; fill in the `query -M` `"identity"` field and
`<MAKE>:<MODEL>:<SERIAL>` selector grammar as now-real (not just
documented-ahead) behavior.

**17. `docs/architecture.md`**: new "Lua evaluation lifecycle" section
(bolded-bullet style matching existing invariants): startup order,
full-replace reload model, Lua-owned vs. directly-`shalec`-set state
(the `from_lua` field), crash isolation via `lua_pcall`. Update the module
map to remove `shale-hkd/`, add `src/config_lua.c`/`src/idle.c`.

**18. `SCOPE.md`**: covered in step 1, lands first.

### Default `init.lua` contents (concrete, per user's "pin now" decision)

```lua
bind("super+Return", "foot")
bind("super+q", function() end) -- placeholder for node -c, wired via C bind() impl
bind("super+shift+q", "node -k")
bind("super+h", "node -f west")
bind("super+j", "node -f south")
bind("super+k", "node -f north")
bind("super+l", "node -f east")
for i = 1, 9 do
  bind("super+" .. i, "desktop -f " .. i)
end

autostart {
  "hyprpolkitagent",
  -- "mako", -- or your preferred layer-shell notification daemon
}
```

(Exact `bind()` argument shape — string command vs. requiring a `node`/`wm`
subject prefix — is finalized during Stage 4a implementation against
whatever `bind()`'s C binding actually expects; the above is illustrative of
the *categories*: terminal, kill, focus movement, desktop switch, per PRD
requirement 4.)

## Testing Strategy

**Unit tests** (`test/test_lua_config.c`, new — registered in
`test/meson.build` next to `test_bindings_exe`/`test_child_exe`, linking
`shale_lib_dep`, `CHECK()`-macro style per `test_selector.c`):

- Load a minimal Lua string via `luaL_loadstring` (not a real file) into a
  fixture `shale_server`, call each of `bind()`, `rule()`, `config()`,
  `config_for()`, `profile()`, `monitor()`, `autostart{}`, `idle{}`
  individually; assert the resulting staged/applied state.
- Reload semantics: apply one `init.lua`, then a second with a bind
  removed — assert the removed bind is gone and `from_lua` bindings are
  the only ones cleared (seed one non-Lua bind via
  `shale_bindings_add(..., from_lua=false)` first, assert it survives).
- Crash isolation: feed a syntactically broken Lua string, assert
  `shale_lua_load` returns an error status and does not mutate any live
  store.
- `autostart{}` not re-running: call `shale_lua_reload` twice, assert
  `shale_spawn_command`/`shale_child_watch` (mockable via a counter) fires
  only once.
- Named animation-profile override: `profile("animation", {name="appear",
  ...})` then assert the named-profile table's "appear" entry reflects the
  override, and an unknown name inserts a new entry.
- Monitor identity: seed a `shale_monitor` with a known identity, target it
  with `monitor()` while *disconnected* (pending-profile path), then
  "connect" it in the fixture and assert the profile applied.

**Contract tests** (`test/contract/lua_config.sh`, new — sourced fragment
per the `config.sh` pattern, real headless `shale`/`shalec`), one per PRD
acceptance criterion:

1. No `init.lua` present → built-in default binds live, `shalec wm --binds`
   lists them.
2. `init.lua` with a `for` loop generating 9 desktop binds → all 9 present
   in `shalec wm --binds`.
3. Edit `init.lua` to drop a bind, `SIGUSR1` → bind gone from `shalec wm
   --binds`.
4. A bind set live via `shalec wm --bind` survives a `SIGUSR1` reload.
5. Syntax-error `init.lua`, `SIGUSR1` → prior config still live, `shalec
   subscribe config_reload_error` receives one event with message/line,
   no partial state (assert via a snapshot of `wm --binds`/`rule -l`/
   `config` before and after, byte-identical).
6. `monitor()` keyed to a connected monitor's identity → `query -M`
   reflects position/mode/desktop-ring from that profile.
7. `idle{}` with dim/lock/suspend timeouts → each threshold fires the
   expected action + `idle_state` event, in order (requires a short test
   timeout configuration and either real idle simulation or an IPC test
   hook to fast-forward the idle clock — flag as an open risk below).
8. Any input during an idle state → immediate return to active +
   `idle_state` reflecting the return.
9. `shale-hkd` binary/sxhkdrc parsing absent from the built tree — grep
   `meson.build`/built artifacts, assert no `test/contract/` fragment
   exercises sxhkdrc.
10. `docs/roadmap.md`/`docs/ipc.md`/`docs/architecture.md`/`SCOPE.md`
    updated — this is a doc-review gate, not a runtime test; verify as
    part of PR review checklist, not an automated contract test.

## Risks & Open Questions

- **LuaJIT meson wrap availability**: LuaJIT upstream builds via a
  hand-rolled Makefile, not meson. Need to verify during Stage 4a whether
  a maintained meson-wrapped LuaJIT fork/subproject exists to point
  `luajit.wrap` at (mirroring how `wlroots`/`scenefx` wrap *their own*
  native meson build) — if none exists, this plan may need a
  `meson.build` written from scratch for the vendored LuaJIT source tree,
  which is a materially bigger lift than "add a wrap file." Flagged as the
  single highest-uncertainty item in Stage 4a; verify first, before
  writing any Lua API code.
- **Idle contract test #7 (dim/lock/suspend timing)**: driving real wall-
  clock idle timeouts in a contract test is slow/flaky. Consider a
  config-injectable idle-clock test hook (e.g. an undocumented `shalec`
  debug verb to fast-forward the idle timer) purely for test purposes —
  needs a design decision during Stage 4c, not blocking Stage 4a/4b.
- **`bind()` argument shape**: PRD says `bind(combo, action_or_table)` but
  doesn't fully pin whether the action is a raw shell command string
  (matching `wm --bind COMBO -- CMD`) or a Lua function/table calling back
  into IPC subjects directly. This plan assumes string-command form for v1
  (simplest, matches existing `wm --bind` semantics exactly); a Lua-
  function action type is a natural future extension, not required by any
  PRD acceptance criterion.
- **Animation-profile reload interaction**: since Lua-defined profiles
  aren't provenance-tracked the same way as binds/rules/config (see step
  9's note), a `shalec`-only workflow that never touches Lua still gets a
  full built-in profile table for free at startup — confirmed harmless
  since no IPC command exists today to define a *new* named profile
  outside Lua, so there's no live state to accidentally clobber.
- **Monitor EDID + idle protocol both being greenfield in the same PRD**:
  this roughly doubles the surface area vs. a "pure Lua wiring" PRD. The
  staged approach (4a/4b/4c) is the main mitigation; if Stage 4a reveals
  the LuaJIT wrap issue above is a large lift, consider re-splitting 4b/4c
  into their own separate PRDs/plans rather than force-fitting them into
  this document's stages.
