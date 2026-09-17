# Configuration and feature reference

This is the inventory of Shale's user-facing control surface as implemented in
the current source tree. It pulls together the Lua API, IPC commands, runtime
configuration keys, rules, events, and feature status that were previously
spread across `src/`, `docs/ipc.md`, `SCOPE.md`, and the roadmap.

`docs/ipc.md` remains the normative wire contract. This document is a
discoverability reference: when it disagrees with the implementation, fix this
document; when the IPC implementation disagrees with `docs/ipc.md`, fix the
implementation or amend the protocol specification explicitly.

## Configuration layers and precedence

Shale has several distinct kinds of configuration. They do not all have the
same lifetime or precedence.

| Layer | Interface | Lifetime and ownership |
| --- | --- | --- |
| Runtime defaults | `src/config.c` and built-in bindings | Created on startup and recreated by `wm -r` |
| Startup fallback | built-in `init.lua` | Evaluated only when no user/system Lua config loads; not rerun by `wm -r` |
| Animation defaults | built-in named profiles | Created on startup and restored before each successful Lua profile apply |
| Persistent policy | `~/.config/shale/init.lua` | Evaluated at startup; Lua-owned state is atomically replaced by `SIGUSR1` reload |
| Runtime configuration | `shalec config ...` | Immediate, IPC-owned, and preserved across Lua reload |
| Scoped configuration | `config_for()` or `config -m/-d` | Desktop → monitor → role → global lookup where a desktop context exists |
| Window/layer rules | `rule()` or `shalec rule ...` | Override placement, state, flags, and effects for matching surfaces |
| Animation profiles | `profile()` | Named per-kind track definitions selected by config, rules, or layer namespace |
| Output profiles | `monitor()` or identity-targeted IPC | EDID-identity keyed; reapplied on reload or reconnect |
| Bindings | `bind()` or `wm --bind` | Lua-owned bindings are replaced on reload; IPC-owned bindings survive it |
| Session policy | `autostart()`, `idle()`, `role()`, `group()` | Autostart runs once; idle, roles, and groups are rebuilt from Lua policy |

For effect and layout settings consumed in a desktop context, lookup is:

```text
desktop override -> monitor override -> monitor-role override -> global value
```

IPC exposes global, live-monitor, and live-desktop config. Lua additionally
supports role names and disconnected monitor identities through `config_for()`.
`xwayland.enabled` is global-only.

## Lua configuration

### Load and reload behavior

Startup tries, in order:

1. `$XDG_CONFIG_HOME/shale/init.lua`, or `~/.config/shale/init.lua` when
   `XDG_CONFIG_HOME` is unset;
2. `/etc/xdg/shale/init.lua`;
3. the compiled-in minimal configuration in `src/config_lua.c`.

The script directory is added to `package.path` as `?.lua` and `?/init.lua`,
and the standard Lua libraries are open, so a configuration may use normal Lua
control flow and `require()` sibling modules. Evaluation is protected by
`lua_pcall`.

`SIGUSR1` reloads only the user path. A syntax/runtime error emits
`config_reload_error` and keeps the previous live Lua-owned state. A successful
reload replaces Lua-owned configs, rules, bindings, profiles, monitor profiles,
roles, groups, and idle entries. Direct IPC-owned configs, rules, and bindings
survive. `autostart()` entries run only on initial startup.

### Global API

| API | Accepted form | Effect |
| --- | --- | --- |
| `bind` | `bind(combo, shell_command)` | Adds a shell-backed key binding. Chords may use `;` one-shot or `:` locked chains, `@` release, and `~` replay prefixes. |
| `rule` | `rule(pattern, {key=value, ...})` | Adds a window/layer rule. String, number, and boolean values are accepted. |
| `config` | `config(key, value)` or `config({key=value, ...})` | Sets global configuration. Values may be strings, numbers, or booleans. |
| `config_for` | `config_for(scope, key, value)` | Sets a monitor, desktop, role, or EDID-identity scoped value. |
| `profile` | `profile(name, definition)` | Creates or extends a named animation profile. |
| `monitor` | `monitor(identity, options)` | Declares a persistent EDID-keyed output/logical-monitor profile. |
| `role` | `role(name, options)` | Binds a logical role to a monitor identity and disconnect policy. |
| `group` | `group(name, {role=desktop, ...})` | Declares a multi-monitor workspace group. |
| `autostart` | `autostart(command)` or `autostart({command, ...})` | Stages shell commands to run once after compositor startup. |
| `idle` | `idle({{timeout_ms=N, action=STRING}, ...})` | Replaces ordered idle stages. `dim` is internal; other strings spawn shell commands. |
| `shale.monitors` | `shale.monitors()` | Returns an array of connected monitor identity strings. |

### Structured Lua values

`monitor(identity, options)` accepts:

| Field | Type | Values |
| --- | --- | --- |
| `pos` | `{x, y}` | Integer layout coordinates |
| `mode` | string | `WIDTHxHEIGHT` or `WIDTHxHEIGHT@RATE` |
| `scale` | number | Whole number greater than or equal to 1 in v0.1 |
| `transform` | string | `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, `flipped-270` |
| `enabled` | boolean | Physical output enabled state; the last enabled output is protected |
| `desktop` | string array | Replacement desktop ring |
| `name` | string | Stable logical output name |

`profile(name, definition)` recognizes the kinds `open`, `show`, `hide`,
`close`, and `geometry`. Each kind table may contain `duration_ms`,
`opacity_from`, `opacity_to`, `scale_from`, `offset_dx`, `offset_dy`, `curve`,
and `tracks = {"opacity", "scale", "offset"}`.

`role(name, options)` requires `identity`; `policy` is `park` (default),
`collapse`, or `move_to_fallback`; `fallback` names another role.

Example covering every Lua API:

```lua
local common = require("common")

config({
    border_width = 2,
    window_gap = 8,
    ["blur.enabled"] = true,
    ["animation.profile"] = "fast",
})
config_for("desk", "window_gap", 12)

profile("fast", {
    open = {duration_ms = 140, tracks = {"opacity", "scale"},
            opacity_from = 0, opacity_to = 1, scale_from = 0.96,
            curve = "ease-out"},
    close = {duration_ms = 100, tracks = {"opacity"}},
})

monitor("DEL:U2720Q:ABC123", {
    pos = {0, 0}, mode = "2560x1440@144", scale = 1,
    transform = "normal", enabled = true,
    desktop = {"1", "2", "3"}, name = "desk",
})
role("primary", {identity = "DEL:U2720Q:ABC123", policy = "park"})
group("work", {primary = "1"})

rule("firefox:*:*", {desktop = "2", follow = true})
bind("super+Return", common.terminal)
autostart({"waybar", "swaybg -i ~/wallpaper.png"})
idle({
    {timeout_ms = 300000, action = "dim"},
    {timeout_ms = 600000, action = "swaylock -f"},
})
```

## Runtime configuration keys

There are 84 compiled defaults. The config store currently accepts unknown
keys and stores all values as strings. Typed readers are deliberately loose:
integers use `atoi`, numbers use `atof`, and only `true`, `on`, and `1` are
true for boolean reads. Most numeric safety is applied by the consumer through
clamping or fallback, not while setting the value. Consequently a misspelled
key is silently inert and an invalid value may coerce to zero. This is a known
release-readiness gap, not a supported extension mechanism.

Colors use `#RRGGBB` or `#RRGGBBAA`. Malformed colors currently fall back to
gray rather than rejecting the assignment.

### Tree, layout, navigation, and pointer

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `border_width` | integer px | `2` | Window and feedback border width; non-positive hides the border |
| `window_gap` | integer px | `0` | Outer edge gap |
| `window_gap_inner` | integer px | `0` | Total gap across a sibling split fence |
| `split_ratio` | number | `0.5` | Initial split ratio for newly created nodes |
| `borderless_monocle` | boolean | `true` | Remove borders in monocle |
| `gapless_monocle` | boolean | `true` | Remove outer gaps in monocle |
| `focused_border_color` | color | `#5CC4C4` | Focused window border |
| `normal_border_color` | color | `#2F4256` | Unfocused window border |
| `urgent_border_color` | color | `#E5533D` | Urgent window border |
| `presel_feedback_color` | color | `#5CC4C4` | Preselection outline/fill base |
| `presel_feedback_fill_alpha` | number | `0.12` | Preselection fill alpha |
| `presel_feedback_mode` | enum | `retile` | `retile` creates a live receptacle; `overlay` is visual-only |
| `floating.width_ratio` | number | `0.5` | Initial floating width; invalid ratios fall back to default |
| `floating.height_ratio` | number | `0.6` | Initial floating height; invalid ratios fall back to default |
| `layout.min_window_width` | integer px | `80` | Absolute minimum used by split feasibility |
| `layout.min_window_height` | integer px | `60` | Absolute minimum used by split feasibility |
| `layout.min_window_width_ratio` | number | `0.10` | Output-relative width floor |
| `layout.min_window_height_ratio` | number | `0.10` | Output-relative height floor |
| `bsp.overflow_policy` | enum | `float` | Behavior when no legal split remains; only `float` is implemented |
| `navigation.cross_monitor` | boolean | `false` | Allow unqualified directional focus to cross outputs |
| `pointer_modifier` | modifier | `super` | `super`, `alt`/`mod1`, `ctrl`/`control`, `shift`, `mod2`–`mod5`, or `hyper` |
| `pointer_action1` | enum | `move` | Modifier + button 1 action |
| `pointer_action2` | enum | `resize_side` | Modifier + button 2 action |
| `pointer_action3` | enum | `resize_corner` | Modifier + button 3 action |
| `pointer_move_preview_color` | color | `#5CC4C4` | Tiled drag/drop preview color |
| `pointer_move_preview_fill_alpha` | number | `0.35` | Occupied-target preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_fill_alpha` | number | `0.14` | Empty-desktop preview alpha, clamped to 0–1 |
| `pointer_move_preview_empty_scale` | number | `0.72` | Empty target size, clamped to 0.1–1 |
| `pointer_move_preview_fade_duration_ms` | integer ms | `100` | Initial preview fade, clamped to 0–500 |
| `pointer_move_preview_duration_ms` | integer ms | `120` | Preview geometry transition, clamped to 0–500 |

Pointer actions other than `move`, `resize_side`, and `resize_corner` resolve
to no action.

### Effects and animations

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `opacity.enabled` | boolean | `true` | Master per-window opacity switch |
| `opacity.default` | number | `1.0` | Window opacity, clamped to 0–1 |
| `blur.enabled` | boolean | `false` | Enable SceneFX backdrop blur |
| `blur.strength` | number | `-1` | `-1` means full/default; otherwise 0–10 mapped to 0–1 |
| `blur.exclude` | pattern list | empty | Comma/space separated `app_id=`, `class=`, `instance=`, or `title=` globs |
| `blur.xray` | boolean | `false` | Use optimized bottom-layer blur sampling |
| `blur.ignore_transparent` | boolean | `false` | Mask transparent client pixels out of blur |
| `blur.passes` | integer | `3` | Global SceneFX pass count, clamped to 0–10 |
| `blur.radius` | integer | `5` | Global SceneFX blur radius, clamped to 0–10 |
| `blur.noise` | number | `0.02` | Blur noise, clamped to 0–1 |
| `blur.brightness` | number | `0.9` | Blur brightness, clamped to 0–2 |
| `blur.contrast` | number | `0.9` | Blur contrast, clamped to 0–2 |
| `blur.saturation` | number | `1.1` | Blur saturation, clamped to 0–2 |
| `shadow.enabled` | boolean | `false` | Enable SceneFX window shadows |
| `shadow.blur_sigma` | number | `20` | Shadow blur sigma; negative becomes zero |
| `shadow.offset_x` | integer px | `0` | Horizontal shadow offset |
| `shadow.offset_y` | integer px | `0` | Vertical shadow offset |
| `shadow.color` | color | `#0000007F` | Shadow color and alpha |
| `dim_inactive.default` | number | `0.0` | Unfocused dim strength, clamped to 0–1 |
| `dim_inactive.unfocused_color` | color | `#000000FF` | Ordinary inactive overlay color |
| `dim_inactive.urgent_color` | color | `#900000FF` | Urgent inactive overlay color |
| `corner.radius` | integer px | `0` | Rounded-corner radius; negative becomes zero |
| `corner.sdf.enabled` | boolean | `false` | Prefer the GLES2 SDF corner visual path |
| `corner.mask_color` | color | `#00000000` | Corner mask color used by the SDF path |
| `animation.window_open` | integer ms | `0` | Legacy open duration extension |
| `animation.window_close` | integer ms | `0` | Legacy close duration extension |
| `animation.move` | integer ms | `0` | Legacy move duration extension |
| `animation.resize` | integer ms | `0` | Legacy resize duration extension |
| `animation.workspace` | integer ms | `0` | Legacy workspace duration extension |
| `animation.profile` | profile name | `default` | Default named animation profile |
| `animation.curve` | curve | empty | Global override: `linear`, `ease-out`, or cubic Bezier syntax |

Dynamic key `animation.layer.<namespace-glob>` selects a named animation
profile for matching layer-shell namespaces. It has no compiled entry because
the namespace suffix is user-defined.

The backend-wide blur grading keys (`passes`, `radius`, `noise`, `brightness`,
`contrast`, `saturation`) are global in practice. Per-window effect defaults
and animation selection are desktop/monitor/role scope-aware.

### Scratchpad, bindings, EasyMotion, session, and idle

| Key | Type | Default | Meaning / effective constraints |
| --- | --- | --- | --- |
| `scratchpad.spawn_command` | shell command | `alacritty --class=shale-scratch` | Unnamed scratchpad spawn command |
| `scratchpad.default` | profile name | empty | Default named scratchpad profile |
| `scratch.width_ratio` | number | `0.5` | Centered scratchpad width ratio |
| `scratch.height_ratio` | number | `0.5` | Centered scratchpad height ratio |
| `bindings.chain_timeout_ms` | integer ms | `1000` | One-shot chain timeout |
| `bindings.repeat_delay_ms` | integer ms | `0` | Key-repeat initial delay; disabled by default, positive enables repeat globally |
| `bindings.repeat_interval_ms` | integer ms | `40` | Repeat interval; non-positive disables repeat |
| `easymotion.keys` | string | `abcdefghijklmnopqrstuvwxyz` | Label alphabet; empty falls back to the default alphabet |
| `easymotion.font` | font family | `Sans Bold` | Pango label font |
| `easymotion.font_file` | path | empty | Optional `.ttf`/`.otf`; unreadable paths fall back to `font` |
| `easymotion.font_size` | integer px | `16` | Clamped to 6–96 |
| `easymotion.padding_x` | integer px | `10` | Clamped to 0–256 |
| `easymotion.padding_y` | integer px | `5` | Clamped to 0–256 |
| `easymotion.min_width` | integer px | `28` | Clamped to 1–1024 |
| `easymotion.min_height` | integer px | `24` | Clamped to 1–1024 |
| `easymotion.corner_radius` | integer px | `5` | Clamped to 0–128 |
| `easymotion.border_width` | integer px | `1` | Clamped to 0–32 |
| `easymotion.background_color` | color | `#0A0D0FE0` | Label background |
| `easymotion.border_color` | color | `#D9EBFFFF` | Label border |
| `easymotion.text_color` | color | `#FFFFFFFF` | Label text |
| `overview.mode` | enum | `expose` | Global per-monitor mosaic, centered `switch` filmstrip, `workspaces` carousel, or `activities` hybrid (workspace strip + mosaic) |
| `overview.filter` | enum | `all-desktops` | `all-desktops`, `current-desktop`, or `current-app` |
| `overview.layout` | enum | `natural` | Spatially stable `natural` placement or common-scale packed `grid` |
| `overview.animation` | profile | `skippy` | Open, close, and geometry animation profile |
| `overview.blur` | boolean | `false` | SceneFX backdrop blur behind cards |
| `overview.focus_follows_mouse` | boolean | `true` | Hover changes the stable selection |
| `overview.switch_release_key` | keysym | `Super_L` | Release-to-commit key in switch mode |
| `overview.action` | IPC template | `node -f {}` | Action dispatched after selection; must contain `{}` |
| `overview.outer_gap` | integer px | `32` | Monitor-edge inset |
| `overview.inner_gap` | integer px | `20` | Gap between previews |
| `overview.section_gap` | integer px | `32` | Gap between desktop sections |
| `overview.section_label_height` | integer px | `0` | Reserved section-label space |
| `overview.min_preview_short_edge` | integer px | `48` | Preferred readability floor; falls back to 1px to keep every window visible |
| `overview.max_preview_scale` | number | `1.0` | Maximum preview scale; positive values cap upscaling |
| `overview.dim_color` | color | `#000000A0` | Backdrop spanning all connected monitors |
| `overview.selection_color` | color | `#5CC4C4FF` | Selected-card outline |
| `overview.selection_width` | integer px | `4` | Selected-card outline width, clamped to 1–32 |
| `overview.workspace_gap` | integer px | `20` | Gap between workspace miniatures |
| `overview.workspace_strip_height` | number | `0.30` | Fraction of each monitor reserved for its workspace strip |
| `overview.workspace_background_color` | color | `#20242bd9` | Workspace miniature background |
| `overview.activities_strip_height` | number | `0.16` | Fraction of each monitor reserved for the `activities` mode's workspace strip |
| `session.vt_switching` | boolean | `true` | Permit compositor-handled VT switching |
| `xwayland.enabled` | boolean | `true` | Start/stop Xwayland; global-only |
| `idle.dim_color` | color | `#00000090` | Internal full-scene idle dim overlay |

Dynamic key `scratchpad.profile_<NAME>` defines the spawn command for a named
scratchpad profile. Up to 16 named profiles are listed/managed by the current
scratchpad implementation.

## Rules

Patterns are fnmatch-style globs in `class`, `class:instance`, or
`class:instance:title` form. Missing parts and `*` match anything. For Wayland
clients, `class` maps to the app ID; Xwayland supplies class and instance.

| Option | Values | Effect |
| --- | --- | --- |
| `desktop` | selector | Initial desktop |
| `monitor` | selector | Initial monitor |
| `state` | `tiled`, `floating`, `fullscreen`, `scratch` | Initial management state |
| `layer` | `below`, `normal`, `above` | Stacking layer |
| `follow` | boolean | Follow routed window |
| `sticky`, `hidden`, `border`, `center` | boolean | Initial flags/placement behavior |
| `opacity` | 0–1 | Per-window opacity override |
| `corner` | non-negative px | Corner-radius override |
| `blur` | boolean | Blur override |
| `blur_xray` | boolean | Optimized blur override |
| `blur_ignore_transparent` | boolean | Transparent-pixel masking override |
| `dim_inactive` | 0–1 | Inactive dim override |
| `animation` | profile name | Per-window profile override |
| `animation_curve` | curve string | Per-window curve override |

The implementation stores arbitrary rule tokens, but only the options above
are consumed. Rule changes are reapplied to already managed clients for effect
and animation fields.

## IPC command inventory

The transport is a mode-0600 Unix stream socket at
`$XDG_RUNTIME_DIR/shale-socket`. Requests are length-prefixed NUL-separated
argv; ordinary commands are one request per connection. `subscribe` keeps its
connection open. The protocol version is 2 and messages are capped at 1 MiB.

| Subject | Commands / flags |
| --- | --- |
| `node` | focus/activate; move to desktop/monitor/node; swap; flags; layer/state; preselection direction/ratio; split ratio; floating move/resize; flip/equalize/balance/circulate; close/kill; insert receptacle; count-split |
| `desktop`, `workspace` | focus/activate; move to monitor; swap; layout; rename/remove/reset; add persistent void |
| `monitor` | focus; reset/add/reorder desktops; swap; rename; mode; integer scale; position; transform; enable/disable |
| `group` | declare role; set missing-monitor policy/fallback; declare/activate group; reclaim/move role |
| `query` | nodes, desktops, monitors, tree, history, stack, windows, effects, performance; monitor/desktop/node scope; names and JSON modifiers |
| `rule` | add, remove one/all, list |
| `config` | global get/set/reset; monitor- or desktop-scoped get/set |
| `wm` | dump/load state; soft/hard restart; quit; status; bind/unbind/list bindings |
| `scratchpad` | toggle, hide, hide focused, close, cycle, list profiles, promote |
| `easymotion` | show labels and dispatch default or `{}`-substituted custom action |
| `overview` | open, close, or toggle global Exposé, window-switcher, or workspace-carousel modes |
| `subscribe` | all or filtered events, terse or newline-delimited JSON |

For exact argument grammar and response schemas, use `docs/ipc.md` §5–§6.
The read-only JSON surfaces are:

- tree/subtree, focus history, and stacking order;
- all switchable windows;
- SceneFX/effect state;
- live performance counters;
- identity-bearing monitor objects;
- dumpable runtime state (config, rules, bindings, monitor desktop rings);
- newline-delimited event objects.

The state loader intentionally does not recreate live clients or the BSP tree.
It restores config, rules, bindings, and monitor desktop rings after validating
the complete document.

### Events

`subscribe` accepts the following 24 event filters. With no filters it receives
all events.

| Area | Events |
| --- | --- |
| Monitor | `monitor_connect`, `monitor_disconnect`, `monitor_focus` |
| Desktop | `desktop_focus`, `desktop_layout` |
| Node | `node_add`, `node_remove`, `node_swap`, `node_transfer`, `node_focus`, `node_activate`, `node_presel`, `node_stack`, `node_geometry`, `node_state`, `node_flag` |
| Input/status | `pointer_action`, `report` |
| Configuration/session | `config_reload_error`, `idle_state` |
| Workspace roles | `role_park`, `role_collapse`, `role_move_to_fallback`, `role_restore` |

## Implemented feature inventory

This table reports source presence and automated evidence, not release-quality
hardware validation.

| Area | Implemented surface | Verification state |
| --- | --- | --- |
| Core Wayland compositor | wlroots/SceneFX scene, xdg-shell, layer-shell, input, output layout | Built and unit/contract exercised |
| BSP model | Binary splits, ratios, directional operations, balance, flip, circulate, receptacles, voids, count-split, monocle | Strong automated coverage |
| Window states | Tiled, pseudo-tiled, floating, fullscreen, hidden/sticky/private/locked/marked/urgent flags | Implemented; real visual transition QA remains |
| Multi-monitor | Independent desktop rings, transfers, hotplug migration, EDID identity, stable names, pending profiles | Headless tested; real hotplug/port-move validation incomplete |
| Output control | Mode, position, integer scale, transform, enable/disable, `wlr-output-management` | IPC/Lua tested; kanshi/wlr-randr and hardware QA incomplete |
| Workspace groups | Roles, partial/all-monitor groups, park/collapse/move-to-fallback, reconnect restore | Unit/contract tested; real identity reconnect unverified |
| Configuration | Global and scoped store, Lua core, reload isolation, modules via `require()` | Strong automated coverage; key/type validation missing |
| Bindings | Native chords, chains, locked tables, release/replay, repeat | Parser/unit tested; full physical-key path needs daily-drive QA |
| Rules | Wayland/X11 matching, placement, state, flags, effects, scratch capture | Contract tested; daily-driver application catalogue missing |
| Effects | Opacity, blur, xray/masking/grading/exclusions, corners, shadows, inactive dim | Functional with SceneFX; visual/GPU matrix incomplete |
| Animations | Named profiles; open/show/hide/close/geometry; opacity/scale/offset tracks; curves; rule/layer selection | Functional; configure/resize synchronization is a known risk |
| Scratchpad | Named profiles, separate-list model, one-visible/hide-on-blur/topmost invariants, promote | IPC contract tested |
| EasyMotion | Configurable labels, modal key grab, arbitrary IPC action template | Implemented and unit/contract covered |
| Idle | Ordered Lua stages, internal dim, shell actions, active recovery/events | Implemented; protocol-driven automated coverage is limited |
| Xwayland | Runtime toggle and shared toplevel/rule/tree paths | Contract tested |
| Session/ecosystem | Session lock, screencopy, image-copy-capture, data control, decorations, activation, cursor shape/theme, xdg-output, linux-dmabuf | Capture protocols are wired; legacy output and modern isolated-window SHM smokes exist, while real portal/PipeWire and DMA-BUF validation remains manual |
| Introspection | Tree/history/stack/window/effect/perf/monitor/state JSON plus event stream | IPC contract tested |
| Overview / Mission Control | Animated retained previews, natural/common-scale packed Exposé, switch filmstrip, stable rebuilds, coalesced live refresh, modal input | Implemented; real-GPU visual/performance validation remains |

## Not currently shipped as features

The following are explicitly later-stage, incomplete, or out of scope. Their
presence in planning documents must not be read as current configurability.

| Classification | Items |
| --- | --- |
| Partial / not shipped | Overview jump labels and desktop text labels remain; the animated overview core is implemented but still needs real-GPU visual/performance validation |
| Later-stage / not implemented | Non-BSP layouts, screenshot and clipboard IPC wrappers, touchpad gestures, native cursor zoom/magnifier, fractional output scale, richer event payloads, portal/OBS polish |
| Release/packaging work | Installed session files and system config, distro packages, service units, man pages, migration guide, clean-VM and NVIDIA release validation |
| Explicitly out of scope | Built-in status bar/widgets, wlroots or SceneFX forks, custom Wayland protocols, Shale-owned custom shaders, third-party plugin runtime |
| Removed | `shale-hkd`, sxhkdrc parsing, and `external_rules_command` |

## Known discoverability and validation gaps

- Unknown config keys and most invalid values are not rejected.
- The complete reference is not yet generated from a typed schema; this table
  must be kept synchronized with `src/config.c` and every config consumer.
- The compiled fallback binds desktops 1–9, but a new monitor initially has a
  smaller ring unless policy creates those desktops.
- The fallback terminal is hard-coded to `foot` while the scratchpad fallback
  is hard-coded to `alacritty`.
- Several protocol integrations and physical-output behaviors are implemented
  but lack real-client or real-hardware evidence.
- Roadmap status text is historically useful but contains stale or conflicting
  release-scope statements; use `docs/release-readiness-v0.1.0.md` for the
  current release audit.
